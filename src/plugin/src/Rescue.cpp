// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Rescue.h"

#include "Fallen.h"
#include "Guild.h"
#include "Loc.h"
#include "Party.h"
#include "PrismaToast.h"
#include "RankCore.h"
#include "Recruit.h"
#include "Roads.h"
#include "Visitors.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

namespace AG::Rescue
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		// npcgen's rescue block (0xA400, in this order): the quest, the adventurers' faction (rank 0 one of them, 1 the one who
		// thanks, 2 the one who thanks and may be asked to join), the attackers' faction, the state global; then, among the
		// topics, the call for help. The attackers' lists (0xA500 on) are named by rescue_strength.json (below)
		constexpr RE::FormID kQuest = 0xA400, kFaction = 0xA401, kFoeFaction = 0xA402, kStateGlobal = 0xA403, kTopicCall = 0xA405;
		// npcgen's interactions' switches (0x9F50-0x9F5F): AGAdvRescueOn, 1 while rescues are on (it comes back with a save)
		constexpr RE::FormID kOnGlobal = 0x9F53;
		// the quest's aliases: 0 the leader (after the fight, the one who thanks), 1-3 the others, 4-9 and 11-14 the attackers
		// (the strength budget's at most ten), 10 where they walk on to
		constexpr std::uint32_t kAliasLeader = 0, kLastAdventurer = 3, kAliasOnward = 10, kLastAlias = 14;
		constexpr std::array<std::uint32_t, 10> kFoeAliases{ 4, 5, 6, 7, 8, 9, 11, 12, 13, 14 };
		// the state global: what the packages and lines see
		enum State : int { kNone = 0, kStandoff = 1, kFight = 2, kThanks = 3, kOnward = 4, kThere = 5 };
		constexpr const char* kStateNames[] = { "none", "the standoff", "the fight", "the thanks", "onward to an inn", "there" };
		// kRescued: helped by the player, as the party moves on (all but the one who may join): a party member's own answers to
		// "Want to join me?" (npcgen); never removed, as the others
		enum Rank : int { kOne = 0, kThanker = 1, kMayJoin = 2, kRescued = 3 };
		enum Kind : int { kOutlawKind = 0, kBeastKind = 1, kUndeadKind = 2, kMageKind = 3, kThalmorKind = 4, kKinds = 5 };
		constexpr const char* kKindNames[] = { "outlaws", "beasts", "undead and vampires", "mages", "Thalmor" };
		// the step faction's rank for the group (the hall's visit 1-8, the road's 9-11, the tag-along's 12): no package of the
		// hall's, the road's or the tag-along's applies to them, and the loads of those leave them to this file
		constexpr int kStep = 13;
		constexpr RE::FormID kGold = 0x00000F;    // Gold001
		constexpr std::size_t kFoeSlots = kFoeAliases.size();

		constexpr float kGrace = 10.0f;          // the road's: none taken away in their first seconds (their 3D is still loading)
		constexpr float kFoesWait = 15.0f;       // the attackers in their aliases by then (placed by the game's script), or none will be
		constexpr float kGone = 11000.0f;        // the road's: farther than this, not loaded, or in another place: away
		constexpr float kSight = 8000.0f;        // the road's: nearer than this and in the player's line of sight: seen
		constexpr float kPresent = 4096.0f;      // the challenge's: a party member this near the player was along
		constexpr float kEngage = 4096.0f;       // an idle one of either side is set on the nearest of the other within this
		// the call for help: said while the player is this near the one who calls, or within hearing and in sight of them, and
		// again every kCallEvery seconds until the player's side helps
		constexpr float kCallNear = 1500.0f, kCallEvery = 12.0f;
		// the player this far from the one who thanks: the talk is off. Outdoors 5000: the ForceGreetLoc radius of all 302
		// vanilla ForceGreet packages, and GMST fFleeDistanceExterior; indoors 3000: GMST fFleeDistanceInterior
		constexpr float kLostOutdoors = 5000.0f, kLostIndoors = 3000.0f;
		constexpr float kArrive = 400.0f;        // the road's: the leader this near the inn: there
		constexpr float kMenuGraceSecs = 2.0f;   // the tag-along's
		// the thanks has no wall-clock limit, as no vanilla force-greet has (WEJS03's thanks stays until the encounter
		// unloads): it ends on distance (above), or at WEScript's poll (StopQuestWhenAliasesUnload, every
		// StopQuestPollingFrequencey = 1.0 game hour) when the talk never came
		constexpr float kPollHours = 1.0f;

		struct Settings
		{
			float              chance{ 25.0f };            // of the road's groups, the percent in trouble
			float              hearing{ 3000.0f };         // the player this near: the fight starts
			// the attackers (the strength budget): added until their strength reaches k x the group's, by its size 1-4
			std::array<float, 4> k{ 1.0f, 1.0f, 1.2f, 1.15f };
			std::array<float, 5> rankFactor{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };   // ... and x this, by the leader's rank E-A
			int                cap{ 10 };                  // ... at most this many (the quest's attacker aliases)
			float              chiefOver{ 1.3f };          // a chief alone stronger than this x the budget is left out
			std::unordered_map<std::string, float> weights;   // a ladder's attackers counted at this x their strength (1 if not named)
			std::array<float, kKinds> kinds{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };   // the kinds' weights: outlaws, beasts, undead and vampires, mages, Thalmor
			float              giftShare{ 0.25f };         // the thanks' gift, whoever thanks: this share of a cleared dungeon's gold at the player's rank (dungeonGold), rounded down
			float              dungeonRepShare{ 0.5f };    // Guild Reputation for a party in trouble helped: this share of a cleared dungeon's at the player's rank (dungeonRep)
			float              renown{ 3.0f };             // the player's party's Renown for it, with a member of the party along
		};

		struct Run
		{
			bool                         active = false;
			bool                         lost = false;        // all of them fell; the attackers are left to the game until taken away
			bool                         rewarded = false;
			bool                         gifted = false;
			bool                         talked = false;      // the thanks' talk opened
			bool                         menuClosed = false;
			bool                         noticed = false;     // the fight's notice shown
			bool                         called = false;      // the call for help said at least once
			int                          state = kNone;
			int                          kind = -1;
			int                          expected = 0;        // attackers asked of the game
			int                          foesSeen = 0;        // the most of them seen in their aliases
			RE::BGSLocation*             hold = nullptr;
			RE::ObjectRefHandle          foeMarker;
			std::vector<RE::ActorHandle> who;    // [0] the leader; after the fight, the one who thanks
			std::vector<RE::ActorHandle> foes;
			Clock::time_point            made{}, since{}, menuClosedAt{}, calledAt{};
			float                        pollAt = 0.0f;       // the thanks: the game hour of WEScript's poll
		};

		std::mutex              g_lock;
		Settings                g_cfg;
		Run                     g_run;
		// the attackers' bodies of a party in trouble all fallen, left once the run ended: taken away once far and unseen
		// (a save holds none: the load takes away every attacker not in an alias)
		std::vector<RE::ActorHandle> g_left;
		std::atomic<bool>       g_helped{ false };   // the player's side hit one of the attackers (the hit sink); in the co-save
		std::atomic<bool>       g_savedHelped{ false };   // the co-save's, read before OnGameLoaded
		std::atomic<float>      g_savedPollLeft{ 1.0f };
		std::mutex              g_idsLock;           // (the hit sink's: only this, never g_lock)
		std::vector<RE::FormID> g_foeIds;
		std::vector<RE::FormID> g_whoIds;            // (g_idsLock) the party, its leader first: PartyOf, asked from Recruit's lock
		std::mt19937            g_rng{ std::random_device{}() };
		std::string             g_last = "none yet";

		float Secs(Clock::time_point a_since) { return std::chrono::duration<float>(Clock::now() - a_since).count(); }
		float Hours()
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? cal->GetCurrentGameTime() * 24.0f : 0.0f;
		}

		void Note(std::string a_what)
		{
			SKSE::log::info("Rescue: {}", a_what);
			g_last = std::move(a_what);
		}

		template <class T>
		T* Hall(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kPlugin) ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
		}
		RE::TESQuest* Quest() { return Hall<RE::TESQuest>(kQuest); }

		void SetState(int a_state)
		{
			g_run.state = a_state;
			g_run.since = Clock::now();
			if (auto* g = Hall<RE::TESGlobal>(kStateGlobal)) g->value = static_cast<float>(a_state);
		}

		void Force(std::uint32_t a_alias, RE::TESObjectREFR* a_ref)
		{
			if (auto* q = Quest(); q && a_ref) q->ForceRefIntoAlias(a_alias, a_ref);
		}
		RE::TESObjectREFR* AliasRef(RE::TESQuest* a_quest, std::uint32_t a_alias)
		{
			if (!a_quest) return nullptr;
			for (auto* al : a_quest->aliases)
				if (al && al->aliasID == a_alias)
					if (auto* ra = skyrim_cast<RE::BGSRefAlias*>(al)) return ra->GetReference();
			return nullptr;
		}

		// a script's global function (the hall's: AGAdvRescue, AGAdvTag; AG's: AG_QuestHelper)
		template <class... Args>
		void Script(const char* a_class, const char* a_fn, Args... a_args)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(std::move(a_args)...);
			vm->DispatchStaticCall(a_class, a_fn, args, cb);
			delete args;
		}
		void ClearAliases(std::uint32_t a_from, std::uint32_t a_to)
		{
			Script("AGAdvTag", "ClearAliases", static_cast<RE::TESQuest*>(Quest()), static_cast<std::int32_t>(a_from), static_cast<std::int32_t>(a_to));
		}
		// a line said outside a talk (AG_QuestHelper.SayLine: ObjectReference.Say)
		void Say(RE::Actor* a_actor, RE::FormID a_topic)
		{
			auto* topic = Hall<RE::TESTopic>(a_topic);
			if (!a_actor || !topic) return;
			Script("AG_QuestHelper", "SayLine", static_cast<RE::TESObjectREFR*>(a_actor), static_cast<RE::TESTopic*>(topic));
		}

		// the same place: one interior, or outdoors in one worldspace
		bool SamePlace(RE::TESObjectREFR* a_a, RE::TESObjectREFR* a_b)
		{
			auto* ca = a_a ? a_a->GetParentCell() : nullptr;
			auto* cb = a_b ? a_b->GetParentCell() : nullptr;
			if (!ca || !cb) return false;
			return ca == cb || (ca->IsExteriorCell() && cb->IsExteriorCell() && a_a->GetWorldspace() == a_b->GetWorldspace());
		}
		bool Near(RE::TESObjectREFR* a_a, RE::TESObjectREFR* a_b, float a_within)
		{
			return SamePlace(a_a, a_b) && a_a->GetPosition().GetDistance(a_b->GetPosition()) < a_within;
		}
		// the player gone from the one who thanks, in the same place: farther than kLostOutdoors, or kLostIndoors inside
		bool Gone(RE::Actor* a_lead, RE::PlayerCharacter* a_pc)
		{
			auto* cell = a_lead->GetParentCell();
			return SamePlace(a_lead, a_pc) && !Near(a_lead, a_pc, cell && cell->IsExteriorCell() ? kLostOutdoors : kLostIndoors);
		}
		bool Seen(RE::PlayerCharacter* a_pc, RE::Actor* a_actor)
		{
			if (!a_actor->Is3DLoaded() || !Near(a_pc, a_actor, kSight)) return false;
			bool unused = false;
			return a_pc->HasLineOfSight(a_actor, unused);
		}
		bool Away(RE::PlayerCharacter* a_pc, RE::Actor* a_actor)
		{
			return !a_actor->Is3DLoaded() || !SamePlace(a_pc, a_actor) || a_actor->GetPosition().GetDistance(a_pc->GetPosition()) > kGone;
		}

		std::vector<RE::Actor*> Living(const std::vector<RE::ActorHandle>& a_list)
		{
			std::vector<RE::Actor*> out;
			for (auto& h : a_list)
				if (auto a = h.get(); a && !a->IsDead() && !a->IsDeleted() && !a->IsDisabled()) out.push_back(a.get());
			return out;
		}
		RE::Actor* Leader()
		{
			auto a = g_run.who.empty() ? RE::NiPointer<RE::Actor>() : g_run.who.front().get();
			return a && !a->IsDead() ? a.get() : nullptr;
		}

		void SyncIds()
		{
			std::vector<RE::FormID> ids, who;
			for (auto& h : g_run.foes)
				if (auto a = h.get()) ids.push_back(a->GetFormID());
			for (auto& h : g_run.who)
				if (auto a = h.get()) who.push_back(a->GetFormID());
			std::lock_guard m(g_idsLock);
			g_foeIds = std::move(ids);
			g_whoIds = std::move(who);
		}

		void Evaluate()
		{
			for (auto* list : { &g_run.who, &g_run.foes })
				for (auto& h : *list)
					if (auto a = h.get(); a && !a->IsDead()) a->EvaluatePackage(true, false);
		}

		// WEScript.pacifyAlias: aggression 0, out of any fight
		void Pacify(RE::Actor* a_actor)
		{
			if (auto* av = a_actor->AsActorValueOwner()) av->SetActorValue(RE::ActorValue::kAggression, 0.0f);
			a_actor->StopCombat();
		}
		// the aggression the actor's record gives it (an adventurer's, vanilla's LvlWEAdventurer kinds: Aggressive)
		float BaseAggression(RE::Actor* a_actor)
		{
			auto* npc = a_actor->GetActorBase();
			if (!npc) return 1.0f;
			return static_cast<float>((npc->aiData.aggression1 ? 1 : 0) + (npc->aiData.aggression2 ? 2 : 0));
		}

		// the adventurers in aliases 0-3, the leader first; slots left over emptied
		void Seat()
		{
			std::uint32_t slot = 0;
			for (auto& h : g_run.who) {
				auto a = h.get();
				if (!a || slot > kLastAdventurer) continue;
				Force(slot++, a.get());
			}
			if (slot <= kLastAdventurer) ClearAliases(slot, kLastAdventurer);
		}

		// the attackers, as the game's script placed them in their aliases
		void ReadFoes()
		{
			auto* q = Quest();
			std::vector<RE::ActorHandle> foes;
			for (const auto i : kFoeAliases)
				if (auto* ref = AliasRef(q, i))
					if (auto* a = ref->As<RE::Actor>(); a && !a->IsDeleted() && !a->IsDisabled()) foes.push_back(a->GetHandle());
			g_run.foes = std::move(foes);
			g_run.foesSeen = std::max(g_run.foesSeen, static_cast<int>(g_run.foes.size()));
			SyncIds();
		}

		// ---- the attackers: ladders and strengths ----
		// npcgen's rescue_strength.json, beside the hall's plugin: per kind its ladders (a chief list, the rank and file's
		// list, a second list every altMod-th of them, lowFirst: the tier under first, two in three; a hold's beasts, the
		// Reach's Forsworn: had only in that hold), each leveled list
		// named by plugin and ID; every attacker record's strength (power: effective health x damage per second; root: its
		// square root, a summon's added); every vanilla adventurer kind's root by level. A side's strength is the square of
		// the sum of its roots (Lanchester's square law)
		constexpr const char* kTablePath = "Data/SKSE/Plugins/AdventurersGuild/Hall/rescue_strength.json";
		struct Ladder
		{
			std::string                       name;
			int                               kind = -1;
			std::vector<RE::TESLevCharacter*> chiefs;
			RE::TESLevCharacter*              main = nullptr;
			RE::TESLevCharacter*              alt = nullptr;
			int                               altMod = 0, altAt = 0;
			bool                              lowFirst = false;
			RE::BGSLocation*                  hold = nullptr;   // had only in this hold (none: anywhere)
			int                               fromRank = 0;     // the leader at this rank or above (0 E .. 4 A)
		};
		struct Unit
		{
			std::string ed;
			int         level = 0;
			float       power = 0.0f, root = 0.0f;
		};
		struct Kindred
		{
			std::string        ed, cls;
			std::vector<float> root;   // [level - 1]
		};
		struct Table
		{
			bool                                  loaded = false;
			std::string                           why = "not read yet";
			std::vector<Ladder>                   ladders;
			std::unordered_map<RE::FormID, Unit>    units;
			std::unordered_map<RE::FormID, Kindred> adventurers;
		};
		Table g_table;

		// "Plugin.esm:01A2B3": the form, if that plugin is loaded
		RE::TESForm* FormAt(const std::string& a_key)
		{
			const auto colon = a_key.rfind(':');
			auto*      dh = RE::TESDataHandler::GetSingleton();
			if (colon == std::string::npos || !dh) return nullptr;
			const auto plugin = a_key.substr(0, colon);
			try {
				const auto local = static_cast<RE::FormID>(std::stoul(a_key.substr(colon + 1), nullptr, 16));
				return dh->LookupModByName(plugin) ? dh->LookupForm(local, plugin) : nullptr;
			} catch (const std::exception&) {
				return nullptr;
			}
		}

		Table LoadTable()
		{
			Table t;
			try {
				std::ifstream f(kTablePath);
				if (!f) {
					t.why = fmt::format("no {}", kTablePath);
					return t;
				}
				const auto j = nlohmann::json::parse(f);
				for (const auto& [key, u] : j.at("units").items())
					if (auto* form = FormAt(key); form && form->As<RE::TESNPC>())
						t.units[form->GetFormID()] = { u.value("ed", key), u.value("level", 0), u.value("power", 0.0f), u.value("root", 0.0f) };
				for (const auto& [key, a] : j.at("adventurers").items())
					if (auto* form = FormAt(key)) {
						Kindred k{ a.value("ed", key), a.value("cls", ""), {} };
						for (const auto& r : a.at("root")) k.root.push_back(r.get<float>());
						t.adventurers[form->GetFormID()] = std::move(k);
					}
				auto list = [](const nlohmann::json& a_v) -> RE::TESLevCharacter* {
					auto* form = a_v.is_string() ? FormAt(a_v.get<std::string>()) : nullptr;
					return form ? form->As<RE::TESLevCharacter>() : nullptr;
				};
				for (const auto& l : j.at("ladders")) {
					Ladder d;
					d.name = l.value("name", "?");
					d.kind = l.value("kind", -1);
					for (const auto& c : l.at("chiefs"))
						if (auto* x = list(c)) d.chiefs.push_back(x);
					d.main = list(l.at("main"));
					d.alt = l.contains("alt") ? list(l.at("alt")) : nullptr;
					d.altMod = l.value("altMod", 0);
					d.altAt = l.value("altAt", 0);
					d.lowFirst = l.value("lowFirst", false);
					d.fromRank = l.value("fromRank", 0);
					const bool holdNamed = l.contains("hold") && l.at("hold").is_string();
					if (auto* form = holdNamed ? FormAt(l.at("hold").get<std::string>()) : nullptr) d.hold = form->As<RE::BGSLocation>();
					if (!d.main || d.kind < 0 || d.kind >= kKinds || (holdNamed && !d.hold)) {
						SKSE::log::warn("Rescue: the {} ladder's list is not loaded (its plugin missing?); left out", d.name);
						continue;
					}
					t.ladders.push_back(std::move(d));
				}
				t.loaded = !t.ladders.empty() && !t.units.empty() && !t.adventurers.empty();
				t.why = t.loaded ? "" : fmt::format("{}: {} ladders, {} attackers, {} adventurer kinds", kTablePath, t.ladders.size(), t.units.size(), t.adventurers.size());
			} catch (const std::exception& e) {
				t.why = fmt::format("{}: {}", kTablePath, e.what());
			}
			return t;
		}

		// the entries a list gives a character of a_level: those at its highest entry level at or under a_level (an
		// all-levels list: every one at or under)
		std::vector<RE::TESForm*> EntriesAt(RE::TESLevCharacter* a_list, int a_level)
		{
			std::vector<RE::TESForm*> out;
			if (!a_list) return out;
			const bool all = (a_list->llFlags & RE::TESLeveledList::kCalculateFromAllLevelsLTOrEqPCLevel) != 0;
			int        top = -1;
			for (const auto& e : a_list->entries)
				if (e.form && e.level <= a_level) top = std::max(top, static_cast<int>(e.level));
			for (const auto& e : a_list->entries)
				if (e.form && e.level <= a_level && (all || e.level == top)) out.push_back(e.form);
			return out;
		}
		// the level that gives the tier under the highest one at or under a_level (the list's second-highest entry level at
		// or under it; the highest when there is no other)
		int BelowLevel(RE::TESLevCharacter* a_list, int a_level)
		{
			std::vector<int> lv;
			for (const auto& e : a_list->entries)
				if (e.form && e.level <= a_level) lv.push_back(e.level);
			std::ranges::sort(lv);
			lv.erase(std::unique(lv.begin(), lv.end()), lv.end());
			return lv.size() > 1 ? lv[lv.size() - 2] : lv.empty() ? a_level : lv.back();
		}
		bool Holds(RE::TESForm* a_entry, RE::TESNPC* a_npc)
		{
			if (a_entry == a_npc) return true;
			auto* sub = a_entry ? a_entry->As<RE::TESLevCharacter>() : nullptr;
			if (!sub) return false;
			const auto forms = sub->GetContainedForms();
			return std::ranges::find(forms, static_cast<RE::TESForm*>(a_npc)) != forms.end();
		}
		// the record the engine's own list routine (TESLeveledList::CalculateCurrentFormList, with the list's flags, its
		// sub-lists asked at the same level) gives a character of a_level. Checked against the list's entries at that level:
		// a record from none of them, or none at all, is logged and the routine asked again on one of those entries
		RE::TESNPC* Calc(RE::TESLevCharacter* a_list, int a_level, int a_depth = 0)
		{
			if (!a_list || a_depth > 8) return nullptr;
			const auto want = EntriesAt(a_list, a_level);
			if (want.empty()) return nullptr;
			RE::BSScrapArray<RE::CALCED_OBJECT> out;
			a_list->CalculateCurrentFormList(static_cast<std::uint16_t>(std::clamp(a_level, 1, 0xFFFF)), 1, out, 0, false);
			RE::TESNPC* npc = nullptr;
			for (auto& c : out) {
				if (!c.form) continue;
				if (auto* n = c.form->As<RE::TESNPC>()) npc = n;
				else if (auto* l = c.form->As<RE::TESLevCharacter>()) npc = Calc(l, a_level, a_depth + 1);
				if (npc) break;
			}
			if (npc && std::ranges::any_of(want, [&](RE::TESForm* e) { return Holds(e, npc); })) return npc;
			SKSE::log::warn("Rescue: the list routine gave {} from {:08X} at level {}, not a record of its entries there; one of those taken",
				npc ? fmt::format("{:08X}", npc->GetFormID()) : "nothing", a_list->GetFormID(), a_level);
			auto* e = want[std::uniform_int_distribution<std::size_t>(0, want.size() - 1)(g_rng)];
			if (auto* n = e->As<RE::TESNPC>()) return n;
			return Calc(e->As<RE::TESLevCharacter>(), a_level, a_depth + 1);
		}

		// an attacker's strength: its own; for a record the table does not hold (another mod's tier in these lists), the
		// known record of the same list nearest in level at or under its own, else the lowest above it
		std::pair<const Unit*, bool> UnitOf(RE::TESNPC* a_npc, RE::TESLevCharacter* a_from)
		{
			if (const auto it = g_table.units.find(a_npc->GetFormID()); it != g_table.units.end()) return { &it->second, false };
			const int   lv = a_npc->GetLevel();
			const Unit* under = nullptr;
			const Unit* above = nullptr;
			auto        nearest = [&](const Unit& u) {
				if (u.level <= lv && (!under || u.level > under->level)) under = &u;
				if (u.level > lv && (!above || u.level < above->level)) above = &u;
			};
			if (a_from)
				for (auto* f : a_from->GetContainedForms())
					if (const auto it = f ? g_table.units.find(f->GetFormID()) : g_table.units.end(); it != g_table.units.end()) nearest(it->second);
			// none of the list's own entries in the table (a list another mod has filled with its own actors): a vanilla
			// attacker of the same race at the nearest level (a modded werewolf is measured as a vanilla one)
			if (!under && !above && a_npc->race)
				for (const auto& [id, u] : g_table.units)
					if (auto* n = RE::TESForm::LookupByID<RE::TESNPC>(id); n && n->race == a_npc->race) nearest(u);
			return { under ? under : above, true };
		}
		// an adventurer's root at their level: their vanilla kind's (the record the leveled list picked), else the mean of
		// the kinds the table holds
		float RootOf(RE::Actor* a_actor, std::string& a_what)
		{
			const int   lv = std::max(1, static_cast<int>(a_actor->GetLevel()));
			const auto* lc = a_actor->extraList.GetByType<RE::ExtraLeveledCreature>();
			auto*       rec = lc && lc->templateBase ? static_cast<RE::TESForm*>(lc->templateBase) : static_cast<RE::TESForm*>(a_actor->GetActorBase());
			auto        at = [&](const Kindred& k) { return k.root.empty() ? 0.0f : k.root[static_cast<std::size_t>(std::min(lv, static_cast<int>(k.root.size()))) - 1]; };
			if (rec)
				if (const auto it = g_table.adventurers.find(rec->GetFormID()); it != g_table.adventurers.end()) {
					a_what = it->second.ed;
					return at(it->second);
				}
			float sum = 0.0f;
			int   n = 0;
			for (const auto& [id, k] : g_table.adventurers)
				if (k.cls != "Brawler") {
					sum += at(k);
					++n;
				}
			a_what = fmt::format("{:08X} (a kind not in the table: the mean)", rec ? rec->GetFormID() : 0u);
			return n ? sum / static_cast<float>(n) : 0.0f;
		}
		float WeightOf(const Ladder& a_ld)
		{
			const auto it = g_cfg.weights.find(a_ld.name);
			return it != g_cfg.weights.end() ? it->second : 1.0f;
		}

		// a kind's ladders that can be had here for a leader of a_level and a_rank (a hold's only in that hold, a ladder's
		// rank reached, its rank and file listed at or under the level)
		std::vector<const Ladder*> LaddersOf(int a_kind, RE::BGSLocation* a_hold, int a_level, int a_rank)
		{
			std::vector<const Ladder*> out;
			for (const auto& l : g_table.ladders)
				if (l.kind == a_kind && (!l.hold || l.hold == a_hold) && a_rank >= l.fromRank && !EntriesAt(l.main, a_level).empty()) out.push_back(&l);
			return out;
		}

		// the kind: a_kind, or drawn by the settings' weights among the kinds that have a ladder here; -1 none
		int PickKind(int a_kind, RE::BGSLocation* a_hold, int a_level, int a_rank)
		{
			if (a_kind >= 0) return a_kind < kKinds && !LaddersOf(a_kind, a_hold, a_level, a_rank).empty() ? a_kind : -1;
			std::array<float, kKinds> w{};
			float                     total = 0.0f;
			for (int k = 0; k < kKinds; ++k) {
				w[k] = LaddersOf(k, a_hold, a_level, a_rank).empty() ? 0.0f : std::max(0.0f, g_cfg.kinds[k]);
				total += w[k];
			}
			if (total <= 0.0f) return -1;
			float roll = std::uniform_real_distribution<float>(0.0f, total)(g_rng);
			for (int k = 0; k < kKinds; ++k) {
				if (roll < w[k]) return k;
				roll -= w[k];
			}
			return kKinds - 1;
		}

		struct Pick
		{
			RE::TESNPC* npc = nullptr;
			const Unit* unit = nullptr;
			bool        guessed = false, chief = false;
		};
		// the strength budget (plans: adventurers-rescue-scenarios.md, 6b): the chief at the leader's level, unless he alone
		// is more than chiefOver x the budget; then the rank and file, the highest tier at or under the level and the one
		// under it in turn (lowFirst: under, under, the highest), every altMod-th from the second list, until the weighted
		// strength reaches the budget, at most cap. The strength is the square of the summed roots, so one more of a size
		// can more than double it: one who would take it farther over the budget than it is under without them is left out
		// (a Bandit Enforcer and Marauder were 2.2 x the budget, and the adventurer fell in ten seconds)
		std::vector<Pick> Fill(const Ladder& a_ld, int a_level, float a_budget, float a_weight, std::string& a_why)
		{
			std::vector<Pick> out;
			auto              strength = [&] {
				float s = 0.0f;
				for (const auto& p : out) s += p.unit->root;
				return s * s;
			};
			const auto cap = static_cast<std::size_t>(std::clamp(g_cfg.cap, 1, static_cast<int>(kFoeSlots)));
			if (!a_ld.chiefs.empty()) {
				auto* list = a_ld.chiefs[std::uniform_int_distribution<std::size_t>(0, a_ld.chiefs.size() - 1)(g_rng)];
				if (auto* c = Calc(list, a_level)) {
					const auto [u, guessed] = UnitOf(c, list);
					if (u && a_weight * u->power <= g_cfg.chiefOver * a_budget) out.push_back({ c, u, guessed, true });
					else a_why += fmt::format("; the chief {:08X} left out ({})", c->GetFormID(), u ? fmt::format("strength {:.0f} over {} x the budget", a_weight * u->power, g_cfg.chiefOver) : "no strength known");
				}
			}
			for (int k = 0; a_weight * strength() < a_budget && out.size() < cap; ++k) {
				const bool lower = a_ld.lowFirst ? k % 3 != 2 : k % 2 == 1;
				auto*      list = a_ld.alt && a_ld.altMod > 0 && k % a_ld.altMod == a_ld.altAt ? a_ld.alt : a_ld.main;
				auto*      f = Calc(list, lower ? BelowLevel(list, a_level) : a_level);
				const auto [u, guessed] = f ? UnitOf(f, list) : std::pair<const Unit*, bool>{ nullptr, false };
				if (!u) {
					a_why += fmt::format("; stopped: {}", f ? fmt::format("no strength known for {:08X}", f->GetFormID()) : "the list gave nobody");
					break;
				}
				const float before = a_weight * strength();
				out.push_back({ f, u, guessed, false });
				if (const float after = a_weight * strength(); out.size() > 1 && after - a_budget > a_budget - before) {
					out.pop_back();
					a_why += fmt::format("; stopped: {:08X} would take it to {:.0f}, over the budget by more than {:.0f} is under it", f->GetFormID(), after, a_budget - before);
					break;
				}
			}
			return out;
		}

		// ---- the steps (g_lock held, on the game's thread) ----

		void End(std::string_view a_why)
		{
			if (auto m = g_run.foeMarker.get()) Visitors::Unmake(m.get());
			ClearAliases(0, kLastAlias);
			SetState(kNone);
			Note(fmt::format("over ({})", a_why));
			g_run = Run{};
			g_helped = false;
			SyncIds();
		}

		// on to an inn of the hold (the road's), or, with none, about where they are
		void Onward(std::string_view a_why)
		{
			auto* inn = Roads::InnIn(g_run.hold);
			auto* lead = Leader();
			if (inn) {
				Force(kAliasOnward, inn);
				SetState(kOnward);
			} else {
				if (lead) Force(kAliasOnward, lead);
				SetState(kThere);
			}
			Evaluate();
			// past the fight, they may be asked to join as anyone met on the road (their party's rules; a lone one or a sole
			// survivor won over, free): NotAsked's mark from the start lifted. Helped by the player, each is marked rescued
			// (their party member's answers are their own), but the one who may join, who keeps the rescue's own ask
			auto* f = Hall<RE::TESFaction>(kFaction);
			for (auto* a : Living(g_run.who)) {
				Recruit::AskAgain(a);
				if (!g_helped.load()) continue;
				Recruit::Goodwill(a, "rescued");
				if (f && a->GetFactionRank(f, false) != kMayJoin) a->AddToFaction(f, static_cast<std::int8_t>(kRescued));
			}
			Note(fmt::format("onward ({}){}", a_why, inn ? fmt::format(": to the inn {:08X}", inn->GetFormID()) : ": no inn in the hold, they stay about"));
		}

		// the player within hearing of any of them
		bool Hears(RE::PlayerCharacter* a_pc)
		{
			for (auto* list : { &g_run.who, &g_run.foes })
				for (auto& h : *list)
					if (auto a = h.get(); a && Near(a_pc, a.get(), g_cfg.hearing)) return true;
			return false;
		}
		bool AnyInCombat()
		{
			for (auto* list : { &g_run.who, &g_run.foes })
				for (auto& h : *list)
					if (auto a = h.get(); a && !a->IsDead() && a->IsInCombat()) return true;
			return false;
		}

		RE::Actor* NearestOf(RE::Actor* a_from, const std::vector<RE::Actor*>& a_list, float a_within)
		{
			RE::Actor* best = nullptr;
			float      bestD = a_within;
			for (auto* a : a_list)
				if (SamePlace(a_from, a))
					if (const float d = a->GetPosition().GetDistance(a_from->GetPosition()); d < bestD) {
						bestD = d;
						best = a;
					}
			return best;
		}

		// each of either side not fighting set on the nearest of the other (a_all: everyone, as the fight starts)
		void Engage(bool a_all)
		{
			const auto adv = Living(g_run.who), foes = Living(g_run.foes);
			for (auto* a : foes)
				if (a_all || !a->IsInCombat())
					if (auto* t = NearestOf(a, adv, kEngage)) Script("AGAdvRescue", "Attack", a, t);
			for (auto* a : adv)
				if (a_all || !a->IsInCombat())
					if (auto* t = NearestOf(a, foes, kEngage)) Script("AGAdvRescue", "Attack", a, t);
		}

		// the one who calls for help: the leader, else the first of them standing
		RE::Actor* Caller()
		{
			if (auto* lead = Leader()) return lead;
			const auto adv = Living(g_run.who);
			return adv.empty() ? nullptr : adv.front();
		}

		// while the fight is on and the player's side has not helped: once the player is within hearing, the notice (once);
		// the call for help when the player is near the one who calls or sees them, and again every kCallEvery seconds
		void Alert(RE::PlayerCharacter* a_pc)
		{
			auto& r = g_run;
			if (g_helped || r.state != kFight) return;
			if (!r.noticed && Hears(a_pc)) {
				r.noticed = true;
				const auto line = Loc::T("$AG_Hud_RescueUnderAttack", "An adventurer is under attack nearby.");
				PrismaToast::Show(Loc::T("$AG_Toast_RescueUnderAttack", "ADVENTURER IN TROUBLE"), line);
				RE::SendHUDMessage::ShowHUDMessage(line.c_str());
				Note(fmt::format("the notice shown ({})", PrismaToast::Active() && PrismaToast::Enabled() ? "toast and HUD" : "HUD; no toast"));
			}
			auto* caller = Caller();
			if (!caller || (r.called && Secs(r.calledAt) < kCallEvery)) return;
			if (!Near(a_pc, caller, kCallNear) && !(Near(a_pc, caller, g_cfg.hearing) && Seen(a_pc, caller))) return;
			Say(caller, kTopicCall);
			r.called = true;
			r.calledAt = Clock::now();
			Note(fmt::format("{:08X} calls for help ({:.0f} from the player)", caller->GetFormID(), caller->GetPosition().GetDistance(a_pc->GetPosition())));
		}

		// the player within hearing (or a fight already begun): WEScript.makeAliasAggressiveAndAttackPlayer for the
		// attackers (aggression at least 2, StartCombat), the adventurers' own aggression back; the leader calls for help
		void Fight(std::string_view a_why)
		{
			for (auto* a : Living(g_run.who))
				if (auto* av = a->AsActorValueOwner()) av->SetActorValue(RE::ActorValue::kAggression, BaseAggression(a));
			for (auto* a : Living(g_run.foes))
				if (auto* av = a->AsActorValueOwner(); av && av->GetActorValue(RE::ActorValue::kAggression) < 2.0f) av->SetActorValue(RE::ActorValue::kAggression, 2.0f);
			SetState(kFight);
			Evaluate();
			Engage(true);
			Note(fmt::format("the fight begins ({})", a_why));
			if (auto* pc = RE::PlayerCharacter::GetSingleton()) Alert(pc);
		}

		// a registered member of the player's party at their side
		bool PartyAlong(RE::PlayerCharacter* a_pc)
		{
			auto* pl = RE::ProcessLists::GetSingleton();
			if (!pl) return false;
			for (auto& h : pl->highActorHandles)
				if (auto a = h.get(); a && !a->IsDead() && a->Is3DLoaded() && Near(a_pc, a.get(), kPresent) && Party::IsActiveMember(a.get())) return true;
			return false;
		}

		void Won(RE::PlayerCharacter* a_pc)
		{
			auto&      r = g_run;
			const auto living = Living(r.who);
			if (living.empty()) return;
			const bool helped = g_helped.load();
			if (!helped) return Onward("they won without the player");
			// the one who thanks: the leader, else the first of the others living
			auto* thanker = living.front();
			const auto it = std::ranges::find(r.who, thanker->GetHandle());
			if (it != r.who.end()) std::iter_swap(r.who.begin(), it);
			SyncIds();   // (the one who thanks leads now: PartyOf)
			if (!r.rewarded) {
				r.rewarded = true;
				if (const float rep = static_cast<float>(Guild::DungeonRep(Guild::Rank())) * g_cfg.dungeonRepShare; rep > 0.0f) Guild::AddReputation(rep, "a party in trouble helped");
				if (g_cfg.renown > 0.0f && PartyAlong(a_pc)) Party::AddRescueRenown(g_cfg.renown);
			}
			// a lone adventurer rescued, or a sole survivor, not a Brute, with a recruit record of their kind free: the ask
			const int  temper = Visitors::Temper(thanker);
			const bool sole = living.size() == 1;
			const bool mayJoin = sole && temper >= 0 && temper != 3 && Recruit::CanJoin(thanker);
			if (auto* f = Hall<RE::TESFaction>(kFaction)) thanker->AddToFaction(f, static_cast<std::int8_t>(mayJoin ? kMayJoin : kThanker));
			// and won over for as long as they are around: asked "Want to join me?" later, they agree free (Recruit.cpp)
			if (sole && temper >= 0 && temper != 3) Recruit::WonOver(thanker, Recruit::kWonRescued);
			Seat();
			r.talked = false;
			r.menuClosed = false;
			r.pollAt = Hours() + kPollHours;
			SetState(kThanks);
			Evaluate();
			Note(fmt::format("won with the player's help: {:08X} (temperament {}) comes up to thank the player; {} survivor(s){}", thanker->GetFormID(), temper, living.size(),
				mayJoin ? "; may be asked to join" : sole ? (temper == 3 ? "; a Brute: never asked to join" : "; no recruit record of their kind free: not asked to join") : ""));
		}

		void Lost()
		{
			g_run.lost = true;
			SetState(kNone);
			Note("all of them fell: their bodies carry their guild cards; the attackers are left to the game until out of sight");
		}

		// anyone deleted dropped; anyone away and unseen taken away (the road's rule), past the first seconds; a fallen adventurer
		// left lootable where they fell (Fallen.cpp: taken away only once far and unseen)
		void Prune(RE::PlayerCharacter* a_pc)
		{
			auto&      r = g_run;
			const bool settled = Secs(r.made) >= kGrace;
			bool       changed = false;
			auto       drop = [&](std::vector<RE::ActorHandle>& a_list, bool a_adventurers) {
				std::erase_if(a_list, [&](const RE::ActorHandle& h) {
					auto a = h.get();
					if (!a || a->IsDeleted() || a->IsDisabled()) {
						changed = true;
						return true;
					}
					if (a_adventurers && a->IsDead()) {
						Fallen::Keep(a.get());
						changed = true;
						return true;
					}
					if (!settled || !Away(a_pc, a.get()) || Seen(a_pc, a.get())) return false;
					Visitors::Unmake(a.get());
					changed = true;
					return true;
				});
			};
			const auto lead = r.who.empty() ? RE::ActorHandle() : r.who.front();
			drop(r.who, true);
			drop(r.foes, false);
			if (!changed) return;
			// the leader gone (taken away, or joined the player): the first of the others living leads on
			if (!r.who.empty() && r.who.front() != lead) {
				const auto it = std::ranges::find_if(r.who, [](const RE::ActorHandle& h) { auto a = h.get(); return a && !a->IsDead(); });
				if (it != r.who.end()) {
					std::iter_swap(r.who.begin(), it);
					if (auto a = r.who.front().get(); a) Visitors::LeadParty(a.get());   // (the party's own lead and its title too, on a death)
				}
			}
			if (r.state != kNone) Seat();
			SyncIds();
		}

		void Step(RE::PlayerCharacter* a_pc)
		{
			auto&       r = g_run;
			const float age = Secs(r.made);
			ReadFoes();
			if (auto m = r.foeMarker.get(); m && (r.foesSeen >= r.expected || age > kFoesWait)) {
				Visitors::Unmake(m.get());
				r.foeMarker = {};
			}
			Prune(a_pc);
			if (r.who.empty() && r.foes.empty() && age > kFoesWait) return End("everyone gone");
			// all of them fallen and no attacker living: the run ends (another party may be in trouble), the attackers' bodies
			// left where they lie until far and unseen
			if (r.lost && age > kFoesWait && Living(r.foes).empty()) {
				for (auto& h : r.foes)
					if (h.get()) g_left.push_back(h);
				const auto n = r.foes.size();
				r.foes.clear();
				return End(fmt::format("all of them fell and no attacker lives; {} attacker body(ies) left until far and unseen", n));
			}
			if (r.lost) return;
			const auto adv = Living(r.who);
			const auto foes = Living(r.foes);
			switch (r.state) {
			case kStandoff:
				if (r.foesSeen == 0) {
					if (age > kFoesWait) Onward("no attackers were placed");
					return;
				}
				if (adv.empty()) return Lost();
				if (Hears(a_pc)) return Fight("the player within hearing");
				if (g_helped) return Fight("the player struck first");
				if (AnyInCombat()) return Fight("a fight already begun");
				return;
			case kFight:
				if (adv.empty()) return Lost();
				if (foes.empty() && (r.foesSeen >= r.expected || age > kFoesWait)) return Won(a_pc);
				{   // (a watch: the fight on and nobody in it in combat for a minute; said once a run)
					static float quietFrom = -1.0f;
					static auto  saidFor = r.made;
					static bool  said = false;
					if (saidFor != r.made) { saidFor = r.made; said = false; quietFrom = -1.0f; }
					if (AnyInCombat()) quietFrom = -1.0f;
					else if (quietFrom < 0.0f) quietFrom = age;
					else if (!said && age - quietFrom > 60.0f) {
						said = true;
						const auto* lead = adv.front();
						float       nearest = -1.0f;
						for (auto* f : foes)
							if (const float d = f->GetPosition().GetDistance(lead->GetPosition()); nearest < 0.0f || d < nearest) nearest = d;
						SKSE::log::warn("Rescue: the fight has stood still for a minute, nobody in combat: {} adventurer(s), {} attacker(s) living; the leader {:08X} at ({:.0f}, "
						                "{:.0f}, {:.0f}), the nearest attacker {:.0f} away", adv.size(), foes.size(), lead->GetFormID(), lead->GetPositionX(), lead->GetPositionY(),
							lead->GetPositionZ(), nearest);
					}
				}
				Alert(a_pc);
				return Engage(false);
			case kThanks:
				{
					auto* lead = Leader();
					if (!lead) return Onward("nobody left to thank the player");
					if (r.menuClosed && Secs(r.menuClosedAt) > kMenuGraceSecs) return Onward("the thanks said");
					if (!r.talked && Gone(lead, a_pc)) return Onward("the player went away before the thanks");
					// WEScript's poll: the one who thanks unloaded, or (the one safety, at the same poll) the talk never came
					if (!r.talked && Hours() >= r.pollAt) return Onward(lead->Is3DLoaded() ? "the thanks never came in a game hour" : "the one who thanks unloaded");
					return;
				}
			case kOnward:
				{
					auto* lead = Leader();
					auto* inn = AliasRef(Quest(), kAliasOnward);
					if (lead && inn && Near(lead, inn, kArrive)) {
						SetState(kThere);
						Evaluate();
						Note(fmt::format("at the inn {:08X}", inn->GetFormID()));
					}
					return;
				}
			default:
				return;
			}
		}

		// the gift handed over as the thanks begin, whoever thanks: gold, a share of a cleared dungeon's at the player's rank
		// (guild.json dungeonGold x rescue.giftShare, rounded down)
		void Gift(RE::Actor* a_from)
		{
			const int rank = Guild::Rank();
			const int gold = static_cast<int>(std::floor(static_cast<float>(Guild::DungeonGold(rank)) * g_cfg.giftShare));
			if (gold > 0) {
				Script("AGAdvRescue", "Gift", RE::TESForm::LookupByID(kGold), static_cast<std::int32_t>(gold));
				return Note(fmt::format("{:08X} thanked the player: {} gold", a_from->GetFormID(), gold));
			}
			Note(fmt::format("{:08X} thanked the player; no gift (the player's rank {}: no dungeon gold for it)", a_from->GetFormID(), rank));
		}

		struct Sinks final : RE::BSTEventSink<RE::TESHitEvent>, RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
			static Sinks* Get()
			{
				static Sinks s;
				return &s;
			}

			// the player's side hits one of the attackers: the player helped
			RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* a_e, RE::BSTEventSource<RE::TESHitEvent>*) override
			{
				if (!a_e || !a_e->target || !a_e->cause || g_helped) return RE::BSEventNotifyControl::kContinue;
				{
					std::lock_guard m(g_idsLock);
					if (std::ranges::find(g_foeIds, a_e->target->GetFormID()) == g_foeIds.end()) return RE::BSEventNotifyControl::kContinue;
				}
				auto* cause = a_e->cause->As<RE::Actor>();
				if (!cause) return RE::BSEventNotifyControl::kContinue;
				bool ours = cause->IsPlayerRef() || cause->IsPlayerTeammate();
				if (!ours && cause->IsCommandedActor())
					if (auto by = cause->GetCommandingActor(); by && (by->IsPlayerRef() || by->IsPlayerTeammate())) ours = true;
				if (ours) g_helped = true;
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (!a_e || a_e->menuName != RE::DialogueMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
				const bool opening = a_e->opening;
				SKSE::GetTaskInterface()->AddTask([opening] {
					std::lock_guard l(g_lock);
					auto& r = g_run;
					if (r.state != kThanks) return;
					if (opening) {
						// the talk of the one who thanks (the force-greet's), not someone else's
						auto* mtm = RE::MenuTopicManager::GetSingleton();
						auto  speaker = mtm ? mtm->speaker.get() : RE::NiPointer<RE::TESObjectREFR>();
						auto* lead = Leader();
						if (lead && speaker && speaker.get() == lead) {
							r.talked = true;
							r.menuClosed = false;
						}
					} else if (r.talked) {
						r.menuClosed = true;
						r.menuClosedAt = Clock::now();
					}
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void LoadConfig()
	{
		Settings c;
		try {
			std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/guild.json");
			if (f) {
				auto j = nlohmann::json::parse(f, nullptr, true, true);
				if (j.contains("rescue")) {
					const auto& b = j.at("rescue");
					c.chance = std::clamp(b.value("chance", c.chance), 0.0f, 100.0f);
					c.hearing = std::max(256.0f, b.value("hearing", c.hearing));
					if (b.contains("budget")) {
						const auto& g = b.at("budget");
						if (g.contains("k") && g.at("k").is_array())
							for (std::size_t i = 0; i < c.k.size() && i < g.at("k").size(); ++i)
								if (g.at("k")[i].is_number()) c.k[i] = std::max(0.0f, g.at("k")[i].get<float>());
						if (g.contains("rankFactor") && g.at("rankFactor").is_array())
							for (std::size_t i = 0; i < c.rankFactor.size() && i < g.at("rankFactor").size(); ++i)
								if (g.at("rankFactor")[i].is_number()) c.rankFactor[i] = std::max(0.0f, g.at("rankFactor")[i].get<float>());
						c.cap = std::clamp(g.value("cap", c.cap), 1, static_cast<int>(kFoeSlots));
						c.chiefOver = std::max(0.0f, g.value("chiefOver", c.chiefOver));
						if (g.contains("weights") && g.at("weights").is_object())
							for (const auto& [name, v] : g.at("weights").items())
								if (v.is_number()) c.weights[name] = std::max(0.01f, v.get<float>());
					}
					if (b.contains("kinds")) {
						const auto& k = b.at("kinds");
						c.kinds = { k.value("outlaws", 1.0f), k.value("beasts", 1.0f), k.value("undead", 1.0f), k.value("mages", 1.0f), k.value("thalmor", 1.0f) };
					}
					c.giftShare = std::max(0.0f, b.value("giftShare", c.giftShare));
					c.dungeonRepShare = std::max(0.0f, b.value("dungeonRepShare", c.dungeonRepShare));
					c.renown = std::max(0.0f, b.value("renown", c.renown));
				}
			}
		} catch (const std::exception& e) {
			SKSE::log::error("Rescue: guild.json: {}", e.what());
		}
		auto            table = LoadTable();
		std::lock_guard l(g_lock);
		g_cfg = c;
		g_table = std::move(table);
		std::string weights;
		for (const auto& [name, w] : c.weights) weights += fmt::format("{}{} {}", weights.empty() ? "" : ", ", name, w);
		SKSE::log::info("Rescue: {}% of road groups in trouble; the fight at {:.0f}; attackers to k {}/{}/{}/{} x the group's strength x {}/{}/{}/{}/{} by the leader's rank, at most {}, a chief over {} x left out, weights {}; kinds {}/{}/{}/{}/{}; gift a cleared dungeon's gold x {}; Reputation a cleared dungeon's x {}, Renown {}",
			c.chance, c.hearing, c.k[0], c.k[1], c.k[2], c.k[3], c.rankFactor[0], c.rankFactor[1], c.rankFactor[2], c.rankFactor[3], c.rankFactor[4], c.cap, c.chiefOver, weights.empty() ? "none" : weights, c.kinds[0], c.kinds[1], c.kinds[2], c.kinds[3], c.kinds[4],
			c.giftShare, c.dungeonRepShare, c.renown);
		if (g_table.loaded) SKSE::log::info("Rescue: {} ladders, {} attacker records, {} adventurer kinds ({})", g_table.ladders.size(), g_table.units.size(), g_table.adventurers.size(), kTablePath);
		else SKSE::log::error("Rescue: no attackers' strengths ({}): no party will be in trouble", g_table.why);
	}

	void Install()
	{
		if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) events->AddEventSink<RE::TESHitEvent>(Sinks::Get());
		if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(Sinks::Get());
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

	bool Roll(std::string* a_why)
	{
		const auto no = [&](const char* a_w) {
			if (a_why) *a_why = a_w;
			return false;
		};
		if (!g_on) return no("rescues off (MCM)");
		if (Guild::Rank() < 0) return no("the player not registered");   // nobody is in trouble for a player the Guild has not registered (the group is an ordinary one)
		std::lock_guard l(g_lock);
		if (g_run.active) return no("another in trouble now");
		if (g_cfg.chance <= 0.0f) return no("0% in guild.json");
		if (std::uniform_real_distribution<float>(0.0f, 100.0f)(g_rng) >= g_cfg.chance) return no("not rolled");
		return true;
	}

	std::string Take(const std::vector<RE::Actor*>& a_group, RE::BGSLocation* a_hold, RE::TESObjectREFR* a_foeMarker, int a_kind)
	{
		std::lock_guard l(g_lock);
		if (g_run.active) return "a party in trouble is already on the road";
		auto* q = Quest();
		auto* f = Hall<RE::TESFaction>(kFaction);
		auto* foeFaction = Hall<RE::TESFaction>(kFoeFaction);
		if (!q || !f || !foeFaction || !Hall<RE::TESGlobal>(kStateGlobal)) return "no rescue records in the hall's plugin";
		if (!g_table.loaded) return fmt::format("no attackers' strengths ({})", g_table.why);
		if (a_group.empty() || !a_foeMarker) return "no group";
		// the fight is set by the leader: his level picks the attackers, his rank the ladders open to them
		const int level = std::max(1, static_cast<int>(a_group.front()->GetLevel()));
		const int rank = std::clamp(FromLevel(level), 0, 4);
		const int kind = PickKind(a_kind, a_hold, level, rank);
		if (kind < 0) return a_kind >= 0 && a_kind < kKinds ? fmt::format("no {} to attack them here", kKindNames[a_kind]) : "no attackers to be had here";
		const auto ladders = LaddersOf(kind, a_hold, level, rank);
		// the kind's ladders in a drawn order: the first that gives attackers (one whose actors have no strength known, as a
		// list another mod has filled, gives way to the next)
		auto order = ladders;
		std::shuffle(order.begin(), order.end(), g_rng);
		const int n = static_cast<int>(std::min<std::size_t>(a_group.size(), kLastAdventurer + 1));
		// the group's strength, and the budget: k (by the group's size) x the rank factor (by the leader's rank) x it
		float       roots = 0.0f;
		std::string groupLog;
		for (int i = 0; i < n; ++i) {
			std::string what;
			const float r = RootOf(a_group[i], what);
			roots += r;
			groupLog += fmt::format("{}{:08X} {} level {} strength {:.0f}", i ? "; " : "", a_group[i]->GetFormID(), what, a_group[i]->GetLevel(), r * r);
		}
		const float group = roots * roots;
		const float factor = g_cfg.rankFactor[static_cast<std::size_t>(rank)];
		const float budget = g_cfg.k[static_cast<std::size_t>(n - 1)] * factor * group;
		float             weight = 1.0f;
		std::string       why;
		std::vector<Pick> picks;
		const Ladder*     chosen = order.front();
		for (const auto* l : order) {
			std::string w;
			weight = WeightOf(*l);
			picks = Fill(*l, level, budget, weight, w);
			if (!picks.empty()) {
				chosen = l;
				why += w;
				break;
			}
			why += fmt::format("; {}: none{}", l->name, w);
		}
		const auto& ladder = *chosen;
		if (picks.empty()) return fmt::format("no {} given at level {}{}", kKindNames[kind], level, why);
		Run r;
		r.active = true;
		r.kind = kind;
		r.hold = a_hold;
		r.foeMarker = a_foeMarker->GetHandle();
		r.expected = static_cast<int>(picks.size());
		r.made = Clock::now();
		for (int i = 0; i < n; ++i) {
			auto* a = a_group[i];
			r.who.push_back(a->GetHandle());
			Visitors::SetStepOf(a, kStep);
			a->AddToFaction(f, kOne);
			Recruit::NotAsked(a);
			Pacify(a);
		}
		g_run = std::move(r);
		g_helped = false;
		SetState(kStandoff);
		Seat();
		// each placed by the game's script (AGAdvRescue.PlaceFoe: PlaceActorAtMe, as a Create Reference is) into its alias;
		// the records are vanilla's fixed-level tiers, so no level modifier
		std::string placed;
		float       foeRoots = 0.0f;
		for (std::size_t i = 0; i < picks.size(); ++i) {
			const auto& p = picks[i];
			Script("AGAdvRescue", "PlaceFoe", static_cast<RE::TESQuest*>(q), static_cast<std::int32_t>(kFoeAliases[i]), a_foeMarker, p.npc, static_cast<RE::TESFaction*>(foeFaction));
			foeRoots += p.unit->root;
			placed += fmt::format("{}{}{:08X} {} level {} strength {:.0f}{}", placed.empty() ? "" : "; ", p.chief ? "chief " : "", p.npc->GetFormID(), p.guessed ? "(not in the table: as " + p.unit->ed + ")" : p.unit->ed,
				p.npc->GetLevel(), p.unit->root * p.unit->root, p.guessed ? "?" : "");
		}
		const float foes = foeRoots * foeRoots;
		Evaluate();
		SyncIds();
		Note(fmt::format("{} of them in trouble, the leader at level {} (rank {}): {} {} ({} ladder) at a standoff {:.0f} away; the fight starts within {:.0f} of the player. "
						 "Group strength {:.0f} [{}]; budget {:.0f} (k {} x rank factor {} x); attackers' strength {:.0f}, weighted x{} {:.0f}{} [{}]",
			n, level, Letter(rank), picks.size(), kKindNames[kind], ladder.name, a_foeMarker->GetPosition().GetDistance(a_group.front()->GetPosition()), g_cfg.hearing,
			group, groupLog, budget, g_cfg.k[static_cast<std::size_t>(n - 1)], factor, foes, weight, weight * foes, why, placed));
		return "";
	}

	void Thanked(RE::Actor* a_speaker)
	{
		if (!a_speaker) return;
		SKSE::GetTaskInterface()->AddTask([h = a_speaker->GetHandle()] {
			std::lock_guard l(g_lock);
			auto a = h.get();
			if (!a || g_run.state != kThanks || a.get() != Leader()) return;
			// the thanks said: the gift once, and on at once, as vanilla's force-greets end on their line's fragment
			// (WEBountyCollectorForcegreet's stage). Left in the thanks until the beat saw the menu closed kMenuGraceSecs, the
			// force-greet came round again in that gap and the thanks were said over and over
			g_run.talked = true;
			if (!g_run.gifted) {
				g_run.gifted = true;
				Gift(a.get());
			}
			Onward("the thanks said");
		});
	}

	std::vector<RE::Actor*> PartyOf(RE::Actor* a_actor)
	{
		std::vector<RE::Actor*> out;
		if (!a_actor) return out;
		std::lock_guard m(g_idsLock);
		if (std::ranges::find(g_whoIds, a_actor->GetFormID()) == g_whoIds.end()) return out;
		for (const auto id : g_whoIds)
			if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id); a && !a->IsDead() && !a->IsDeleted() && !a->IsDisabled()) out.push_back(a);
		return out;
	}

	void Join(RE::Actor* a_speaker)
	{
		if (!a_speaker) return;
		SKSE::GetTaskInterface()->AddTask([h = a_speaker->GetHandle()] {
			auto a = h.get();
			if (!a) return;
			// (Recruit's own lock; this file's taken after)
			const auto why = Recruit::JoinFree(a.get(), "rescued: joins free");
			std::lock_guard l(g_lock);
			Note(why.empty() ? fmt::format("{:08X} joins the player, free, out of gratitude", a->GetFormID()) : fmt::format("{:08X} not joined: {}", a->GetFormID(), why));
		});
	}

	void Beat()
	{
		std::lock_guard l(g_lock);
		if (!g_run.active && g_left.empty()) return;
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc || !pc->Is3DLoaded()) return;
		if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return;
		std::erase_if(g_left, [&](const RE::ActorHandle& h) {
			auto a = h.get();
			if (!a || a->IsDeleted()) return true;
			if (!Away(pc, a.get()) || Seen(pc, a.get())) return false;
			Visitors::Unmake(a.get());
			return true;
		});
		// rescues turned off with one under way: before or in its fight, AG lets go of everyone in it (a fight plays out on its
		// own; each is taken away once away and unseen, as one who left, and a load takes away any still about); at the thanks,
		// they move on as after it; already moving on, they go as they were
		if (g_run.active && !g_on) {
			if (g_run.state == kStandoff || g_run.state == kFight) {
				for (auto* list : { &g_run.who, &g_run.foes })
					for (auto& h : *list)
						if (auto a = h.get(); a && !a->IsDeleted()) g_left.push_back(h);
				End("rescues turned off (MCM)");
			} else if (g_run.state == kThanks)
				Onward("rescues turned off (MCM)");
		}
		if (g_run.active) Step(pc);
	}

	void OnGameLoaded()
	{
		// rescues as this save left it, before a rescue it holds is taken up (the menu's own setting reaches the DLL later,
		// from Papyrus: a beat before it would end a rescue this save has on)
		if (auto* on = Hall<RE::TESGlobal>(kOnGlobal)) g_on = on->value != 0.0f;
		auto*           hold = Roads::HoldOfPlayer();   // (the road's lock, never taken under this file's)
		std::lock_guard l(g_lock);
		g_run = Run{};
		g_left.clear();
		g_helped = false;
		const bool helped = g_savedHelped.exchange(false);
		const float pollLeft = g_savedPollLeft.exchange(kPollHours);
		auto* q = Quest();
		auto* g = Hall<RE::TESGlobal>(kStateGlobal);
		auto* foeFaction = Hall<RE::TESFaction>(kFoeFaction);
		if (!q || !g || !foeFaction) return SyncIds();
		const int state = static_cast<int>(g->value);
		std::vector<RE::ActorHandle> who, foes;
		for (std::uint32_t i = kAliasLeader; i <= kLastAdventurer; ++i)
			if (auto* ref = AliasRef(q, i))
				if (auto* a = ref->As<RE::Actor>(); a && !a->IsDeleted() && !a->IsDisabled()) who.push_back(a->GetHandle());
		for (const auto i : kFoeAliases)
			if (auto* ref = AliasRef(q, i))
				if (auto* a = ref->As<RE::Actor>(); a && !a->IsDeleted() && !a->IsDisabled()) foes.push_back(a->GetHandle());
		// anyone on this file's step, or in the attackers' faction, who is not in an alias (a save from an older run): taken away
		std::vector<RE::Actor*> strays;
		{
			const auto& [map, lock] = RE::TESForm::GetAllForms();
			const RE::BSReadLockGuard rl{ lock.get() };
			if (map)
				for (auto& [id, form] : *map)
					if (id >= 0xFF000000)
						if (auto* a = form ? form->As<RE::Actor>() : nullptr; a && !a->IsDeleted()) {
							const bool mine = Visitors::StepOf(a) == kStep, foe = a->IsInFaction(foeFaction);
							if ((mine && std::ranges::find(who, a->GetHandle()) == who.end()) || (foe && std::ranges::find(foes, a->GetHandle()) == foes.end()))
								strays.push_back(a);
						}
		}
		for (auto* a : strays) Visitors::Unmake(a);
		if (who.empty() && foes.empty()) {
			if (state != kNone) SetState(kNone);
			if (!strays.empty()) Note(fmt::format("{} of an earlier party in trouble in the save taken away", strays.size()));
			return SyncIds();
		}
		auto& r = g_run;
		r.active = true;
		r.who = std::move(who);
		r.foes = std::move(foes);
		r.expected = r.foesSeen = static_cast<int>(r.foes.size());
		r.made = Clock::now() - std::chrono::seconds(60);
		r.hold = hold;
		r.rewarded = state >= kThanks;
		r.lost = state == kNone;
		r.state = std::clamp(state, static_cast<int>(kNone), static_cast<int>(kThere));
		r.since = Clock::now();
		r.pollAt = Hours() + std::max(0.0f, pollLeft);
		g_helped = helped;   // (the co-save's: the player's help before the save still counts)
		if (r.state == kStandoff) {
			for (auto* a : Living(r.who)) Pacify(a);
			for (auto* a : Living(r.foes)) Pacify(a);
		}
		Evaluate();
		SyncIds();
		Note(fmt::format("taken up again after the load: {} ({} of them, {} attackers{}{})", kStateNames[r.state], r.who.size(), r.foes.size(), r.lost ? ", all fallen" : "",
			helped ? ", the player had helped" : ""));
	}

	nlohmann::json Save()
	{
		std::lock_guard l(g_lock);
		if (!g_run.active) return nlohmann::json::object();
		return { { "helped", g_helped.load() }, { "pollLeft", std::max(0.0f, g_run.pollAt - Hours()) } };
	}

	void Load(const nlohmann::json& a_j)
	{
		g_savedHelped = a_j.is_object() && a_j.value("helped", false);
		g_savedPollLeft = a_j.is_object() ? a_j.value("pollLeft", kPollHours) : kPollHours;
	}

	void Revert()
	{
		g_savedHelped = false;
		g_savedPollLeft = kPollHours;
	}

	std::string DebugStart(int a_kind, int a_rank, int a_size)
	{
		{
			std::lock_guard l(g_lock);
			if (g_run.active) return "a party in trouble is already on the road (DebugAdvRescueEnd)";
			if (!g_table.loaded) return fmt::format("no attackers' strengths ({})", g_table.why);
		}
		if (!Quest()) return "no rescue records in the hall's plugin";
		const int kind = std::clamp(a_kind, -1, kKinds - 1), rank = std::clamp(a_rank, -1, 4), size = std::clamp(a_size, 1, 4);
		SKSE::GetTaskInterface()->AddTask([kind, rank, size] {
			const auto why = Roads::MeetTrouble(size, kind, rank);
			std::lock_guard l(g_lock);
			if (!why.empty()) Note("DevBench: none made: " + why);
		});
		return fmt::format("queued: {} in trouble, the leader at {}, attackers {}; DebugAdvRescueDescribe (or the log) for the attackers and their strength", size,
			rank >= 0 ? fmt::format("rank {}", Letter(rank)) : "a rolled rank", kind >= 0 ? kKindNames[kind] : "drawn");
	}

	std::string DebugWin()
	{
		{
			std::lock_guard l(g_lock);
			if (!g_run.active || g_run.lost) return "no fight to win (DebugAdvRescue)";
		}
		SKSE::GetTaskInterface()->AddTask([] {
			std::lock_guard l(g_lock);
			auto& r = g_run;
			if (!r.active || r.lost) return;
			ReadFoes();
			g_helped = true;
			if (r.state == kStandoff) Fight("DevBench");
			for (auto* a : Living(r.foes)) Script("AGAdvRescue", "Fall", a);
			Note("DevBench: the player helped; every attacker struck down");
		});
		return "queued: the attackers struck down, as if the player helped";
	}

	std::string DebugEnd()
	{
		SKSE::GetTaskInterface()->AddTask([] {
			std::lock_guard l(g_lock);
			if (!g_run.active) return;
			for (auto* list : { &g_run.who, &g_run.foes })
				for (auto& h : *list)
					if (auto a = h.get(); a && !a->IsDeleted()) Visitors::Unmake(a.get());
			End("DevBench");
		});
		return "queued";
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		const auto& r = g_run;
		auto*       g = Hall<RE::TESGlobal>(kStateGlobal);
		auto*       pc = RE::PlayerCharacter::GetSingleton();
		auto*       f = Hall<RE::TESFaction>(kFaction);
		std::string out = fmt::format("rescue: {}{} (state global {}); settings: {}% of road groups, the fight within {:.0f}, attackers to k {}/{}/{}/{} x the group's strength (at most {}); strengths {}; helped {}; last: {}",
			r.active ? (r.lost ? "all fallen" : kStateNames[std::clamp(r.state, 0, 5)]) : "none", r.active && r.kind >= 0 ? fmt::format(", {}", kKindNames[r.kind]) : "",
			g ? g->value : -1.0f, g_cfg.chance, g_cfg.hearing, g_cfg.k[0], g_cfg.k[1], g_cfg.k[2], g_cfg.k[3], g_cfg.cap,
			g_table.loaded ? fmt::format("{} ladders, {} attackers", g_table.ladders.size(), g_table.units.size()) : g_table.why, g_helped.load(), g_last);
		if (!r.active) return out;
		out += fmt::format("\nattackers asked {}, seen {}; marker {}; rewarded {}, gifted {}, talked {}", r.expected, r.foesSeen, r.foeMarker.get() ? "kept" : "gone", r.rewarded,
			r.gifted, r.talked);
		auto line = [&](RE::Actor* a, const char* what) {
			auto* pkg = a->GetCurrentPackage();
			out += fmt::format("\n  {} {:08X} {} level {} temperament {} rank {} {} {} aggression {:.0f} package {:08X} {:.0f} from the player", what, a->GetFormID(),
				a->GetDisplayFullName(), a->GetLevel(), Visitors::Temper(a), f ? a->GetFactionRank(f, false) : -9, a->IsDead() ? "dead" : "alive",
				a->IsInCombat() ? "fighting" : "calm", a->AsActorValueOwner() ? a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kAggression) : -1.0f,
				pkg ? pkg->GetFormID() : 0u, pc && SamePlace(a, pc) ? a->GetPosition().GetDistance(pc->GetPosition()) : -1.0f);
		};
		for (auto& h : r.who)
			if (auto a = h.get()) line(a.get(), h == r.who.front() ? "leader" : "adventurer");
		for (auto& h : r.foes)
			if (auto a = h.get()) line(a.get(), "attacker");
		return out;
	}
}
