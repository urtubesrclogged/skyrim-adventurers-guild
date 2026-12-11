// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Challenge.h"
#include "NamedParties.h"

#include "Fallen.h"
#include "Guild.h"
#include "GuildHall.h"
#include "Loc.h"
#include "Party.h"
#include "Recruit.h"
#include "Roads.h"
#include "TagAlong.h"
#include "Visitors.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_set>
#include <vector>

namespace AG::Challenge
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		// npcgen's adventurers expansion, the challenge's block (0xA100, in this order): the quest, the fight's Special Combat
		// faction, the challenger's faction (rank 0 a lone challenger, 1 a party's leader), the state global the dialogue and
		// packages read, then (after the branches and the reply topics) the four topics the challenger says outside a talk
		constexpr RE::FormID kQuest = 0xA100, kFightFaction = 0xA101, kChallengerFaction = 0xA102, kStateGlobal = 0xA103;
		constexpr RE::FormID kTopicWin = 0xA10A, kTopicLose = 0xA10B;
		// npcgen's interactions' switches (0x9F50-0x9F5F): AGAdvChallengeOn, 1 while challenges are on (it comes back with a save)
		constexpr RE::FormID kOnGlobal = 0x9F54;
		// the fight-minded faction (npcgen's 0xA480): rank 0 not, 1 would challenge, 2 has met the player; the one roll the
		// challenge and recruiting's "beat me first" share, kept on the adventurer
		constexpr RE::FormID kFightMinded = 0xA480;
		enum Minded : int { kNotMinded = 0, kMinded = 1, kMet = 2 };
		// the hall's own refs: the main cell, the front door's inside half (its way out is the spot just outside) and outside half
		constexpr RE::FormID kMainCell = 0x000908, kFrontDoorIn = 0x001835, kFrontDoorOut = 0x0019C2;
		// the quest's aliases: 0 the challenger (the force-greet, then holding still at the end), 1 the player, 2-10 the
		// player's party members, 11-14 the challenger and the crew; all but the challenger's Essential
		constexpr std::uint32_t kAliasChallenger = 0, kAliasPlayer = 1, kAliasAlly = 2, kAllies = 9, kAliasFoe = 11, kFoes = 4, kAliasLast = 14;
		// the state global: what the challenge's lines and packages see
		enum State : int { kNone = 0, kApproachWild = 1, kApproachHall = 2, kStepOut = 3, kFighting = 4, kEnding = 5 };
		constexpr int        kStepLeave = 8;   // the hall visitors' "way out" step (Visitors): out of the front door

		constexpr float kMeet = 3000.0f;      // a meeting: a leader or lone adventurer in the player's sight within this
		// the hall's challengers on their way out, taken away by the road's rule (Roads.cpp, Fallen.cpp): away (not loaded, in
		// another place, or farther than kGone) and not in the player's line of sight within kSight
		constexpr float kGone = 11000.0f, kSight = 8000.0f;
		// the player this far from the challenger: it is off. Outdoors 5000: the ForceGreetLoc radius of all 302 vanilla
		// ForceGreet packages, and GMST fFleeDistanceExterior; indoors 3000: GMST fFleeDistanceInterior
		constexpr float kLostOutdoors = 5000.0f, kLostIndoors = 3000.0f;
		// the walk up has no wall-clock limit, as no vanilla force-greet has: it ends on distance (above), or at WEScript's
		// poll (StopQuestWhenAliasesUnload, every StopQuestPollingFrequencey = 1.0 game hour) when the talk never came
		constexpr float kPollHours = 1.0f;
		constexpr float kOutside = 3000.0f;   // at the hall, both outdoors within this of each other: the fight starts
		constexpr float kHallArea = 8192.0f;  // the player outside the hall but within this of its door: still on their way out
		constexpr float kPresent = 4096.0f;   // a party member this near the player is present
		constexpr float kStandDownSecs = 4.0f, kUpWaitSecs = 30.0f, kReleaseSecs = 3.0f;
		// kMenuGraceSecs: a reply's fragment runs when its line ends, after the talk has closed (the replies end the talk);
		// the longest reply line runs 3.3 s
		constexpr float kMenuGraceSecs = 8.0f, kMoveOutSecs = 10.0f, kTickSecs = 0.5f;

		struct Settings
		{
			float chance{ 10.0f };          // percent: the chance an Arrogant or Brute adventurer is fight-minded (rolled once, when first met)
			float dungeonRepShare{ 1.0f };  // Reputation won and lost: this share of a cleared dungeon's at the player's rank (guild.json dungeonRep)
			float renown{ 3.0f };           // the player's party's Renown, the same way, for a fight with a challenger's party
		};

		enum class Phase { kIdle, kApproach, kStepOut, kFight, kEnding, kRelease };
		enum Outcome : int { kOpen = 0, kPlayerWon = 1, kPlayerLost = 2 };

		struct Fighter
		{
			RE::ActorHandle actor;
			bool            down = false;         // knocked down once: they have yielded, and stay out of it
			float           confidence = -1.0f;   // a foe's own Confidence, put back at the end
		};

		struct Run
		{
			Phase                        phase = Phase::kIdle;
			bool                         party = false;     // a party's leader (else a lone challenger, a party of one)
			bool                         hall = false;      // met in the Guild Hall: both step outside first
			bool                         talked = false;    // the challenger's talk opened
			bool                         menuClosed = false;
			bool                         held = false;      // hall visitors taken out of the visit's care (Visitors::Hold)
			bool                         playerDown = false;
			bool                         recruit = false;   // the fight a lone Arrogant or Brute adventurer asked for before joining (Recruit.cpp)
			int                          outcome = kOpen;
			RE::ActorHandle              challenger;
			std::vector<RE::ActorHandle> group;             // the challenger first, then the crew
			std::vector<Fighter>         foes, allies;      // the fighters but the player: the challenger's side, the player's party and followers
			Clock::time_point            since{}, outsideSince{};
			float                        closedFor = 0.0f;   // seconds of play (pauses not counted) since the talk closed
			bool                         outside = false;
			float                        pollAt = 0.0f;     // the walk up: the game hour of WEScript's poll
			// the end: the challenger's line asked (and how they stood then), whether it began (TESTopicInfoEvent), and the
			// challenger let go (free to talk) while the others are still getting up. (Not saved: a load in kRelease lets go again)
			RE::FormID                   lineTopic = 0;
			std::string                  lineAsked;
			bool                         lineBegan = false;
			bool                         freed = false;
		};

		// a run as the co-save keeps it (vanilla keeps its brawl, DGIntimidateQuest, in the save): read at a load, taken up
		// again by OnGameLoaded, or let go with everything it changed put back
		struct SavedFighter
		{
			RE::FormID id = 0;
			bool       down = false;
			float      confidence = -1.0f;
		};
		struct Saved
		{
			int                       phase = 0;
			bool                      party = false, hall = false, talked = false, held = false, playerDown = false, recruit = false;
			int                       outcome = 0;
			RE::FormID                challenger = 0;
			std::vector<RE::FormID>   group;
			std::vector<SavedFighter> foes, allies;
			float                     pollLeft = 0.0f;   // game hours to the walk up's poll
		};

		std::mutex                    g_lock;
		Settings                      g_cfg;
		Run                           g_run;
		std::atomic<float>            g_chance{ 10.0f };   // g_cfg.chance, for the roll outside g_lock (FightMinded)
		std::vector<RE::ActorHandle>  g_leaving;     // the hall's challengers, taken away once out of sight
		std::atomic<bool>             g_ticking = false;
		std::string                   g_last = "none yet";
		std::mutex                    g_savedLock;   // (its own: Visitors asks HeldBySave under its lock)
		Saved                         g_saved;

		float Secs(Clock::time_point a_since) { return std::chrono::duration<float>(Clock::now() - a_since).count(); }
		float Hours()
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? cal->GetCurrentGameTime() * 24.0f : 0.0f;
		}

		void Note(std::string a_what)
		{
			SKSE::log::info("Challenge: {}", a_what);
			g_last = std::move(a_what);
		}

		template <class T>
		T* Hall(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kPlugin) ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
		}
		RE::TESObjectREFR* HallRef(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* f = dh && dh->LookupModByName(kPlugin) ? dh->LookupForm(a_local, kPlugin) : nullptr;
			return f ? f->AsReference() : nullptr;
		}
		RE::TESQuest* Quest() { return Hall<RE::TESQuest>(kQuest); }
		RE::TESObjectCELL* MainCell() { return Hall<RE::TESObjectCELL>(kMainCell); }

		void SetState(State a_state)
		{
			if (auto* g = Hall<RE::TESGlobal>(kStateGlobal)) g->value = static_cast<float>(a_state);
		}

		void Force(std::uint32_t a_alias, RE::TESObjectREFR* a_ref)
		{
			if (auto* q = Quest(); q && a_ref) q->ForceRefIntoAlias(a_alias, a_ref);
		}

		// AGAdvChallenge's globals (the hall's scripts): what the game's own scripts would do to the actors
		template <class... Args>
		void Script(const char* a_fn, Args... a_args)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(std::move(a_args)...);
			vm->DispatchStaticCall("AGAdvChallenge", a_fn, args, cb);
			delete args;
		}

		// one of the challenge's lines said outside a talk (AG_QuestHelper.SayLine: ObjectReference.Say)
		void Say(RE::Actor* a_actor, RE::FormID a_topic)
		{
			auto* topic = Hall<RE::TESTopic>(a_topic);
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!a_actor || !topic || !vm) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(a_actor), static_cast<RE::TESTopic*>(topic));
			vm->DispatchStaticCall("AG_QuestHelper", "SayLine", args, cb);
			delete args;
		}

		bool Down(RE::Actor* a_actor) { return !a_actor || a_actor->IsDead() || a_actor->AsActorState()->IsBleedingOut(); }

		// within a_within of each other, in the same interior or out in the same worldspace
		bool Near(RE::Actor* a_a, RE::Actor* a_b, float a_within)
		{
			if (!a_a || !a_b) return false;
			auto* ca = a_a->GetParentCell();
			auto* cb = a_b->GetParentCell();
			if (!ca || !cb) return false;
			if (ca != cb && !(ca->IsExteriorCell() && cb->IsExteriorCell() && a_a->GetWorldspace() == a_b->GetWorldspace())) return false;
			return a_a->GetPosition().GetDistance(a_b->GetPosition()) < a_within;
		}

		bool Outdoors(RE::Actor* a_actor)
		{
			auto* c = a_actor ? a_actor->GetParentCell() : nullptr;
			return c && c->IsExteriorCell();
		}
		// the player gone from the challenger: farther than kLostOutdoors, or kLostIndoors in an interior
		bool Gone(RE::Actor* a_pc, RE::Actor* a_challenger)
		{
			return !Near(a_pc, a_challenger, Outdoors(a_challenger) ? kLostOutdoors : kLostIndoors);
		}

		// in the player's sight now: near and in line of sight
		bool Seen(RE::Actor* a_actor, float a_within)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (!pc || !a_actor || !a_actor->Is3DLoaded() || !Near(pc, a_actor, a_within)) return false;
			bool unused = false;
			return pc->HasLineOfSight(a_actor, unused);
		}
		// away from the player (the road's): not loaded, or not within kGone in the same place
		bool Away(RE::Actor* a_actor)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			return !pc || !a_actor->Is3DLoaded() || !Near(pc, a_actor, kGone);
		}

		// in a city, town, settlement or anyone's home (as Roads' rule for where adventurers appear)
		bool Settled(RE::BGSLocation* a_loc)
		{
			for (auto* l = a_loc; l; l = l->parentLoc)
				if (l->HasKeywordString("LocTypeCity") || l->HasKeywordString("LocTypeTown") || l->HasKeywordString("LocTypeSettlement") ||
					l->HasKeywordString("LocTypeHabitation"))
					return true;
			return false;
		}
		RE::BGSLocation* WhereIs(RE::Actor* a_actor)
		{
			if (auto* loc = a_actor->GetCurrentLocation()) return loc;
			auto* cell = a_actor->GetParentCell();
			return cell ? cell->GetLocation() : nullptr;
		}

		// where a challenge may happen: the Guild Hall's main room (they step outside), or out in the wilds, the road
		// included; never in a town or settlement, an inn, or any other interior
		std::string NotHere(RE::Actor* a_challenger)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* pcell = pc ? pc->GetParentCell() : nullptr;
			auto* ccell = a_challenger ? a_challenger->GetParentCell() : nullptr;
			if (!pcell || !ccell) return "no cell";
			if (auto* main = MainCell(); main && pcell == main) return ccell == main ? "" : "the challenger is not in the hall's main room";
			if (!pcell->IsExteriorCell() || !ccell->IsExteriorCell()) return "indoors (not the Guild Hall)";
			if (Settled(WhereIs(pc)) || Settled(WhereIs(a_challenger))) return "in a town or settlement";
			return "";
		}

		// the hall's visit or the road's group an adventurer is part of, its leader first
		std::vector<RE::Actor*> GroupOf(RE::Actor* a_actor)
		{
			auto g = Visitors::GroupOf(a_actor);
			if (g.empty()) g = Roads::GroupOf(a_actor);
			return g;
		}

		// the player's side at their side now: their registered party's members and their followers (party against party: the
		// player's whole company fights)
		std::vector<RE::Actor*> PartyPresent()
		{
			std::vector<RE::Actor*> out;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* pl = RE::ProcessLists::GetSingleton();
			if (!pc || !pl) return out;
			for (auto& h : pl->highActorHandles) {
				auto a = h.get();
				if (!a || a->IsDead() || !a->Is3DLoaded() || !Near(pc, a.get(), kPresent) || (!Party::IsActiveMember(a.get()) && !a->IsPlayerTeammate())) continue;
				if (a->IsSummoned() || a->IsCommandedActor()) continue;   // a summon or the raised dead: no place of the side's (they fight as they would)
				out.push_back(a.get());
				if (out.size() >= kAllies) break;
			}
			return out;
		}

		bool InGroup(RE::Actor* a_actor)
		{
			const auto h = a_actor->GetHandle();
			return std::ranges::find(g_run.group, h) != g_run.group.end();
		}
		Fighter* FighterOf(RE::Actor* a_actor)
		{
			const auto h = a_actor->GetHandle();
			for (auto* side : { &g_run.foes, &g_run.allies })
				for (auto& f : *side)
					if (f.actor == h) return &f;
			return nullptr;
		}

		void StartTicking();

		// ---- the challenge's steps (g_lock held, on the game's thread) ----

		void Start(RE::Actor* a_leader, const std::vector<RE::Actor*>& a_group, bool a_party, std::string_view a_why)
		{
			auto* challenger = Hall<RE::TESFaction>(kChallengerFaction);
			if (!a_leader || !challenger || !Quest()) return;
			g_run = Run{};
			auto& r = g_run;
			r.phase = Phase::kApproach;
			r.party = a_party;
			r.hall = MainCell() && a_leader->GetParentCell() == MainCell();
			r.challenger = a_leader->GetHandle();
			for (auto* a : a_group) r.group.push_back(a->GetHandle());
			if (r.group.empty() || r.group.front() != r.challenger) r.group.insert(r.group.begin(), r.challenger);
			r.since = Clock::now();
			r.pollAt = Hours() + kPollHours;
			a_leader->AddToFaction(challenger, static_cast<std::int8_t>(a_party ? 1 : 0));
			SetState(r.hall ? kApproachHall : kApproachWild);
			Force(kAliasChallenger, a_leader);
			a_leader->EvaluatePackage(true, false);
			Note(fmt::format("{} {:08X} ({}, temperament {}) challenges the player{} ({})", a_leader->GetDisplayFullName(), a_leader->GetFormID(),
				a_party ? fmt::format("leading a party of {}", r.group.size()) : "alone", Visitors::Temper(a_leader), r.hall ? " in the Guild Hall" : "", a_why));
			StartTicking();
		}

		// the hall's challengers: once the challenge is over, out of the front door and taken away when nobody sees them
		void SendOff()
		{
			const bool wonOver = g_run.recruit && g_run.outcome == kPlayerWon;   // (they join the player instead: Recruit.cpp)
			for (auto& h : g_run.group)
				if (auto a = h.get(); a && !a->IsDeleted()) {
					if (wonOver && h == g_run.challenger) continue;
					if (!a->IsDead()) Visitors::SetStepOf(a.get(), kStepLeave);
					if (std::ranges::find(g_leaving, h) == g_leaving.end()) g_leaving.push_back(h);
				}
		}

		// all of it undone: the challenger's faction and the quest's aliases emptied, the state back to none
		void Cleanup(std::string_view a_why)
		{
			auto& r = g_run;
			if (auto c = r.challenger.get(); c)
				if (auto* f = Hall<RE::TESFaction>(kChallengerFaction)) c->AddToFaction(f, -1);
			Script("ClearAliases", static_cast<RE::TESQuest*>(Quest()), static_cast<std::int32_t>(0), static_cast<std::int32_t>(kAliasLast));
			SetState(kNone);
			if (r.held) SendOff();
			Note(fmt::format("over ({})", a_why));
			r = Run{};
		}

		// the fighters, the challenger's party, and the player's followers still in a fight (Caralion's stand-down finds
		// them in the player's cell; here among the loaded actors)
		std::vector<RE::Actor*> Everyone()
		{
			std::vector<RE::Actor*> out;
			auto add = [&](RE::Actor* a) {
				if (a && std::ranges::find(out, a) == out.end()) out.push_back(a);
			};
			for (auto* side : { &g_run.foes, &g_run.allies })
				for (auto& f : *side) add(f.actor.get().get());
			for (auto& h : g_run.group) add(h.get().get());
			if (auto* pl = RE::ProcessLists::GetSingleton())
				for (auto& h : pl->highActorHandles)
					if (auto a = h.get(); a && !a->IsDead() && a->IsPlayerTeammate() && a->IsInCombat()) add(a.get());
			return out;
		}

		// out of the fight: the factions reset, the foes' Confidence back, anyone down below 1 Health given enough to get
		// up (vanilla's brawl, stage 200), and everyone told to stop
		void Disengage()
		{
			auto&  r = g_run;
			auto*  pc = RE::PlayerCharacter::GetSingleton();
			auto*  fight = Hall<RE::TESFaction>(kFightFaction);
			auto   heal = [](RE::Actor* a) {
				if (!a || a->IsDead() || !a->AsActorState()->IsBleedingOut()) return;
				const float hp = a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
				if (hp < 1.0f) a->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, std::abs(hp) + 10.0f);
			};
			for (auto* side : { &r.foes, &r.allies })
				for (auto& f : *side)
					if (auto a = f.actor.get()) {
						if (fight) a->AddToFaction(fight, -1);
						if (f.confidence >= 0.0f) {
							a->AsActorValueOwner()->SetActorValue(RE::ActorValue::kConfidence, f.confidence);
							f.confidence = -1.0f;
						}
						heal(a.get());
					}
			if (pc) {
				if (fight) pc->AddToFaction(fight, -1);
				heal(pc);
			}
			Script("StandDown", Everyone());
		}

		void AddFoe(RE::Actor* a_actor)
		{
			auto& r = g_run;
			auto* fight = Hall<RE::TESFaction>(kFightFaction);
			if (!a_actor || a_actor->IsDead() || !a_actor->Is3DLoaded() || FighterOf(a_actor) || r.foes.size() >= kFoes) return;
			Fighter f;
			f.actor = a_actor->GetHandle();
			// as vanilla's brawl does the opponent's: Confidence 4, never flees (theirs back at the end)
			f.confidence = a_actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kConfidence);
			a_actor->AsActorValueOwner()->SetActorValue(RE::ActorValue::kConfidence, 4.0f);
			if (fight) a_actor->AddToFaction(fight, 0);
			Force(kAliasFoe + static_cast<std::uint32_t>(r.foes.size()), a_actor);
			r.foes.push_back(f);
		}

		void AddAllies()
		{
			auto& r = g_run;
			auto* fight = Hall<RE::TESFaction>(kFightFaction);
			for (auto* m : PartyPresent()) {
				if (FighterOf(m) || r.allies.size() >= kAllies) continue;
				Fighter f;
				f.actor = m->GetHandle();
				if (fight) m->AddToFaction(fight, 0);
				Force(kAliasAlly + static_cast<std::uint32_t>(r.allies.size()), m);
				r.allies.push_back(f);
			}
		}

		std::vector<RE::Actor*> Standing(const std::vector<Fighter>& a_side)
		{
			std::vector<RE::Actor*> out;
			for (auto& f : a_side)
				if (auto a = f.actor.get(); a && !f.down && !Down(a.get())) out.push_back(a.get());
			return out;
		}
		std::vector<RE::Actor*> PlayerSide()
		{
			auto out = Standing(g_run.allies);
			if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc && !g_run.playerDown) out.insert(out.begin(), pc);
			return out;
		}

		// everyone at someone on the other side, spread out
		void Engage(bool a_skipChallenger)
		{
			const auto foes = Standing(g_run.foes);
			const auto mine = PlayerSide();
			if (foes.empty() || mine.empty()) return;
			for (std::size_t i = 0; i < foes.size(); ++i)
				if (!(a_skipChallenger && foes[i] == g_run.challenger.get().get()))
					Script("Fight", foes[i], mine[i % mine.size()]);
			for (std::size_t j = 0; j < mine.size(); ++j)
				if (!mine[j]->IsPlayerRef()) Script("Fight", mine[j], foes[j % foes.size()]);
		}

		void BeginFight()
		{
			auto& r = g_run;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto  c = r.challenger.get();
			auto* fight = Hall<RE::TESFaction>(kFightFaction);
			if (!pc || !c || c->IsDead()) return Cleanup("the challenger is gone");
			r.phase = Phase::kFight;
			r.since = Clock::now();
			SetState(kFighting);
			if (fight) pc->AddToFaction(fight, 0);
			Force(kAliasPlayer, pc);
			// party against party: the challenger's side (a party of one for a lone challenger) against the player's company
			for (auto& h : r.group)
				if (auto a = h.get()) AddFoe(a.get());
			AddAllies();
			Engage(false);
			Note(fmt::format("the fight begins: {} against the player{}", r.foes.size(), r.allies.empty() ? "" : fmt::format(" and {} with them", r.allies.size())));
		}

		void Decide(bool a_playerWon, std::string_view a_why)
		{
			auto& r = g_run;
			r.outcome = a_playerWon ? kPlayerWon : kPlayerLost;
			r.phase = Phase::kEnding;
			r.since = Clock::now();
			SetState(kEnding);
			Disengage();
			Note(fmt::format("decided: {} ({})", r.outcome == kPlayerWon ? "the player's side won" : "the player's side lost", a_why));
		}

		// the stakes (guild.json "challenges"): Reputation for any challenge, a cleared dungeon's at the player's rank (dungeonRep,
		// times dungeonRepShare), won or lost alike; the party's Renown only for a fight with a challenger's party
		void Stakes()
		{
			auto&       r = g_run;
			const bool  partyFight = r.party;
			const float rep = std::max(0.0f, static_cast<float>(Guild::DungeonRep(Guild::Rank())) * g_cfg.dungeonRepShare), renown = std::max(0.0f, g_cfg.renown);
			if (r.outcome == kPlayerWon) {
				if (rep > 0.0f) Guild::AddReputation(rep, "a challenge won");
				if (partyFight && renown > 0.0f) Party::AddChallengeRenown(renown);
			} else if (r.outcome == kPlayerLost) {
				if (rep > 0.0f) Guild::LoseReputation(static_cast<int>(std::lround(rep)), Loc::T("$AG_Why_ChallengeLost", "Challenge Lost"), true);
				if (partyFight && renown > 0.0f) Party::AddChallengeRenown(-renown);
			}
		}

		// the challenger up again: their line, the stakes, the recruit hooks. (2026-12-02: this waited for every fighter on both
		// sides to be up, up to 35 s, so a party's fight kept the challenger marked and unspoken to long after it was decided,
		// and a line asked for at the wait's end could meet them still down.) The others keep their Essential aliases until
		// they are up (kRelease)
		void Finish()
		{
			auto& r = g_run;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (auto c = r.challenger.get()) {
				// the fight a recruit asked for, won: their own word and they join (Recruit.cpp), in place of the loser's line; a
				// Brute's is the loser's line, and their roll below. Recruitment turned off since the fight began: the loser's line
				if (r.recruit && r.outcome == kPlayerWon && Visitors::Temper(c.get()) != 3 && Recruit::On()) Recruit::OnBeaten(c.get());
				else {
					r.lineTopic = r.outcome == kPlayerWon ? kTopicLose : kTopicWin;
					r.lineAsked = fmt::format("{}: bleeding out {}, in combat {}, {:.0f} from the player", r.outcome == kPlayerWon ? "the loser's line" : "the winner's line",
						c->AsActorState()->IsBleedingOut(), c->IsInCombat(), pc ? c->GetPosition().GetDistance(pc->GetPosition()) : -1.0f);
					Note(fmt::format("{:08X} asked for {}", c->GetFormID(), r.lineAsked));
					Say(c.get(), r.lineTopic);
				}
				// a lone challenger beaten, an Arrogant one, is won over: asked, they join free (Recruit.cpp; a Brute is rolled below)
				if (!r.recruit && !r.party && r.outcome == kPlayerWon && Visitors::Temper(c.get()) == 2) Recruit::WonOver(c.get(), Recruit::kWonBeaten);
			}
			// the Brutes of the beaten side, but a party's leader: they may be asked, once (Recruit.cpp); the whole beaten side
			// with goodwill (better odds at a roll still to come)
			if (r.outcome == kPlayerWon) {
				for (auto& f : r.foes)
					if (auto a = f.actor.get(); a && !a->IsDead()) Recruit::Goodwill(a.get(), "beaten in a challenge");
				for (auto& f : r.foes)
					if (auto a = f.actor.get(); a && !a->IsDead() && Visitors::Temper(a.get()) == 3 && !(r.party && a == r.challenger.get()))
						Recruit::BruteBeaten(a.get());
			}
			Stakes();
			r.phase = Phase::kRelease;
			r.since = Clock::now();
		}

		void CallOff(std::string_view a_why)
		{
			if (g_run.phase == Phase::kFight || g_run.phase == Phase::kEnding) Disengage();
			Cleanup(a_why);
		}

		// at the Guild Hall: both step outside; the visit lets the challenger's party go, and they head out of the front door
		void StepOut()
		{
			auto& r = g_run;
			r.phase = Phase::kStepOut;
			r.since = Clock::now();
			r.held = true;
			SetState(kStepOut);
			for (auto& h : r.group)
				if (auto a = h.get(); a && !a->IsDead()) {
					Visitors::Hold(a.get());
					Visitors::SetStepOf(a.get(), kStepLeave);
				}
			Note("both step outside");
		}

		// at the Guild Hall: the player is outside and the challenger's party is not: put just outside the door, unseen
		void MoveOut()
		{
			auto* in = HallRef(kFrontDoorIn);
			auto* out = HallRef(kFrontDoorOut);
			const auto* tp = in ? in->extraList.GetByType<RE::ExtraTeleport>() : nullptr;
			if (!out || !tp || !tp->teleportData) return;
			const auto spot = tp->teleportData->position - out->GetPosition();
			float      spread = 0.0f;
			for (auto& h : g_run.group)
				if (auto a = h.get(); a && !a->IsDead() && !Outdoors(a.get())) {
					Script("MoveOut", a.get(), static_cast<RE::TESObjectREFR*>(out), spot.x + spread, spot.y, spot.z);
					spread += 60.0f;
				}
		}

		// the fight each half second: who is down, whether a side is beaten, and everyone kept at it or out of it
		void Fight()
		{
			auto& r = g_run;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto  c = r.challenger.get();
			if (!pc || !c) return CallOff("the challenger is gone");
			if (Gone(pc, c.get())) return CallOff("the player left the fight");
			// a follower or party member who came up since: on the player's side
			AddAllies();
			for (auto* side : { &r.foes, &r.allies })
				for (auto& f : *side)
					if (!f.down && Down(f.actor.get().get())) f.down = true;
			if (!r.playerDown && pc->AsActorState()->IsBleedingOut()) r.playerDown = true;
			const bool foesDown = std::ranges::all_of(r.foes, [](const Fighter& f) { return f.down; });
			const bool mineDown = r.playerDown && std::ranges::all_of(r.allies, [](const Fighter& f) { return f.down; });
			if (mineDown) return Decide(false, "the player's side all down");
			if (foesDown) return Decide(true, "the challenger's side all down");
			// those who yielded and are up again stay out of it; onlookers who joined in (other adventurers, a follower past
			// the side's places) are stopped
			std::vector<RE::Actor*> calm;
			for (auto* side : { &r.foes, &r.allies })
				for (auto& f : *side)
					if (auto a = f.actor.get(); a && f.down && !Down(a.get()) && a->IsInCombat()) calm.push_back(a.get());
			if (auto* pl = RE::ProcessLists::GetSingleton())
				for (auto& h : pl->highActorHandles) {
					auto a = h.get();
					if (!a || a->IsDead() || !a->IsInCombat() || FighterOf(a.get()) || a->IsSummoned() || a->IsCommandedActor()) continue;
					if (a->IsPlayerTeammate() || InGroup(a.get()) || Visitors::IsVisitor(a.get())) calm.push_back(a.get());
				}
			if (!calm.empty()) Script("Calm", calm);
			// a fighter at someone down or outside the fight: at someone of the other side still standing
			const auto foes = Standing(r.foes);
			const auto mine = PlayerSide();
			{   // (a watch: both sides standing and none of the challenger's side in combat for a minute; said once a fight)
				static Clock::time_point quietFrom{}, saidFor{};
				const bool               anyIn = std::ranges::any_of(foes, [](RE::Actor* a) { return a->IsInCombat(); });
				if (anyIn || foes.empty()) quietFrom = {};
				else if (quietFrom == Clock::time_point{}) quietFrom = Clock::now();
				else if (saidFor != r.since && std::chrono::duration<float>(Clock::now() - quietFrom).count() > 60.0f) {
					saidFor = r.since;
					Note(fmt::format("the fight has stood still for a minute: none of the challenger's {} standing in combat (the player's side: {} standing); the "
					                 "challenger {:08X} {:.0f} from the player",
						foes.size(), mine.size(), c->GetFormID(), c->GetPosition().GetDistance(pc->GetPosition())));
				}
			}
			auto fair = [&](RE::Actor* a_target, const std::vector<RE::Actor*>& a_other) {
				return a_target && std::ranges::find(a_other, a_target) != a_other.end();
			};
			for (std::size_t i = 0; i < foes.size() && !mine.empty(); ++i) {
				auto t = foes[i]->GetActorRuntimeData().currentCombatTarget.get();
				if (!fair(t.get(), mine)) Script("Retarget", foes[i], mine[i % mine.size()]);
			}
			for (std::size_t j = 0; j < mine.size() && !foes.empty(); ++j) {
				if (mine[j]->IsPlayerRef()) continue;
				auto t = mine[j]->GetActorRuntimeData().currentCombatTarget.get();
				if (!fair(t.get(), foes)) Script("Retarget", mine[j], foes[j % foes.size()]);
			}
		}

		void Tick()
		{
			std::lock_guard l(g_lock);
			auto& r = g_run;
			if (r.phase == Phase::kIdle) {
				g_ticking = false;
				return;
			}
			if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return;
			auto*       pc = RE::PlayerCharacter::GetSingleton();
			auto        c = r.challenger.get();
			const float age = Secs(r.since);
			if (!pc) return;
			switch (r.phase) {
			case Phase::kApproach:
				if (!c || c->IsDead() || c->IsDisabled() || c->IsDeleted()) return Cleanup("the challenger is gone");
				if (Gone(pc, c.get())) return Cleanup("the player went away");
				// the talk closed without a reply (a reply's fragment lands within the grace, counted in play: a pause holds
				// the reply's line and its fragment too)
				if (r.menuClosed && (r.closedFor += kTickSecs) > kMenuGraceSecs) return Cleanup("the talk closed without a reply");
				// WEScript's poll: the challenger unloaded, or (the one safety, at the same poll) the talk never came
				if (!r.talked && Hours() >= r.pollAt)
					return Cleanup(c->Is3DLoaded() ? "the challenger never reached the player in a game hour" : "the challenger unloaded");
				return;
			case Phase::kStepOut:
				{
					if (!c || c->IsDead() || c->IsDeleted()) return Cleanup("the challenger is gone");
					const bool pcOut = Outdoors(pc);
					if (pcOut && Outdoors(c.get()) && Near(pc, c.get(), kOutside)) return BeginFight();
					auto* door = HallRef(kFrontDoorOut);
					const bool onTheWay = GuildHall::PlayerInHall() ||
					                      (pcOut && door && pc->GetWorldspace() == door->GetWorldspace() && pc->GetPosition().GetDistance(door->GetPosition()) < kHallArea);
					if (!onTheWay) return Cleanup("the player left the Guild Hall another way");
					if (!pcOut) {
						r.outside = false;
						return;
					}
					if (!r.outside) {
						r.outside = true;
						r.outsideSince = Clock::now();
					} else if (Secs(r.outsideSince) > kMoveOutSecs && !Outdoors(c.get())) {
						// (a watch: the challenger did not follow the player out; said once a challenge, each move after in the Detailed log)
						static Clock::time_point saidFor{};
						const auto line = fmt::format("the challenger {:08X} not outside {:.0f} s after the player: moved out", c->GetFormID(), kMoveOutSecs);
						if (std::exchange(saidFor, r.since) != r.since) Note(line);
						else SKSE::log::debug("Challenge: {}", line);
						MoveOut();
						r.outsideSince = Clock::now();
					}
					return;
				}
			case Phase::kFight:
				return Fight();
			case Phase::kEnding:
				{
					if (age < kStandDownSecs) {
						Script("StandDown", Everyone());   // repeated: one follower still swinging puts someone back in the fight
						return;
					}
					// the challenger up (the one who speaks and is spoken to); the others get up in their own time (kRelease)
					const bool cDown = c && !c->IsDead() && c->AsActorState()->IsBleedingOut();
					if (cDown && age < kUpWaitSecs) return;
					if (cDown) {
						// still down after the wait (a bleedout that never ends): given Health to get up
						c->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, 50.0f);
						if (age < kUpWaitSecs + 5.0f) return;
						Note(fmt::format("the challenger still down after {:.0f} s; going on", age));
					}
					return Finish();
				}
			case Phase::kRelease:
				{
					// the challenger's line said (kReleaseSecs: the longest runs 3.3 s): let go, free to talk to (the challenger
					// faction off, which hides "Want to join me?"; the hold package's alias emptied; the state back to none)
					if (!r.freed) {
						if (age <= kReleaseSecs) return;
						r.freed = true;
						if (c)
							if (auto* f = Hall<RE::TESFaction>(kChallengerFaction)) c->AddToFaction(f, -1);
						Script("ClearAliases", static_cast<RE::TESQuest*>(Quest()), static_cast<std::int32_t>(kAliasChallenger), static_cast<std::int32_t>(kAliasChallenger));
						SetState(kNone);
						if (r.lineTopic && !r.lineBegan) Note(fmt::format("the challenger's line did not play (asked as {})", r.lineAsked));
						r.since = Clock::now();
						return;
					}
					// the rest keep their Essential aliases until they are up, as before
					std::vector<RE::Actor*> down;
					for (auto* a : Everyone())
						if (!a->IsDead() && a->AsActorState()->IsBleedingOut()) down.push_back(a);
					if (pc->AsActorState()->IsBleedingOut()) down.push_back(pc);
					if (!down.empty() && age < kUpWaitSecs) return;
					if (!down.empty()) {
						for (auto* a : down) a->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, 50.0f);
						if (age < kUpWaitSecs + 5.0f) return;
						Note(fmt::format("{} still down after {:.0f} s; going on", down.size(), age));
					}
					return Cleanup(r.outcome == kPlayerWon ? "the player won" : "the player lost");
				}
			default:
				return;
			}
		}

		void StartTicking()
		{
			if (g_ticking.exchange(true)) return;
			std::thread([] {
				while (g_ticking) {
					std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>(kTickSecs * 1000.0f)));
					SKSE::GetTaskInterface()->AddTask([] { Tick(); });
				}
			}).detach();
		}

		struct Sinks final : RE::BSTEventSink<RE::MenuOpenCloseEvent>, RE::BSTEventSink<RE::TESEnterBleedoutEvent>, RE::BSTEventSink<RE::TESTopicInfoEvent>
		{
			static Sinks* Get()
			{
				static Sinks s;
				return &s;
			}

			// a fighter knocked down: down from that moment, however soon they are up again (an Essential challenger with
			// Fortify Health was up within a third of a second, between two of the half-second ticks, twice over)
			RE::BSEventNotifyControl ProcessEvent(const RE::TESEnterBleedoutEvent* a_e, RE::BSTEventSource<RE::TESEnterBleedoutEvent>*) override
			{
				auto* a = a_e && a_e->actor ? a_e->actor->As<RE::Actor>() : nullptr;
				if (!a) return RE::BSEventNotifyControl::kContinue;
				SKSE::GetTaskInterface()->AddTask([h = a->GetHandle()] {
					std::lock_guard l(g_lock);
					auto  a = h.get();
					auto& r = g_run;
					if (!a || r.phase != Phase::kFight) return;
					if (a->IsPlayerRef()) {
						if (!r.playerDown) Note("the player is knocked down");
						r.playerDown = true;
					} else if (auto* f = FighterOf(a.get()); f && !f->down) {
						f->down = true;
						Note(fmt::format("{:08X} is knocked down", a->GetFormID()));
					}
				});
				return RE::BSEventNotifyControl::kContinue;
			}

			// the challenger's line at the end began (the log says so, or that it did not play)
			RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_e, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
			{
				if (!a_e || !a_e->speakerRef || a_e->type.get() != RE::TESTopicInfoEvent::TopicInfoEventType::kTopicBegin) return RE::BSEventNotifyControl::kContinue;
				SKSE::GetTaskInterface()->AddTask([h = a_e->speakerRef->GetHandle(), info = a_e->topicInfoFormID] {
					std::lock_guard l(g_lock);
					auto& r = g_run;
					if (r.phase != Phase::kRelease || !r.lineTopic || r.lineBegan) return;
					auto  s = h.get();
					auto  c = r.challenger.get();
					auto* ti = RE::TESForm::LookupByID<RE::TESTopicInfo>(info);
					auto* topic = Hall<RE::TESTopic>(r.lineTopic);
					if (!s || !c || s.get() != c.get() || !ti || !topic || ti->parentTopic != topic) return;
					r.lineBegan = true;
					Note(fmt::format("{:08X} says the line ({:08X})", c->GetFormID(), info));
				});
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (!a_e || a_e->menuName != RE::DialogueMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
				const bool opening = a_e->opening;
				SKSE::GetTaskInterface()->AddTask([opening] {
					std::lock_guard l(g_lock);
					auto& r = g_run;
					if (r.phase != Phase::kApproach) return;
					if (opening) {
						// the challenger's talk (the force-greet's), not someone else's
						auto* mtm = RE::MenuTopicManager::GetSingleton();
						auto  speaker = mtm ? mtm->speaker.get() : RE::NiPointer<RE::TESObjectREFR>();
						if (!speaker || speaker.get() == r.challenger.get().get()) {
							r.talked = true;
							r.menuClosed = false;
						}
					} else if (r.talked) {
						r.menuClosed = true;
						r.closedFor = 0.0f;
					}
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	namespace
	{
		std::atomic<bool> g_on{ true };   // MCM > NPC Adventurers
	}

	void SetOn(bool a_on)
	{
		g_on = a_on;
		if (auto* g = Hall<RE::TESGlobal>(kOnGlobal)) g->value = a_on ? 1.0f : 0.0f;   // (the log: Papyrus.cpp's one line for the switches)
	}

	bool On() { return g_on; }

	bool FightMinded(RE::Actor* a_actor)
	{
		// (no g_lock: recruiting's beat asks too) challenges off: none, and no roll made (a roll kept from before stands)
		auto* minded = Hall<RE::TESFaction>(kFightMinded);
		if (!g_on || !a_actor || !minded) return false;
		const int t = Visitors::Temper(a_actor);
		if (t != 2 && t != 3) return false;
		if (const int rank = a_actor->GetFactionRank(minded, false); rank >= kNotMinded) return rank >= kMinded;
		thread_local std::mt19937 rng{ std::random_device{}() };
		const bool yes = std::uniform_real_distribution<float>(0.0f, 100.0f)(rng) < g_chance.load();
		a_actor->AddToFaction(minded, static_cast<std::int8_t>(yes ? kMinded : kNotMinded));
		if (yes) SKSE::log::info("Challenge: {:08X} (temperament {}) fight-minded", a_actor->GetFormID(), t);
		else SKSE::log::debug("Challenge: {:08X} (temperament {}) not fight-minded", a_actor->GetFormID(), t);
		return yes;
	}

	int FightPlace(RE::Actor* a_with)
	{
		if (!a_with || !NotHere(a_with).empty()) return 0;
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* main = MainCell();
		return main && pc && pc->GetParentCell() == main ? 2 : 1;
	}

	std::string StartFight(RE::Actor* a_actor)
	{
		std::lock_guard l(g_lock);
		if (!g_on) return "challenges are off (MCM)";
		if (g_run.phase != Phase::kIdle) return "a challenge is under way";
		if (!a_actor || a_actor->IsDead() || !Quest()) return "no adventurer, or no challenge records";
		if (Guild::Rank() < 0) return "the player is not registered with the Guild";
		if (const auto why = NotHere(a_actor); !why.empty()) return why;
		// met, as the meeting marks one (Beat): a fight-minded one fought this way never walks up with a challenge after it
		if (auto* minded = Hall<RE::TESFaction>(kFightMinded)) a_actor->AddToFaction(minded, static_cast<std::int8_t>(kMet));
		Start(a_actor, { a_actor }, false, "asked for before joining");
		g_run.recruit = true;
		Note("the player accepts the fight");
		if (g_run.hall) StepOut();
		else BeginFight();
		return "";
	}

	void LoadConfig()
	{
		Settings c;
		try {
			std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/guild.json");
			if (f) {
				auto j = nlohmann::json::parse(f, nullptr, true, true);
				if (j.contains("challenges")) {
					const auto& b = j.at("challenges");
					c.chance = std::clamp(b.value("chance", c.chance), 0.0f, 100.0f);
					c.dungeonRepShare = std::max(0.0f, b.value("dungeonRepShare", c.dungeonRepShare));
					c.renown = std::max(0.0f, b.value("renown", c.renown));
				}
			}
		} catch (const std::exception& e) {
			SKSE::log::error("Challenge: guild.json: {}", e.what());
		}
		std::lock_guard l(g_lock);
		g_cfg = c;
		g_chance = c.chance;
		SKSE::log::info("Challenge: {}% of Arrogant and Brute adventurers fight-minded; Reputation a cleared dungeon's x {}, Renown {}", c.chance, c.dungeonRepShare, c.renown);
	}

	void Install()
	{
		if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(Sinks::Get());
		if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
			events->AddEventSink<RE::TESEnterBleedoutEvent>(Sinks::Get());
			events->AddEventSink<RE::TESTopicInfoEvent>(Sinks::Get());
		}
		SKSE::log::info("Challenge: watching the dialogue menu and knock-downs");
	}

	void Beat()
	{
		std::lock_guard l(g_lock);
		// the hall's challengers on their way out: taken away once nobody sees them
		std::erase_if(g_leaving, [](const RE::ActorHandle& h) {
			auto a = h.get();
			if (!a || a->IsDeleted()) return true;
			if (a->IsDead()) {   // a body: lootable until it is far and unseen (Fallen.cpp)
				Visitors::Unhold(a.get());
				Fallen::Keep(a.get());
				return true;
			}
			if (!Away(a.get()) || Seen(a.get(), kSight)) return false;
			Visitors::Unmake(a.get());
			Visitors::Unhold(a.get());
			return true;
		});
		// challenges turned off with one under way: called off, as DevBench's end (everyone stands down, nothing won or lost);
		// one already decided (kRelease) ends on its own. Not while the game is paused (the MCM's own menu)
		if (!g_on && g_run.phase != Phase::kIdle && g_run.phase != Phase::kRelease) {
			if (auto* ui = RE::UI::GetSingleton(); !ui || !ui->GameIsPaused()) CallOff("challenges turned off (MCM)");
			return;
		}
		if (g_run.phase != Phase::kIdle || g_cfg.chance <= 0.0f || !g_on) return;
		if (Guild::Rank() < 0) return;   // nobody challenges a player the Guild has not registered
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* pl = RE::ProcessLists::GetSingleton();
		auto* minded = Hall<RE::TESFaction>(kFightMinded);
		if (!pc || !pl || !minded || pc->IsDead() || pc->IsInCombat() || !Quest()) return;
		if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) return;
		for (auto& h : pl->highActorHandles) {
			auto a = h.get();
			if (!a || a->IsDead() || a->IsInCombat() || !Visitors::IsVisitor(a.get()) || a->GetFactionRank(minded, false) == kMet) continue;
			if (NamedParties::IsNamed(a.get())) continue;   // no named party challenges the player
			if (TagAlong::Busy(a.get())) continue;   // a party in a tag-along never challenges
			const int temper = Visitors::Temper(a.get());
			if (temper != 2 && temper != 3) continue;
			if (!Seen(a.get(), kMeet)) continue;
			// in a party only the leader challenges; a lone one for themselves
			const auto group = GroupOf(a.get());
			if (group.empty() || group.front() != a.get()) continue;
			// the meeting: the one roll (made here, or already by recruiting); a fight-minded one is met only once
			if (!FightMinded(a.get())) continue;
			a->AddToFaction(minded, static_cast<std::int8_t>(kMet));
			const bool party = group.size() > 1;
			if (const auto why = NotHere(a.get()); !why.empty()) {
				Note(fmt::format("{:08X} would challenge, but not here: {}", a->GetFormID(), why));
				continue;
			}
			Start(a.get(), group, party, "met");
			return;
		}
	}

	namespace
	{
		RE::Actor* ActorOf(RE::FormID a_id)
		{
			auto* a = a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr;
			return a && !a->IsDeleted() && !a->IsDisabled() ? a : nullptr;
		}

		// g_lock held. The run the co-save kept, taken up again where it was: the challenger's faction and alias (the walk
		// up's force-greet), the fight faction, Confidence 4 and the Essential aliases of the fighters, the hall's visitors
		// held, the state global. False when it cannot go on (the challenger gone or dead)
		bool Resume(const Saved& a_s)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* c = ActorOf(a_s.challenger);
			auto* fight = Hall<RE::TESFaction>(kFightFaction);
			auto* challenger = Hall<RE::TESFaction>(kChallengerFaction);
			if (!pc || !c || c->IsDead() || !Quest() || !challenger || a_s.phase <= static_cast<int>(Phase::kIdle) || a_s.phase > static_cast<int>(Phase::kRelease))
				return false;
			Run r;
			r.phase = static_cast<Phase>(a_s.phase);
			r.party = a_s.party;
			r.hall = a_s.hall;
			r.talked = a_s.talked;
			r.menuClosed = a_s.talked;   // (no talk is open at a load: one opened before the save closed without a reply)
			r.held = a_s.held;
			r.playerDown = a_s.playerDown;
			r.recruit = a_s.recruit;
			r.outcome = a_s.outcome;
			r.challenger = c->GetHandle();
			for (const auto id : a_s.group)
				if (auto* a = ActorOf(id)) r.group.push_back(a->GetHandle());
			if (r.group.empty() || r.group.front() != r.challenger) r.group.insert(r.group.begin(), r.challenger);
			auto side = [](const std::vector<SavedFighter>& a_from, std::vector<Fighter>& a_to) {
				for (const auto& f : a_from)
					if (auto* a = ActorOf(f.id)) a_to.push_back({ a->GetHandle(), f.down, f.confidence });
			};
			side(a_s.foes, r.foes);
			side(a_s.allies, r.allies);
			r.since = r.outsideSince = Clock::now();
			r.pollAt = Hours() + std::max(0.0f, a_s.pollLeft);
			g_run = std::move(r);
			auto& g = g_run;
			c->AddToFaction(challenger, static_cast<std::int8_t>(g.party ? 1 : 0));
			Force(kAliasChallenger, c);
			if (g.phase >= Phase::kFight && g.phase <= Phase::kEnding) {
				Force(kAliasPlayer, pc);
				if (g.phase == Phase::kFight && fight) pc->AddToFaction(fight, 0);
				for (int s = 0; s < 2; ++s) {
					auto& list = s == 0 ? g.foes : g.allies;
					for (std::size_t i = 0; i < list.size(); ++i)
						if (auto a = list[i].actor.get()) {
							Force((s == 0 ? kAliasFoe : kAliasAlly) + static_cast<std::uint32_t>(i), a.get());
							if (g.phase != Phase::kFight) continue;
							if (fight) a->AddToFaction(fight, 0);
							if (list[i].confidence >= 0.0f) a->AsActorValueOwner()->SetActorValue(RE::ActorValue::kConfidence, 4.0f);
						}
				}
			}
			if (g.held)
				for (auto& h : g.group)
					if (auto a = h.get(); a && !a->IsDead()) Visitors::Hold(a.get());
			const State st = g.phase == Phase::kApproach ? (g.hall ? kApproachHall : kApproachWild) :
			                 g.phase == Phase::kStepOut  ? kStepOut :
			                 g.phase == Phase::kFight    ? kFighting :
			                                               kEnding;
			SetState(st);
			c->EvaluatePackage(true, false);
			constexpr const char* kPhases[] = { "none", "approaching", "stepping outside", "fighting", "standing down", "the last word" };
			Note(fmt::format("taken up again after the load: {} {:08X}, {} foe(s), {} with the player", kPhases[a_s.phase], c->GetFormID(), g.foes.size(), g.allies.size()));
			StartTicking();
			return true;
		}
	}

	void OnGameLoaded()
	{
		// challenges as this save left it, before a challenge it holds is taken up (the menu's own setting reaches the DLL
		// later, from Papyrus: a beat before it would call off a challenge this save has on)
		if (auto* on = Hall<RE::TESGlobal>(kOnGlobal)) g_on = on->value != 0.0f;
		Saved s;
		{
			std::lock_guard m(g_savedLock);
			s = std::exchange(g_saved, Saved{});
		}
		std::lock_guard l(g_lock);
		g_leaving.clear();
		g_run = Run{};
		if (s.phase != static_cast<int>(Phase::kIdle) && Resume(s)) return;
		// not taken up again (none in the co-save, or the challenger gone): what the run changed put back. Each foe's own
		// Confidence from the co-save; one in the challenger's faction with none kept there (a save from before the co-save
		// kept the run) and still at the fight's 4: its base record's. Then the factions and the aliases (Essential) let go
		auto* fight = Hall<RE::TESFaction>(kFightFaction);
		auto* challenger = Hall<RE::TESFaction>(kChallengerFaction);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* pl = RE::ProcessLists::GetSingleton();
		if (!Quest() || !pc) return;
		int                     found = 0, restored = 0;
		std::vector<RE::Actor*> kept;
		for (const auto& f : s.foes)
			if (auto* a = ActorOf(f.id)) {
				kept.push_back(a);
				if (f.confidence >= 0.0f) {
					a->AsActorValueOwner()->SetActorValue(RE::ActorValue::kConfidence, f.confidence);
					++restored;
				}
			}
		if (fight && pc->IsInFaction(fight)) {
			pc->AddToFaction(fight, -1);
			++found;
		}
		auto letGo = [&](RE::Actor* a) {
			if (fight && a->IsInFaction(fight)) {
				a->AddToFaction(fight, -1);
				++found;
			}
			if (challenger && a->IsInFaction(challenger)) {
				a->AddToFaction(challenger, -1);
				++found;
				if (std::ranges::find(kept, a) == kept.end() && a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kConfidence) == 4.0f)
					if (auto* npc = a->GetActorBase()) {
						a->AsActorValueOwner()->SetActorValue(RE::ActorValue::kConfidence, static_cast<float>((npc->aiData.confidence1 ? 1 : 0) + (npc->aiData.confidence2 ? 2 : 0) + (npc->aiData.confidence3 ? 4 : 0)));
						++restored;
					}
			}
		};
		for (const auto* list : { &s.foes, &s.allies })
			for (const auto& f : *list)
				if (auto* a = ActorOf(f.id)) letGo(a);
		if (auto* a = ActorOf(s.challenger)) letGo(a);
		if (pl)
			for (auto& h : pl->highActorHandles)
				if (auto a = h.get()) letGo(a.get());
		// the hall's challengers held outside (Visitors left them to this at the load): on their way out, as after any
		// challenge there
		if (s.held)
			for (const auto id : s.group)
				if (auto* a = ActorOf(id)) {
					Visitors::Hold(a);
					if (!a->IsDead()) Visitors::SetStepOf(a, kStepLeave);
					g_leaving.push_back(a->GetHandle());
				}
		Script("ClearAliases", static_cast<RE::TESQuest*>(Quest()), static_cast<std::int32_t>(0), static_cast<std::int32_t>(kAliasLast));
		SetState(kNone);
		if (found || restored || s.phase)
			SKSE::log::info("Challenge: a challenge in the save let go ({} in its factions, {} Confidence put back)", found, restored);
	}

	nlohmann::json Save()
	{
		std::lock_guard l(g_lock);
		const auto& r = g_run;
		if (r.phase == Phase::kIdle) return nullptr;
		auto id = [](const RE::ActorHandle& h) {
			auto a = h.get();
			return a ? a->GetFormID() : 0u;
		};
		auto side = [&](const std::vector<Fighter>& a_list) {
			auto out = nlohmann::json::array();
			for (const auto& f : a_list) out.push_back({ { "id", id(f.actor) }, { "down", f.down }, { "confidence", f.confidence } });
			return out;
		};
		auto group = nlohmann::json::array();
		for (const auto& h : r.group) group.push_back(id(h));
		return { { "phase", static_cast<int>(r.phase) }, { "party", r.party }, { "hall", r.hall },
			{ "talked", r.talked }, { "held", r.held }, { "playerDown", r.playerDown }, { "recruit", r.recruit }, { "outcome", r.outcome },
			{ "challenger", id(r.challenger) }, { "group", group }, { "foes", side(r.foes) }, { "allies", side(r.allies) },
			{ "pollLeft", std::max(0.0f, r.pollAt - Hours()) } };
	}

	void Load(const nlohmann::json& a_j)
	{
		Saved s;
		auto* ser = SKSE::GetSerializationInterface();
		auto  resolve = [&](RE::FormID a_old) {
			RE::FormID now = 0;
			return a_old && ser && ser->ResolveFormID(a_old, now) ? now : 0u;
		};
		try {
			if (a_j.is_object()) {
				s.phase = a_j.value("phase", 0);
				s.party = a_j.value("party", false);
				s.hall = a_j.value("hall", false);
				s.talked = a_j.value("talked", false);
				s.held = a_j.value("held", false);
				s.playerDown = a_j.value("playerDown", false);
				s.recruit = a_j.value("recruit", false);
				s.outcome = a_j.value("outcome", 0);
				s.challenger = resolve(a_j.value("challenger", 0u));
				s.pollLeft = a_j.value("pollLeft", kPollHours);
				for (auto& v : a_j.value("group", nlohmann::json::array()))
					if (const auto id = resolve(v.get<RE::FormID>())) s.group.push_back(id);
				for (auto& v : a_j.value("foes", nlohmann::json::array()))
					if (const auto id = resolve(v.value("id", 0u))) s.foes.push_back({ id, v.value("down", false), v.value("confidence", -1.0f) });
				for (auto& v : a_j.value("allies", nlohmann::json::array()))
					if (const auto id = resolve(v.value("id", 0u))) s.allies.push_back({ id, v.value("down", false), v.value("confidence", -1.0f) });
			}
		} catch (const std::exception& e) {
			SKSE::log::error("Challenge: co-save: {}", e.what());
		}
		std::lock_guard m(g_savedLock);
		g_saved = std::move(s);
	}

	void Revert()
	{
		std::lock_guard m(g_savedLock);
		g_saved = Saved{};
	}

	bool HeldBySave(RE::Actor* a_actor)
	{
		std::lock_guard m(g_savedLock);
		return a_actor && g_saved.held && g_saved.phase != static_cast<int>(Phase::kIdle) &&
		       std::ranges::find(g_saved.group, a_actor->GetFormID()) != g_saved.group.end();
	}

	void Choose(int a_choice)
	{
		SKSE::GetTaskInterface()->AddTask([a_choice] {
			std::lock_guard l(g_lock);
			auto& r = g_run;
			if (r.phase != Phase::kApproach) {
				SKSE::log::info("Challenge: reply {} with no challenge waiting for one", a_choice);
				return;
			}
			auto c = r.challenger.get();
			r.menuClosed = false;
			if (a_choice == 0 || !c) return Cleanup("the player walked away");
			// (1, the brawl's reply in a save from before the fight was the only one: the fight as well)
			Note("the player accepts the fight");
			if (r.hall) StepOut();
			else BeginFight();
		});
	}

	std::string DebugMake(int a_kind, int a_temper, int a_rank)
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* cell = pc ? pc->GetParentCell() : nullptr;
		if (!pc || !cell || !Quest()) return "no game, or no challenge records in the hall's plugin";
		{
			std::lock_guard l(g_lock);
			if (g_run.phase != Phase::kIdle) return "a challenge is already under way (DebugAdvChallengeEnd)";
		}
		if (!cell->IsExteriorCell()) return "indoors: a challenge on the road is made outdoors";
		if (Settled(WhereIs(pc))) return "in a town or settlement: no challenge there";

		const int temper = std::clamp(a_temper, 2, 3);
		std::vector<RE::Actor*> made;
		Visitors::DebugForceTemper(temper);
		const auto why = Roads::MeetChallenger(a_kind == 1 ? 3 : 1, a_rank, made);
		Visitors::DebugForceTemper(-1);
		if (!why.empty()) return "none made: " + why;
		auto* lead = made.front();
		if (!Visitors::VoiceFits(lead, temper))
			return fmt::format("{:08X} made, but no kind with a voice for temperament {} came up: on the road as any adventurer; try again", lead->GetFormID(), temper);
		const float d = lead->GetPosition().GetDistance(pc->GetPosition());
		std::vector<RE::ActorHandle> group;
		for (auto* a : made) group.push_back(a->GetHandle());
		SKSE::GetTaskInterface()->AddTask([group, temper, a_kind] {
			std::lock_guard l(g_lock);
			std::vector<RE::Actor*> who;
			for (auto& h : group)
				if (auto a = h.get(); a && !a->IsDead()) who.push_back(a.get());
			if (who.empty() || g_run.phase != Phase::kIdle) return;
			Visitors::DebugSetTemper(who.front(), temper);
			// the one roll forced: fight-minded. The meeting (Meet) challenges, as for anyone: in the player's sight within kMeet
			if (auto* minded = Hall<RE::TESFaction>(kFightMinded)) who.front()->AddToFaction(minded, static_cast<std::int8_t>(kMinded));
			Note(fmt::format("DevBench: {:08X} made fight-minded, temperament {}: the meeting challenges in the player's sight", who.front()->GetFormID(), temper));
		});
		return fmt::format("made: {} {:08X} level {}, {:.0f} away on the road, {} ({}), temperament {}, fight-minded; the challenge comes at the meeting (in sight within {:.0f})",
			lead->GetDisplayFullName(), lead->GetFormID(), lead->GetLevel(), d, a_kind == 1 ? "a party's leader" : "alone", made.size(), temper, kMeet);
	}

	std::string DebugStart(int a_kind, int a_temper)
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* pl = RE::ProcessLists::GetSingleton();
		if (!pc || !pl || !Quest()) return "no game, or no challenge records in the hall's plugin";
		{
			std::lock_guard l(g_lock);
			if (g_run.phase != Phase::kIdle) return "a challenge is already under way (DebugAdvChallengeEnd)";
		}

		RE::Actor* best = nullptr;
		float      bestD = 1e30f;
		std::size_t size = 0;
		int         unvoiced = 0;   // the ones passed over: their voice has no lines for the temperament asked
		for (auto& h : pl->highActorHandles) {
			auto a = h.get();
			if (!a || a->IsDead() || !a->Is3DLoaded() || !Visitors::IsVisitor(a.get()) || TagAlong::Busy(a.get()) || !Near(pc, a.get(), kLostOutdoors)) continue;
			const auto group = GroupOf(a.get());
			if (group.empty() || group.front() != a.get() || (a_kind == 1) != (group.size() > 1)) continue;
			if (a_temper >= 2 && !Visitors::VoiceFits(a.get(), std::min(a_temper, 3))) {
				++unvoiced;
				continue;
			}
			if (const float d = a->GetPosition().GetDistance(pc->GetPosition()); d < bestD) {
				bestD = d;
				best = a.get();
				size = group.size();
			}
		}
		if (!best && unvoiced > 0)
			return fmt::format("{} nearby, but no voice with lines for temperament {} (DebugAdvForceTemper({}), then DebugRoad or DebugVisit)", unvoiced, std::min(a_temper, 3),
				std::min(a_temper, 3));
		if (!best) return a_kind == 1 ? "no party leader nearby (DebugRoad(3) or DebugVisit(3))" : "no lone adventurer nearby (DebugRoad(1) or DebugVisit(1))";
		if (const auto why = NotHere(best); !why.empty()) return fmt::format("{:08X} cannot challenge here: {}", best->GetFormID(), why);
		const int temper = a_temper >= 2 ? std::min(a_temper, 3) : Visitors::Temper(best);
		if (temper != 2 && temper != 3) return fmt::format("{:08X} is temperament {}: pass 2 (Arrogant) or 3 (Brute)", best->GetFormID(), temper);
		if (auto* minded = Hall<RE::TESFaction>(kFightMinded); minded && best->GetFactionRank(minded, false) == kMet)
			return fmt::format("{:08X} has met the player: a challenger is met once (DebugAdvChallengeMake for a new one)", best->GetFormID());
		const auto handle = best->GetHandle();
		SKSE::GetTaskInterface()->AddTask([handle, a_temper, a_kind] {
			std::lock_guard l(g_lock);
			auto a = handle.get();
			if (!a || g_run.phase != Phase::kIdle) return;
			if (a_temper >= 2) Visitors::DebugSetTemper(a.get(), std::min(a_temper, 3));
			// (as DebugMake's) the roll forced; the meeting challenges in the player's sight
			if (auto* minded = Hall<RE::TESFaction>(kFightMinded)) a->AddToFaction(minded, static_cast<std::int8_t>(kMinded));
			Note(fmt::format("DevBench: {:08X} made fight-minded: the meeting challenges in the player's sight", a->GetFormID()));
		});
		return fmt::format("queued: {} {:08X}, {:.0f} away, {} ({}), temperament {}, made fight-minded; the challenge comes at the meeting (in sight within {:.0f})",
			best->GetDisplayFullName(), best->GetFormID(), bestD, a_kind == 1 ? "a party's leader" : "alone", size, temper, kMeet);
	}

	std::string DebugOutcome(bool a_playerWins)
	{
		SKSE::GetTaskInterface()->AddTask([a_playerWins] {
			std::lock_guard l(g_lock);
			if (g_run.phase == Phase::kFight) Decide(a_playerWins, "DevBench");
		});
		return "queued (only a fight under way ends)";
	}

	std::string DebugEnd()
	{
		SKSE::GetTaskInterface()->AddTask([] {
			std::lock_guard l(g_lock);
			if (g_run.phase != Phase::kIdle) CallOff("DevBench");
		});
		return "queued";
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		const auto& r = g_run;
		constexpr const char* kPhases[] = { "none", "approaching", "stepping outside", "fighting", "standing down", "the last word" };
		auto*       g = Hall<RE::TESGlobal>(kStateGlobal);
		std::string out = fmt::format("challenge: {} (state global {}); settings: {}% fight-minded, Reputation {} (a cleared dungeon's x {}), Renown {}; {} leaving; last: {}",
			kPhases[static_cast<int>(r.phase)], g ? g->value : -1.0f, g_cfg.chance, static_cast<float>(Guild::DungeonRep(Guild::Rank())) * g_cfg.dungeonRepShare,
			g_cfg.dungeonRepShare, g_cfg.renown, g_leaving.size(), g_last);
		if (r.phase == Phase::kIdle) return out;
		auto c = r.challenger.get();
		out += fmt::format("\nchallenger {:08X} {} temperament {}; {}{}; outcome {}", c ? c->GetFormID() : 0u, c ? c->GetDisplayFullName() : "(gone)",
			c ? Visitors::Temper(c.get()) : -1, r.party ? fmt::format("a party of {}", r.group.size()) : "alone", r.hall ? ", at the Guild Hall" : "", r.outcome);
		if (r.recruit) out += " (asked for before joining)";
		auto line = [](const char* a_side, const std::vector<Fighter>& a_list) {
			std::string s = fmt::format("\n{}:", a_side);
			for (auto& f : a_list) {
				auto a = f.actor.get();
				s += fmt::format(" {:08X}{}{}", a ? a->GetFormID() : 0u, f.down ? " (down)" : "", a && a->IsEssential() ? " essential" : "");
			}
			return s;
		};
		out += line("foes", r.foes) + line("with the player", r.allies) + fmt::format("\nplayer {}", r.playerDown ? "down" : "standing");
		return out;
	}
}
