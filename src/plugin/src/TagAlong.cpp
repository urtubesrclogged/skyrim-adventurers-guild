// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "TagAlong.h"
#include "AdvActions.h"

#include "Fallen.h"
#include "Guild.h"
#include "GuildHall.h"
#include "Party.h"
#include "Roads.h"
#include "Walk.h"
#include "Visitors.h"
#include "Loc.h"
#include "Recruit.h"
#include "PrismaToast.h"
#include "Dungeons.h"
#include "NamedParties.h"
#include "RankCore.h"
#include "hall/hall.h"

#include <nlohmann/json.hpp>
#include <unordered_set>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <chrono>
#include <fstream>
#include <mutex>
#include <optional>
#include <random>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace AG::TagAlong
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		// npcgen's tag-along block (0xA200, in this order): the quest, the party's faction (rank 1 the leader, 0 the others),
		// the state global, the dungeons never picked; then the two topics said outside a talk (the door, the parting) and,
		// among the packages, the follow of the player
		constexpr RE::FormID kQuest = 0xA200, kFaction = 0xA201, kStateGlobal = 0xA202, kExclude = 0xA203;
		constexpr RE::FormID kTopicDoor = 0xA209, kTopicParting = 0xA20A, kGreetDone = 0xA20E, kFollowPlayer = 0xA211;
		constexpr RE::FormID kChallengeState = 0xA103;
		// (2026-12-02) after the rest of the block: the change of mind's global (1 while a declined party is still on its way)
		// and the job's journal quest, "<Leader>'s Job"
		constexpr RE::FormID kMayRejoin = 0xA217, kJob = 0xA218;
		// the two choices that name the dungeon ("Lead the way. (Tag along: <Alias=Dungeon>)", "Changed my mind. (...)"): the
		// tag quest starts with the game, and the game did not fill its alias into a choice (showed "[...]"), so the DLL writes
		// the name into the choice's own (translated) text as the party sets out
		constexpr RE::FormID kTopicAccept = 0xA206, kTopicRejoin = 0xA216;
		// the leader now and then (2026-12-02): on the way, and inside; out of combat, every kOnWaySecs / kInsideSecs (a span)
		constexpr RE::FormID kTopicOnWay = 0xA219, kTopicInside = 0xA21A;
		constexpr float kOnWayMin = 60.0f, kOnWayMax = 90.0f, kInsideMin = 90.0f, kInsideMax = 150.0f, kChatterNear = 2048.0f;
		// the end's talk: after kCalmBeats five-second beats running with nobody in combat (Steady Hands' two polls); a line said
		// with no talk window opened tried again, kEndTries times in all
		constexpr int kCalmBeats = 2, kEndTries = 3;
		constexpr RE::FormID kGold = 0x00000F;   // Gold001
		// (2026-12-02) "Got a job you could use some help with?": the ask's faction (rank 1 yes, 2 no, 3 answered), and the
		// recruit roll's faction (Recruit.cpp; rank 6: a party's leader)
		constexpr RE::FormID kJobAsk = 0xA21F, kRecruitRoll = 0xA301;
		// npcgen's interactions' switches (0x9F50-0x9F5F): AGAdvTagOn, 1 while tag-alongs are on (the job's ask reads it)
		constexpr RE::FormID kOnGlobal = 0x9F51;
		// the menu's "who": the challenge's challengers and a party in trouble's are not asked for a job (npcgen's notBusy)
		constexpr RE::FormID kChallengerFaction = 0xA102, kRescueFaction = 0xA401;
		// with SkyrimNet or CHIM: a party leader's job ask is rolled as the player comes this near (RollNear)
		constexpr float kTalkReach = 2048.0f;
		constexpr int        kRollLeads = 6;
		// the ask's odds, by the leader's Guild rank against the player's (below, the same, one above, more), as recruiting's
		// base; a Coin-minded leader at kCoinAskShare of it; Speech does not count
		constexpr float kAskOdds[] = { 50.0f, 30.0f, 15.0f, 5.0f };
		constexpr float kCoinAskShare = 0.75f;
		constexpr float kShareWaitSecs = 10.0f;   // the share's line waits this long for the dungeon's toast, then shows on its own
		constexpr RE::FormID kXMarker = 0x00003B;
		constexpr std::uint32_t kAliasDungeon = 8;   // the quest's location alias: the choices' <Alias=Dungeon>
		// a job no farther than this from the player when the party is made (a few minutes' walk at most)
		// a job asked for in the Guild Hall or an inn may send the player farther (2026-12-03: from the hall, near
		// Riverwood, no dungeon but a cleared Embershard was within kJobReach, and every yes became a no)
		constexpr float kJobReachHall = 50000.0f, kJobReachInn = 30000.0f;
		constexpr float kJobReach = 15000.0f;   // the challenge's state global (Challenge.cpp): not 0 while one is under way
		// the quest's aliases: 0 the leader, 1-3 the others, 4 the edge marker, 5 a Boss, 6 where they go when they part, 7
		// a Boss's container
		constexpr std::uint32_t kAliasLeader = 0, kCrew = 3, kAliasEdge = 4, kAliasBoss = 5, kAliasOnward = 6, kAliasContainer = 7, kAliasLast = 7;
		// the state global: what the packages and lines see
		enum State : int { kNone = 0, kHeading = 1, kInviting = 2, kWalking = 3, kDeclined = 4, kAtDoor = 5, kInside = 6, kLeft = 7, kDone = 8, kParting = 9, kEndSaid = 10,
		                   kLead = 11 };   // (11: the walk with the player leading, after the player's "Allow me to lead the way")
		constexpr const char* kStateNames[] = { "none", "on their way", "the invitation", "the walk with the player", "declined, on their way",
			"at the door, waiting", "inside, following the player", "the player left: on without them", "the end, the leader's word", "parting",
			"the end's line said in a talk", "the walk, the player leading" };
		// the step faction's rank for the party (the hall's visit 1-8, the road's 9-11): no package of the hall's or the road's
		// applies to them, and the loads of both leave them to this file
		constexpr int kTagStep = 12;
		constexpr int kVisitLeave = 8;   // the hall's visit's way out (Visitors' kLeave)
		// the location ref types: Skyrim.esm's LocationEdgeMarker, Boss, BossContainer; Dragonborn.esm's DLC2Boss1
		constexpr RE::FormID kEdgeType = 0x0216B4, kBossType = 0x0130F7, kContainerType = 0x0130F8, kDLC2BossType = 0x0206B5;

		constexpr float kMeet = 3000.0f;      // as the challenge's meeting: the leader in the player's sight within this
		// ... and able to walk up: no farther than this on foot, and no long way round (Walk::Reachable). The sight alone
		// passed across a river from a clifftop, and the walk up had no path (in a test, 2026-12-02)
		constexpr float kMeetWalk = 4500.0f;
		// the leader's walk to the player making no headway (kHeadway on foot) for this long: stuck (on the way to meet the
		// player, kApproachStuck; walking up to invite, kInviteStuck). Within kGreetNear on foot the walk up is done
		constexpr float kHeadway = 128.0f, kApproachStuck = 45.0f, kInviteStuck = 30.0f, kGreetNear = 600.0f;
		constexpr float kSight = 8000.0f;     // nearer than this and in the player's line of sight: seen (the road's)
		constexpr float kGone = 11000.0f;     // the road's: farther than this, or not loaded, or in another place: away
		// walking with the player or at the dungeon's door: the road's rule only once the whole party has been away and unseen
		// this long (one gone through a load door ahead of the player is in another place until the player follows)
		constexpr float kWalkAwaySecs = 60.0f;
		// the player this far from the leader during the invitation or the end: the talk is off. Outdoors 5000: the
		// ForceGreetLoc radius of all 302 vanilla ForceGreet packages, and GMST fFleeDistanceExterior; indoors 3000: GMST
		// fFleeDistanceInterior
		constexpr float kLostOutdoors = 5000.0f, kLostIndoors = 3000.0f;
		constexpr float kArrive = 512.0f;     // the leader this near the dungeon's door: at the door
		constexpr float kDoorNear = 1024.0f;  // the player this near the leader at the door: arrived (WERoad06's sandbox radius)
		// the player outside the dungeon and this far from its door (the edge marker where it has none): gone their own way
		constexpr float kDoorArea = 4096.0f;
		constexpr float kMenuGraceSecs = 2.0f;
		// the end's talk this long in coming with the leader near the player: what stands in its way logged, once
		constexpr float kEndWaitLogSecs = 10.0f, kEndWaitNear = 1024.0f;
		// a talk that never happens has no wall-clock limit, as no vanilla force-greet has: it ends on distance (above), or
		// at WEScript's poll (StopQuestWhenAliasesUnload, every StopQuestPollingFrequencey = 1.0 game hour)
		constexpr float kPollHours = 1.0f;
		constexpr float kPresent = 4096.0f;   // the challenge's: a party member this near the player was along
		// (2026-12-04, in a test: the leader stood some 15 s at the hall's front door with the player beside him, and
		// again outside) the walk with the player: the leader moved less than kStillMove for kStillSecs with the player within
		// kStillNear: what may hold him logged, once a stand (diagnostic: silent while he walks)
		constexpr float kStillMove = 48.0f, kStillSecs = 9.0f, kStillNear = 1024.0f;

		struct Run
		{
			int                          state = kNone;
			bool                         met = false;        // the invitation came (or the meeting was passed by)
			bool                         entered = false;    // the player has been inside the dungeon
			bool                         doorSaid = false;
			bool                         talked = false;     // the invitation's or the end's talk opened
			bool                         menuClosed = false;
			bool                         containerOpened = false;
			bool                         onwardToInn = false;
			bool                         rewarded = false;   // the bonus for helping the party given (Reward)
			int                          rank = -1;          // the threat rank the dungeon's clear paid at (Reward; -1: not yet)
			bool                         job = false;        // the job's journal quest started (the player joined)
			bool                         jobAt = false;      // ... and at its stage 20, at the door
			Clock::time_point            chatterAt{};        // when the leader may next speak on the way or inside (unset: not yet timed)
			bool                         chatterHeld = false;   // a line due but held (logged once until the next is said)
			bool                         cleared = false;    // the dungeon cleared: the leader's word waits for calm
			int                          calmBeats = 0;      // beats running with neither the leader nor the player in combat
			int                          endTries = 0;       // ... how many times
			bool                         endWaitLogged = false;   // the end's talk late, with the leader near: logged
			float                        walkBest = Walk::kNone;   // the leader's shortest walk to the player in this state
			Clock::time_point            walkBestAt{};       // ... when it last shortened by kHeadway
			Clock::time_point            awaySince{};        // walking or at the door: since when the whole party has been away and unseen (unset: not)
			RE::NiPoint3                 stillAt{};          // the walk: where the leader stood at stillSince (WatchStill)
			Clock::time_point            stillSince{};       // ... since (unset: not watched yet)
			bool                         stillLogged = false;   // ... this stand logged
			bool                         paid = false;       // the player's share given at the end
			std::string                  shareLine;          // what was given, waiting for the dungeon's "cleared" toast to carry it
			std::string                  leaderName;         // the leader's plain name, for the bonus line
			Clock::time_point            shareAt{};          // ... since; shown on its own after kShareWaitSecs
			RE::BGSLocation*             dungeon = nullptr;
			RE::ObjectRefHandle          edge;
			std::vector<RE::FormID>      bosses, containers;
			std::vector<RE::ActorHandle> party;   // [0] the leader
			Clock::time_point            since{}, menuClosedAt{};
			float                        pollAt = 0.0f;   // the invitation or the end: the game hour of WEScript's poll
		};

		std::mutex                    g_lock;
		Run                           g_run;
		// the ask's offer: the leader who said yes and the dungeon picked for them (its name in the choices)
		RE::ActorHandle               g_offerLeader;
		std::atomic<float>            g_chance{ 25.0f };   // guild.json tagAlong.chance
		std::atomic<float>            g_renown{ 3.0f };    // guild.json tagAlong.renown
		std::atomic<float>            g_payShare{ 0.5f };  // guild.json tagAlong.payShare: the player's share, of a cleared dungeon's gold at its threat rank
		std::atomic<float>            g_repShare{ 0.5f };  // guild.json tagAlong.dungeonRepShare: Reputation, of a cleared dungeon's at its threat rank
		std::mutex                    g_membersLock;      // (Busy, asked from the challenge's beat: only this, never g_lock)
		std::vector<RE::FormID>       g_members;
		bool                          g_jobOver = false;  // (g_membersLock) the job's end reached: the party may be asked to join (OnJob)
		std::mt19937                  g_rng{ std::random_device{}() };
		std::string                   g_last = "none yet";

		float Secs(Clock::time_point a_since) { return std::chrono::duration<float>(Clock::now() - a_since).count(); }
		float Hours()
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? cal->GetCurrentGameTime() * 24.0f : 0.0f;
		}

		void Note(std::string a_what)
		{
			SKSE::log::info("TagAlong: {}", a_what);
			g_last = std::move(a_what);
		}

		template <class T>
		T* Hall(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kPlugin) ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
		}
		RE::TESQuest* Quest() { return Hall<RE::TESQuest>(kQuest); }

		bool Over(int a_state) { return a_state == kDone || a_state == kParting || a_state == kEndSaid; }

		RE::Actor* Leader();

		// The walk out of the Guild Hall (a job asked of a visitor there): the escort (state 3) leads to the dungeon, and from
		// inside the hall there is no way to it (the hall's outside door and outdoor navmesh are only there while the player is
		// outside); the leader stood still in the hall. While the player or the leader is in the hall's cells, the state global
		// reads 11, the player's lead, whose package has the party follow the player, out of the door with them as into a
		// dungeon's; once both are outside it reads 3 again and the leader leads on. The run's own state stays the walk, and
		// the player's "Allow me to lead the way" (state 3's) is not offered meanwhile
		bool HallLeg()
		{
			if (g_run.state != kWalking) return false;
			auto* lead = Leader();
			return GuildHall::PlayerInHall() || (lead && GuildHall::InHall(lead));
		}
		// the state global as the packages and the lines read it; true when it changed
		bool ShowState()
		{
			auto* g = Hall<RE::TESGlobal>(kStateGlobal);
			const float v = static_cast<float>(HallLeg() ? kLead : g_run.state);
			if (!g || g->value == v) return false;
			g->value = v;
			return true;
		}

		void SetState(int a_state)
		{
			// the job's end reached (the leader's word, the pay): from here the party may be asked to join, as anyone met on the
			// road (their party's rules): the "not asked" the job gave them lifted, and the members out of the tag-along's faction
			// (every "Want to join me?" answer is for one not in it). The leader keeps rank 1 for the end's and parting lines
			// (Leading()), and refuses anyway, as a party's leader
			if (Over(a_state) && !Over(g_run.state)) {
				auto* f = Hall<RE::TESFaction>(kFaction);
				for (std::size_t i = 0; i < g_run.party.size(); ++i)
					if (auto a = g_run.party[i].get(); a && !a->IsDead()) {
						Recruit::AskAgain(a.get());
						if (f && i > 0) a->AddToFaction(f, -1);   // (rank -1 = out, as the challenge's faction is let go)
					}
			}
			{
				std::lock_guard m(g_membersLock);
				g_jobOver = Over(a_state);
			}
			g_run.state = a_state;
			g_run.since = Clock::now();
			g_run.walkBest = Walk::kNone;
			g_run.walkBestAt = Clock::now();
			g_run.pollAt = Hours() + kPollHours;
			g_run.stillSince = {};
			ShowState();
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

		// AGAdvTag's globals (the hall's scripts)
		template <class... Args>
		void Script(const char* a_fn, Args... a_args)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(std::move(a_args)...);
			vm->DispatchStaticCall("AGAdvTag", a_fn, args, cb);
			delete args;
		}

		// one of the leader's lines said outside a talk (AG_QuestHelper.SayLine: ObjectReference.Say)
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

		bool Under(const RE::BGSLocation* a_loc, const RE::BGSLocation* a_area)
		{
			for (auto* l = a_loc; l; l = l->parentLoc)
				if (l == a_area) return true;
			return false;
		}
		RE::BGSLocation* HoldOf(RE::BGSLocation* a_loc)
		{
			for (auto* l = a_loc; l; l = l->parentLoc)
				if (l->HasKeywordString("LocTypeHold")) return l;
			return nullptr;
		}
		RE::BGSLocation* WhereIs(RE::Actor* a_actor)
		{
			if (auto* loc = a_actor->GetCurrentLocation()) return loc;
			auto* cell = a_actor->GetParentCell();
			return cell ? cell->GetLocation() : nullptr;
		}
		// in the dungeon: in its location, and in one of its interior cells or near its door (2026-12-02: a dungeon's location
		// holds outdoor cells too - Embershard's three around the mine - so the player 11,000 out counted as inside, and the walk
		// to the door was skipped)
		bool InDungeon(RE::Actor* a_actor)
		{
			if (!a_actor || !g_run.dungeon || !Under(WhereIs(a_actor), g_run.dungeon)) return false;
			if (const auto* cell = a_actor->GetParentCell(); cell && cell->IsInteriorCell()) return true;
			const auto edge = g_run.edge.get();
			return edge && edge->GetWorldspace() && a_actor->GetWorldspace() == edge->GetWorldspace() &&
			       a_actor->GetPosition().GetDistance(edge->GetPosition()) < kDoorArea;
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
		// the player gone from the leader during a talk, in the same place: farther than kLostOutdoors, or kLostIndoors inside
		bool Gone(RE::Actor* a_lead, RE::PlayerCharacter* a_pc)
		{
			auto* cell = a_lead->GetParentCell();
			return SamePlace(a_lead, a_pc) && !Near(a_lead, a_pc, cell && cell->IsExteriorCell() ? kLostOutdoors : kLostIndoors);
		}

		// the player sees them: near, and in line of sight
		bool Seen(RE::PlayerCharacter* a_pc, RE::Actor* a_actor, float a_within)
		{
			if (!a_actor->Is3DLoaded() || !Near(a_pc, a_actor, a_within)) return false;
			bool unused = false;
			return a_pc->HasLineOfSight(a_actor, unused);
		}
		// away from the player: not loaded, somewhere else, or farther than the road's kGone
		bool Away(RE::PlayerCharacter* a_pc, RE::Actor* a_actor)
		{
			return !a_actor->Is3DLoaded() || !SamePlace(a_pc, a_actor) || a_actor->GetPosition().GetDistance(a_pc->GetPosition()) > kGone;
		}

		void SyncMembers()
		{
			std::vector<RE::FormID> ids;
			for (auto& h : g_run.party)
				if (auto a = h.get()) ids.push_back(a->GetFormID());
			std::lock_guard m(g_membersLock);
			g_members = std::move(ids);
			g_jobOver = Over(g_run.state);   // (a load sets the state without SetState)
		}

		void Evaluate()
		{
			for (auto& h : g_run.party)
				if (auto a = h.get(); a && !a->IsDead()) a->EvaluatePackage(true, false);
		}

		// ---- the dungeon (g_lock held) ----

		struct Pick
		{
			RE::BGSLocation*        loc = nullptr;
			RE::TESObjectREFR*      edge = nullptr;
			std::vector<RE::FormID> bosses, containers;
			float                   dist = 0.0f;
		};
		// the ask's offers, by leader: the dungeon picked as their job was rolled, and whether the roll said yes. A no picks one
		// only with SkyrimNet or CHIM, whose AI may still be talked into offering it (AiOf). g_offerLeader: the leader talked to
		// now, whose dungeon the choices name
		struct Offer
		{
			Pick pick;
			bool yes = false;
		};
		std::unordered_map<RE::FormID, Offer> g_offers;
		std::optional<Pick> g_forcedPick;  // the next Take's dungeon, not picked again (the ask's accept)

		std::vector<RE::BGSLocationRefType*> BossTypes()
		{
			std::vector<RE::BGSLocationRefType*> out;
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (auto* b = RE::TESForm::LookupByID<RE::BGSLocationRefType>(kBossType)) out.push_back(b);
			if (auto* b = dh ? dh->LookupForm<RE::BGSLocationRefType>(kDLC2BossType, "Dragonborn.esm") : nullptr) out.push_back(b);
			return out;
		}

		// a dungeon's Bosses (living and enabled) and Boss containers: tagged on it or on a place inside it (Bleak Falls Sanctum)
		void BossesOf(RE::BGSLocation* a_dungeon, std::vector<RE::FormID>& a_bosses, std::vector<RE::FormID>& a_containers)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* containerType = RE::TESForm::LookupByID<RE::BGSLocationRefType>(kContainerType);
			const auto types = BossTypes();
			if (!dh) return;
			for (auto* l : dh->GetFormArray<RE::BGSLocation>()) {
				if (!l || !Under(l, a_dungeon)) continue;
				for (auto& sr : l->specialRefs) {
					if (!sr.type) continue;
					if (std::ranges::find(types, sr.type) != types.end()) {
						auto* a = RE::TESForm::LookupByID<RE::Actor>(sr.refData.refID);
						if (a && !a->IsDead() && !a->IsDisabled() && std::ranges::find(a_bosses, sr.refData.refID) == a_bosses.end()) a_bosses.push_back(sr.refData.refID);
					} else if (sr.type == containerType && std::ranges::find(a_containers, sr.refData.refID) == a_containers.end()) {
						a_containers.push_back(sr.refData.refID);
					}
				}
			}
		}

		// a dungeon's way in: the outdoor load door, nearest its edge marker, whose other side is in one of the dungeon's cells; the
		// edge marker where it has none (a camp). The marker is the location's edge, not its door: Embershard's is 4,447 from the
		// mine door, and the door line was said there, short of the mine (in a test, 2026-12-02). No limit on how far:
		// Bleak Falls Barrow's door is 8,388 from its marker, and a search to 8,192 left it walking to the marker below the
		// stairs (2026-12-04). Load doors are persistent: the worldspace's persistent cell holds them, and an attached cell
		// may hold one too
		RE::TESObjectREFR* DoorOf(RE::BGSLocation* a_dungeon, RE::TESObjectREFR* a_edge, float& a_off)
		{
			a_off = 0.0f;
			auto* ws = a_edge ? a_edge->GetWorldspace() : nullptr;
			if (!ws || !a_dungeon) return a_edge;
			RE::TESObjectREFR*             best = nullptr;
			float                          bestD = (std::numeric_limits<float>::max)();
			std::unordered_set<RE::FormID> seen;
			auto visit = [&](RE::TESObjectREFR* r) {
				auto* base = r ? r->GetBaseObject() : nullptr;
				if (!base || !base->Is(RE::FormType::Door) || r->IsDisabled() || r->IsDeleted() || !seen.insert(r->GetFormID()).second)
					return RE::BSContainer::ForEachResult::kContinue;
				const auto* tp = r->extraList.GetByType<RE::ExtraTeleport>();
				const auto  other = tp && tp->teleportData ? tp->teleportData->linkedDoor.get() : RE::NiPointer<RE::TESObjectREFR>();
				auto*       cell = other ? other->GetParentCell() : nullptr;
				if (!cell || !cell->IsInteriorCell()) return RE::BSContainer::ForEachResult::kContinue;
				auto* loc = cell->GetLocation();
				if (!loc) loc = other->GetEditorLocation();
				if (Under(loc, a_dungeon))
					if (const float d = r->GetPosition().GetDistance(a_edge->GetPosition()); d < bestD) {
						bestD = d;
						best = r;
					}
				return RE::BSContainer::ForEachResult::kContinue;
			};
			if (ws->persistentCell) ws->persistentCell->ForEachReference(visit);
			if (auto* tes = RE::TES::GetSingleton(); tes && tes->gridCells && tes->gridCells->cells)
				for (std::uint32_t gx = 0; gx < tes->gridCells->length; ++gx)
					for (std::uint32_t gy = 0; gy < tes->gridCells->length; ++gy)
						if (auto* c = tes->gridCells->GetCell(gx, gy); c && c->IsAttached() && c->GetRuntimeData().worldSpace == ws) c->ForEachReference(visit);
			if (!best) return a_edge;
			a_off = bestD;
			return best;
		}

		// the dungeon a door leads into, as PickDungeon knows dungeons: the location of the cell on the door's other side (else
		// that door's editor location), or the first of its parents with a LocationEdgeMarker; none for anything not a load
		// door into an interior
		RE::BGSLocation* DungeonOfDoor(RE::TESObjectREFR* a_door)
		{
			auto* base = a_door ? a_door->GetBaseObject() : nullptr;
			if (!base || !base->Is(RE::FormType::Door)) return nullptr;
			const auto* tp = a_door->extraList.GetByType<RE::ExtraTeleport>();
			const auto  other = tp && tp->teleportData ? tp->teleportData->linkedDoor.get() : RE::NiPointer<RE::TESObjectREFR>();
			auto*       cell = other ? other->GetParentCell() : nullptr;
			if (!cell || !cell->IsInteriorCell()) return nullptr;
			auto* loc = cell->GetLocation();
			if (!loc) loc = other->GetEditorLocation();
			for (auto* l = loc; l; l = l->parentLoc)
				for (auto& sr : l->specialRefs)
					if (sr.type && sr.type->GetFormID() == kEdgeType) return l;
			return nullptr;
		}

		// WERoad06's dungeon: a LocTypeDungeon place (any hold, 2026-12-02) with a LocationEdgeMarker (here enabled, outdoors where the
		// player is); and the tag-along's own terms: a Boss alive, not cleared, not on the exclusion list. Not a Civil War
		// camp (LocTypeMilitaryCamp, as the Guild's dungeon notices). The nearest to the player
		// where a pick measures from: the player outdoors; indoors (an inn, the Guild Hall), the outside of the cell's way out
		// (the load door nearest the player whose other side is in a worldspace)
		struct Origin
		{
			RE::TESWorldSpace* ws = nullptr;
			RE::NiPoint3       pos;
		};
		std::optional<Origin> OriginOf(RE::PlayerCharacter* a_pc)
		{
			if (!a_pc) return std::nullopt;
			auto* cell = a_pc->GetParentCell();
			if (!cell || !cell->IsInteriorCell()) return a_pc->GetWorldspace() ? std::optional<Origin>(Origin{ a_pc->GetWorldspace(), a_pc->GetPosition() }) : std::nullopt;
			std::optional<Origin> best;
			float                 bestD = 1e30f;
			cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				const auto* tp = a_ref ? a_ref->extraList.GetByType<RE::ExtraTeleport>() : nullptr;
				const auto  other = tp && tp->teleportData ? tp->teleportData->linkedDoor.get() : RE::NiPointer<RE::TESObjectREFR>();
				if (other && other->GetWorldspace())
					if (const float d = a_ref->GetPosition().GetDistance(a_pc->GetPosition()); d < bestD) {
						bestD = d;
						best = Origin{ other->GetWorldspace(), other->GetPosition() };
					}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return best;
		}

		std::optional<Pick> PickDungeon(RE::BGSLocation* a_hold, std::string& a_why, float a_reach = kJobReach)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			const auto from = OriginOf(pc);
			if (!from) {
				a_why = "no way outdoors from here";
				return std::nullopt;
			}
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* edgeType = RE::TESForm::LookupByID<RE::BGSLocationRefType>(kEdgeType);
			auto* exclude = Hall<RE::BGSListForm>(kExclude);
			if (!pc || !dh || !edgeType) {
				a_why = "no game";
				return std::nullopt;
			}
			int                 seen = 0, cleared = 0, noEdge = 0, noBoss = 0, excluded = 0, tooFar = 0;
			std::optional<Pick> best;
			// (2026-12-02) every dungeon of the hold with a door in this world, with why it was passed over: the log says what
			// a pick passed over nearer than the one it took (Embershard, passed over for Bleak Falls Barrow)
			std::vector<std::tuple<float, std::string, const char*>> passed;
			for (auto* d : dh->GetFormArray<RE::BGSLocation>()) {
				// (2026-12-02: any hold, not only the one they are met in; the 15,000 cap keeps the walk short, and a
				// hold's border no longer hides a near dungeon: Embershard, in Falkreath, met from Whiterun's side)
				// (and one the game can flag cleared, LocTypeClearable: the job ends on that flag)
				if (!d || !d->HasKeywordString("LocTypeDungeon") || !d->HasKeywordString("LocTypeClearable") || d->HasKeywordString("LocTypeMilitaryCamp")) continue;
				++seen;
				RE::TESObjectREFR* edge = nullptr;
				float              edgeD = 1e30f;
				for (auto& sr : d->specialRefs)
					if (sr.type == edgeType)
						if (auto* e = RE::TESForm::LookupByID<RE::TESObjectREFR>(sr.refData.refID);
							e && !e->IsDisabled() && e->GetWorldspace() && e->GetWorldspace() == from->ws)
							if (const float dd = e->GetPosition().GetDistance(from->pos); dd < edgeD) {
								edgeD = dd;
								edge = e;
							}
				const char* name = d->GetFullName();
				auto skip = [&](int& a_count, const char* a_why) {
					++a_count;
					if (edge) passed.emplace_back(edgeD, name ? name : "?", a_why);
				};
				if (d->IsCleared()) {
					skip(cleared, "cleared");
					continue;
				}
				if (exclude && exclude->HasForm(d)) {
					skip(excluded, "excluded");
					continue;
				}
				if (!edge) {
					++noEdge;
					continue;
				}
				if (edgeD > a_reach) {   // (2026-12-02: never a job farther than a few minutes' walk, met on the road)
					skip(tooFar, "too far");
					continue;
				}
				Pick p;
				p.loc = d;
				p.edge = edge;
				p.dist = edgeD;
				BossesOf(d, p.bosses, p.containers);
				if (p.bosses.empty()) {
					skip(noBoss, "no Boss alive and enabled");
					continue;
				}
				if (!best || p.dist < best->dist) best = std::move(p);
			}
			// the one picked walks to its door (the edge marker only where it has none)
			float doorOff = 0.0f;
			if (best) best->edge = DoorOf(best->loc, best->edge, doorOff);
			std::ranges::sort(passed);
			std::string nearer;
			for (const auto& [dist, name, why] : passed)
				if (!best || dist < best->dist) nearer += fmt::format("{}{} {:.0f} ({})", nearer.empty() ? "" : ", ", name, dist, why);
			SKSE::log::info("TagAlong: the pick (met in {}): {} at {:.0f}, {}; nearer and passed over: {}", a_hold ? a_hold->GetFullName() : "no hold",
				best ? best->loc->GetFullName() : "none", best ? best->dist : 0.0f,
				!best ? "-" : doorOff > 0.0f ? fmt::format("its door {:08X} {:.0f} from the edge marker", best->edge->GetFormID(), doorOff) : std::string("no door: the edge marker"),
				nearer.empty() ? "none" : nearer);
			if (!best)
				a_why = fmt::format("no dungeon to go to: {} dungeons, {} cleared, {} on the exclusion list, {} with no edge marker here, {} farther than {:.0f}, {} with no Boss alive",
					seen, cleared, excluded, noEdge, tooFar, a_reach, noBoss);
			return best;
		}

		// every Boss dead, or the place cleared
		bool BossesDown()
		{
			auto& r = g_run;
			if (r.dungeon && r.dungeon->IsCleared()) return true;
			return std::ranges::all_of(r.bosses, [](RE::FormID id) {
				auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
				return !a || a->IsDead();
			});
		}

		// each choice's text as the plugin has it, with <Alias=Dungeon> (kept the first time, before it is written over)
		std::unordered_map<RE::FormID, std::string> g_choiceTexts;
		void NameDungeonInChoices(RE::BGSLocation* a_dungeon)
		{
			const char* place = a_dungeon ? a_dungeon->GetFullName() : nullptr;
			for (const auto id : { kTopicAccept, kTopicRejoin }) {
				auto* topic = Hall<RE::TESTopic>(id);
				if (!topic) continue;
				auto [it, fresh] = g_choiceTexts.try_emplace(id, topic->GetFullName() ? topic->GetFullName() : "");
				std::string text = it->second;
				constexpr std::string_view tag = "<Alias=Dungeon>";
				if (const auto at = text.find(tag); at != std::string::npos && place && *place) text.replace(at, tag.size(), place);
				topic->fullName = text;
			}
		}

		void SetRejoin(bool a_may)
		{
			if (auto* g = Hall<RE::TESGlobal>(kMayRejoin)) g->value = a_may ? 1.0f : 0.0f;
		}

		// ---- "Got a job you could use some help with?" (2026-12-02) ----
		int AdvRank(RE::Actor* a_actor)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* wanderer = dh ? dh->LookupForm<RE::TESFaction>(0xC80, "AdventurersGuild.esp") : nullptr;
			const int r = wanderer ? a_actor->GetFactionRank(wanderer, false) : -1;
			return r >= 0 ? r : FromLevel(a_actor->GetLevel());
		}
		std::vector<RE::Actor*> PartyOf(RE::Actor* a_leader)
		{
			auto g = Visitors::GroupOf(a_leader);
			if (g.empty()) g = Roads::GroupOf(a_leader);
			return g;
		}

		// how far the asked-for job may send the player, by where they ask: the Guild Hall, an inn (a LocTypeInn place), else the
		// road's kJobReach
		float AskReach()
		{
			if (GuildHall::PlayerInHall()) return kJobReachHall;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			for (auto* l = pc ? pc->GetCurrentLocation() : nullptr; l; l = l->parentLoc)
				if (l->HasKeywordString("LocTypeInn")) return kJobReachInn;
			return kJobReach;
		}

		// rolled once, the first time the player talks to a party's leader (the activation, before the talk's choices are
		// built; recruiting's Decide does the same), or with SkyrimNet or CHIM as the player comes near (RollNear), so the AI
		// knows it before any talk: a named party never needs help; an Arrogant or Brute leader never offers; a Friendly or
		// Coin-minded one has a job by their rank against the player's (Speech not counted), if a dungeon is within reach of
		// here (an inn or the hall: of its door outside). Not while another tag-along is under way (no roll: the choice does not
		// show). A yes leader talked to again: the choices name their dungeon again (a_talk)
		void AskRoll(RE::Actor* a_actor, bool a_talk)
		{
			auto* ask = Hall<RE::TESFaction>(kJobAsk);
			auto* roll = Hall<RE::TESFaction>(kRecruitRoll);
			if (!ask || !roll || !a_actor || a_actor->IsDead() || a_actor->GetFactionRank(roll, false) != kRollLeads) return;
			const int  now = a_actor->GetFactionRank(ask, false);
			const auto id = a_actor->GetFormID();
			// a job is the party's: a leader whose party has gone, or is on its way out of the hall's door, has none
			const auto members = PartyOf(a_actor);
			const bool party = members.size() >= 2 && std::ranges::none_of(members, [](RE::Actor* m) { return Visitors::StepOf(m) == kVisitLeave; });
			if (now == 1) {
				const auto it = g_offers.find(id);
				if (it != g_offers.end() && it->second.yes && party) {
					if (a_talk) {
						g_offerLeader = a_actor->GetHandle();
						NameDungeonInChoices(it->second.pick.loc);
					}
					return;
				}
				// their party gone, or the offer not in this session (a save holds the rank, not the dungeon): no job now
				a_actor->AddToFaction(ask, 2);
				g_offers.erase(id);
				if (g_offerLeader == a_actor->GetHandle()) g_offerLeader = {};
				return Note(fmt::format("asked for a job again: {:08X} {}", id, party ? "has no job in this session (rolled before a load)" : "has lost their party, the job with it"));
			}
			if (now >= 0 || g_run.state != kNone) return;
			std::string why;
			std::optional<Pick> pick;
			bool        byOdds = false;
			const int  t = Visitors::Temper(a_actor);
			if (!party) why = "no party with them";
			else if (NamedParties::IsNamed(a_actor)) why = "a named party needs no help";
			else if (t != 0 && t != 1) why = fmt::format("temperament {}", t);
			else {
				const int   diff = AdvRank(a_actor) - Guild::Rank();
				float       odds = kAskOdds[diff < 0 ? 0 : std::min(diff + 1, 3)];
				if (t == 1) odds *= kCoinAskShare;
				const float r = std::uniform_real_distribution<float>(0.0f, 100.0f)(g_rng);
				if (r >= odds) {
					why = fmt::format("rolled {:.0f} against {:.0f}%", r, odds);
					byOdds = true;
				} else if (pick = PickDungeon(nullptr, why, AskReach()); !pick) why = "no dungeon: " + why;
			}
			const bool yes = pick.has_value();
			a_actor->AddToFaction(ask, static_cast<std::int8_t>(yes ? 1 : 2));
			if (yes) {
				const auto& o = g_offers[id] = { *pick, true };
				if (a_talk) {
					g_offerLeader = a_actor->GetHandle();
					NameDungeonInChoices(o.pick.loc);
				}
				Note(fmt::format("asked for a job: {:08X} has one, {} ({:.0f} away)", id, o.pick.loc->GetFullName(), o.pick.dist));
				return;
			}
			// a no by the odds alone: with SkyrimNet or CHIM, the dungeon they would go to if talked round
			std::string aiWhy;
			if (byOdds && AdvActions::AiPresent()) {
				if (auto aiPick = PickDungeon(nullptr, aiWhy, AskReach())) {
					g_offers[id] = { *aiPick, false };
					aiWhy = fmt::format("; the AI may still offer {}", aiPick->loc->GetFullName());
				} else
					aiWhy = "; no dungeon in reach for the AI either";
			}
			Note(fmt::format("asked for a job: {:08X} has none ({}){}", id, why, aiWhy));
		}

		// with SkyrimNet or CHIM: the job asks of the party leaders within kTalkReach of the player rolled now, so the AI knows
		// them before any talk; and the offers of leaders no longer in the game forgotten. g_lock held
		void RollNear()
		{
			std::erase_if(g_offers, [](const auto& o) { auto* a = RE::TESForm::LookupByID<RE::Actor>(o.first); return !a || a->IsDeleted() || a->IsDead(); });
			if (!AdvActions::AiPresent() || g_run.state != kNone) return;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* pl = RE::ProcessLists::GetSingleton();
			if (!pc || !pl) return;
			for (auto& h : pl->highActorHandles)
				if (auto a = h.get(); a && !a->IsDead() && a->GetPosition().GetDistance(pc->GetPosition()) <= kTalkReach) AskRoll(a.get(), false);
		}

		// the job asked for, set out on: the leader's party handed over from the hall's visit or the road (as recruiting hands a
		// recruit over) and on its way with the player to a_pick's dungeon. Handed over only once the job is under way: a party
		// that could not set out stays the visit's or the road's, and goes on its way as before. g_lock not held
		void JobStart();
		void SetOut(RE::Actor* a_lead, std::optional<Pick> a_pick, std::string_view a_note)
		{
			const auto party = PartyOf(a_lead);
			{
				std::lock_guard l(g_lock);
				g_forcedPick = std::move(a_pick);
			}
			if (const auto why = Take(party, nullptr); !why.empty()) {
				std::lock_guard l(g_lock);
				g_forcedPick.reset();
				return Note("the ask's yes, but the party could not set out: " + why);
			}
			for (auto* a : party) {
				Visitors::Forget(a);
				Roads::Forget(a);
			}
			std::lock_guard l(g_lock);
			auto& r = g_run;
			r.met = true;
			SetState(kWalking);
			Evaluate();
			JobStart();
			Note(std::string(a_note));
		}

		// each of the job's objectives as the plugin has it, with <Alias=Leader> (kept the first time, before it is written over)
		std::unordered_map<std::uint16_t, std::string> g_objectiveTexts;
		// the job's journal quest's name, "<Leader>'s Job" ($AG_TagJobName), from the leader's plain name (no rank label); and its
		// objectives' <Alias=Leader>, which the game fills with the leader's record name ("Adventurer") rather than the name
		// shown (in a test, 2026-12-03). <Alias=Dungeon> is left to the game
		void NameJob(RE::TESQuest* a_job, const std::string& a_leader)
		{
			if (!a_job || a_leader.empty()) return;
			a_job->fullName = Loc::F("$AG_TagJobName", "{}'s Job", a_leader);
			constexpr std::string_view tag = "<Alias=Leader>";
			for (auto* o : a_job->objectives) {
				if (!o) continue;
				auto [it, fresh] = g_objectiveTexts.try_emplace(o->index, o->displayText.c_str() ? o->displayText.c_str() : "");
				std::string text = it->second;
				for (auto at = text.find(tag); at != std::string::npos; at = text.find(tag, at + a_leader.size())) text.replace(at, tag.size(), a_leader);
				o->displayText = text;
			}
		}

		// ---- the steps (g_lock held, on the game's thread) ----

		RE::Actor* Leader()
		{
			auto a = g_run.party.empty() ? RE::NiPointer<RE::Actor>() : g_run.party.front().get();
			return a && !a->IsDead() ? a.get() : nullptr;
		}

		// the leader first, then the others, each in their alias; the faction's rank 1 on the leader. Slots left over emptied
		void Seat()
		{
			auto* f = Hall<RE::TESFaction>(kFaction);
			std::uint32_t slot = 0;
			for (auto& h : g_run.party) {
				auto a = h.get();
				if (!a || a->IsDead() || slot > kCrew) continue;
				// (past the job's end only the leader is in the faction: SetState)
				if (f) a->AddToFaction(f, static_cast<std::int8_t>(slot == 0 ? 1 : Over(g_run.state) ? -1 : 0));
				Force(slot++, a.get());
			}
			if (slot <= kCrew) Script("ClearAliases", static_cast<RE::TESQuest*>(Quest()), static_cast<std::int32_t>(slot), static_cast<std::int32_t>(kCrew));
		}

		void Cleanup(std::string_view a_why)
		{
			// a job neither done nor failed, the party gone: failed (JobFail leaves a done or failed one as it is). A stopped
			// quest stays in the journal as an active one, so it is never only stopped
			Script("JobFail", Hall<RE::TESQuest>(kJob));
			SetRejoin(false);
			for (auto& h : g_run.party)
				if (auto a = h.get(); a && !a->IsDeleted()) Visitors::Unmake(a.get());
			Script("ClearAliases", static_cast<RE::TESQuest*>(Quest()), static_cast<std::int32_t>(0), static_cast<std::int32_t>(kAliasLast));
			SetState(kNone);
			Note(fmt::format("over ({})", a_why));
			g_run = Run{};
			SyncMembers();
		}

		// the leader named, if their own name is only their record's ("Adventurer"): one of AG's names for their race and sex,
		// as a names mod would give (shown in the world, kept if they are recruited later); the journal's "<Leader>'s Job"
		// needs one
		std::string NameLeader()
		{
			auto* lead = Leader();
			if (!lead) return {};
			auto name = Visitors::OwnNameOf(lead);
			if (name.empty()) {
				name = Recruit::DrawCrewName(lead);
				if (!name.empty()) {
					lead->SetDisplayName(name, true);
					Note(fmt::format("the leader {:08X} named {}", lead->GetFormID(), name));
				}
			}
			return name;
		}

		// the job's journal quest started, the player joining: a marker carrying the leader's name (the journal keeps it after
		// the party has gone), the dungeon, its door and its Boss (AGAdvTag.JobStart)
		void JobStart()
		{
			auto& r = g_run;
			auto* job = Hall<RE::TESQuest>(kJob);
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
			auto  edge = r.edge.get();
			if (!job || !pc || !base || !edge || !r.dungeon) return;
			const auto name = NameLeader();
			r.leaderName = name;
			auto       marker = pc->PlaceObjectAtMe(base, true);
			if (!marker) return;
			marker->SetDisplayName(name.empty() ? std::string(Leader() ? Leader()->GetDisplayFullName() : "") : name, true);
			NameJob(job, name);
			auto* boss = r.bosses.empty() ? nullptr : RE::TESForm::LookupByID<RE::TESObjectREFR>(r.bosses.front());
			Script("JobStart", job, static_cast<RE::TESObjectREFR*>(Leader()), marker.get(), r.dungeon, edge.get(), boss);
			r.job = true;
			r.jobAt = false;
			Note(fmt::format("the job's journal quest: {}", job->GetFullName()));
		}
		// the job at the door (stage 20), once JobStart is through: its stage 10, set last. Dispatched in one frame, the two calls
		// ran side by side, and the clear objective was shown before the dungeon's alias was filled ("Clear [...]", in a
		// test 2026-12-03, joining at the door); so called again each beat at the door or inside until it goes
		void JobAt()
		{
			auto& r = g_run;
			if (!r.job || r.jobAt) return;
			auto* job = Hall<RE::TESQuest>(kJob);
			if (!job || !job->IsRunning() || job->GetCurrentStageID() < 10 || job->GetCurrentStageID() >= 20) return;
			r.jobAt = true;
			Script("JobAt", job);
		}

		void Invite()
		{
			auto& r = g_run;
			NameLeader();
			r.met = true;
			r.talked = false;
			r.menuClosed = false;
			SetState(kInviting);
			Evaluate();
			Note("the leader comes up to invite the player");
		}

		// they go on to the dungeon without the player (declined, or the invitation never came to a talk)
		void Decline(std::string_view a_why)
		{
			SetState(kDeclined);
			SetRejoin(true);
			Evaluate();
			Note(fmt::format("declined ({}): they go on alone", a_why));
		}

		// the player has come: the door line (the leader near the player), and the player leads from here
		void Inside(bool a_door)
		{
			auto& r = g_run;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* lead = Leader();
			if (a_door && !r.doorSaid && lead && pc && Near(lead, pc, kDoorNear)) {
				Say(lead, kTopicDoor);
				r.doorSaid = true;
			}
			r.chatterAt = Clock::time_point{};
			SetState(kInside);
			Evaluate();
			JobAt();
			Note(fmt::format("the player leads; they follow{}", r.doorSaid ? " (the door line said)" : ""));
		}

		void Left(std::string_view a_why)
		{
			if (g_run.job) Script("JobFail", Hall<RE::TESQuest>(kJob));
			SetState(kLeft);
			Evaluate();
			Note(fmt::format("the player left before the Boss was dead ({}): the party goes on without them; nothing is cleared", a_why));
		}

		// a registered member of the player's party at their side (the challenge's "present")
		bool PartyAlong(RE::PlayerCharacter* a_pc)
		{
			auto* pl = RE::ProcessLists::GetSingleton();
			if (!pl || !a_pc) return false;
			for (auto& h : pl->highActorHandles)
				if (auto a = h.get(); a && !a->IsDead() && a->Is3DLoaded() && Near(a_pc, a.get(), kPresent) && Party::IsActiveMember(a.get())) return true;
			return false;
		}

		// the dungeon's threat rank: as its clear paid, else its zone's, else the player's rank
		int JobRank(int a_rank)
		{
			int rank = a_rank >= 0 ? a_rank : g_run.rank >= 0 ? g_run.rank : Dungeons::RankOf(g_run.dungeon);
			return rank >= 0 ? rank : Guild::Rank();
		}

		// the bonus for helping the party, as the dungeon is cleared: Reputation, a cleared dungeon's at its threat rank times
		// tagAlong.dungeonRepShare; the party's Renown with a member along. No gold: the job's gold is the party's, and the
		// player's share of it comes from the leader at the end (PayShare). Once. The line of what was given waits for the
		// dungeon's own "DUNGEON CLEARED" toast to carry it (one toast, not two); if none comes within kShareWaitSecs, it
		// shows on its own (Step)
		std::string Reward(int a_rank)
		{
			auto& r = g_run;
			if (r.rewarded) return {};
			r.rewarded = true;
			const int  rank = JobRank(a_rank);
			r.rank = rank;
			const int  rep = static_cast<int>(std::lround(static_cast<float>(Guild::DungeonRep(rank)) * g_repShare.load()));
			const bool party = PartyAlong(RE::PlayerCharacter::GetSingleton());
			const int  ren = party ? static_cast<int>(std::lround(g_renown.load())) : 0;
			if (rep > 0) Guild::AddReputation(static_cast<float>(rep), "a tag-along's job done");
			if (ren > 0) Party::AddTagAlongRenown(static_cast<float>(ren));
			r.shareLine = r.leaderName.empty() ? Loc::F("$AG_Hud_TagJobBonusParty", "Bonus for helping the party: Reputation +{}", rep)
			                                   : Loc::F("$AG_Hud_TagJobBonus", "Bonus for helping {}'s party: Reputation +{}", r.leaderName, rep);
			if (ren > 0) r.shareLine += Loc::F("$AG_Hud_TagJobRenown", " · Party Renown +{}", ren);
			r.shareAt = Clock::now();
			return fmt::format("; Reputation +{}{}", rep, ren > 0 ? fmt::format(", the party's Renown +{}", ren) : "");
		}

		// the player's share of the job's gold, from the leader as they thank the player: a cleared dungeon's gold at its
		// threat rank times tagAlong.payShare. Only then: a job that ends with no thanks pays no gold
		void PayShare(std::string_view a_why)
		{
			const int gold = static_cast<int>(std::floor(static_cast<float>(Guild::DungeonGold(JobRank(-1))) * g_payShare.load()));
			if (gold > 0) Script("Pay", RE::TESForm::LookupByID(kGold), static_cast<std::int32_t>(gold));
			Note(fmt::format("the leader's thanks ({}): the player's share, {} gold", a_why, gold));
		}
		void ShareOnItsOwn()
		{
			auto& r = g_run;
			if (r.shareLine.empty()) return;
			PrismaToast::Show(Loc::T("$AG_Toast_TagJobDone", "JOB DONE"), r.leaderName.empty() ? std::string{} : Loc::F("$AG_Toast_TagJobOf", "{}'s Job", r.leaderName), {},
				PrismaToast::Priority::kImportant, PrismaToast::Cue::kComplete, { r.shareLine });
			RE::SendHUDMessage::ShowHUDMessage(r.shareLine.c_str());
			Note("the share shown on its own (no dungeon toast came)");
			r.shareLine.clear();
		}

		// the end: the leader's word; and the player's party's Renown (guild.json tagAlong.renown) when one of its members was along
		void End(std::string_view a_why)
		{
			auto& r = g_run;
			if (r.job) Script("JobDone", Hall<RE::TESQuest>(kJob));
			r.talked = false;
			r.menuClosed = false;
			r.endWaitLogged = false;
			SetState(kDone);
			Evaluate();
			for (auto& h : r.party)
				if (auto a = h.get(); a && !a->IsDead()) Recruit::Goodwill(a.get(), "a tag-along's job seen through");
			const auto renown = Reward(-1);
			Note(fmt::format("the end ({}): the leader's word{}", a_why, renown));
		}

		// out to the edge marker, then on to an inn; the parting line when the end's line was said
		void Part(bool a_say, std::string_view a_why)
		{
			auto& r = g_run;
			if (auto* lead = Leader(); lead && a_say) Say(lead, kTopicParting);
			r.onwardToInn = false;
			if (auto e = r.edge.get()) Force(kAliasOnward, e.get());
			SetState(kParting);
			Evaluate();
			Note(fmt::format("parting ({}){}", a_why, a_say ? ", the parting line said" : ""));
		}

		// the party: anyone deleted dropped; anyone taken away by the state's rule (the road's: away and unseen; walking with the
		// player or at the door, the road's for the whole party once it has been so for kWalkAwaySecs; once the player has left
		// before the end, unseen alone); a body left lootable where they fell (Fallen.cpp: taken away only once far and unseen);
		// a new leader when theirs is dead
		void Prune(RE::PlayerCharacter* a_pc)
		{
			auto&      r = g_run;
			const bool following = r.state == kInviting || r.state == kInside || r.state == kDone || r.state == kEndSaid;
			const bool withPlayer = r.state == kWalking || r.state == kAtDoor || r.state == kLead;
			bool       partyAway = false;
			if (withPlayer && Visitors::IsSettled()) {   // (the clock starts again after a loading screen)
				const bool all = std::ranges::none_of(r.party, [&](const RE::ActorHandle& h) {
					auto a = h.get();
					return a && !a->IsDeleted() && !a->IsDisabled() && !a->IsDead() && (!Away(a_pc, a.get()) || Seen(a_pc, a.get(), kSight));
				});
				if (!all) r.awaySince = {};
				else if (r.awaySince == Clock::time_point{}) r.awaySince = Clock::now();
				partyAway = all && Secs(r.awaySince) > kWalkAwaySecs;
			} else r.awaySince = {};
			bool       changed = false;
			const auto lead = r.party.empty() ? RE::ActorHandle() : r.party.front();
			std::erase_if(r.party, [&](const RE::ActorHandle& h) {
				auto a = h.get();
				if (!a || a->IsDeleted() || a->IsDisabled()) {
					changed = true;
					return true;
				}
				if (a->IsDead()) {
					Fallen::Keep(a.get());
					changed = true;
					return true;
				}
				bool go = false;
				// (2026-12-02) walking toward the player first: on their way to a registered player (AGAdvTagPkgApproach),
				// not yet met: kept, unloaded or unseen, until WEScript's poll (a game hour); then the road's rule
				const bool approaching = r.state == kHeading && !r.met && Guild::Rank() >= 0 && Hours() < r.pollAt;
				if (withPlayer)
					go = partyAway;
				else if (!following && !approaching && r.state != kLeft)
					go = Away(a_pc, a.get()) && !Seen(a_pc, a.get(), kSight);
				else if (r.state == kLeft)
					go = Away(a_pc, a.get());   // (not on unseen: behind the player in a fight, 2026-12-04)
				if (go) {
					Visitors::Unmake(a.get());
					changed = true;
				}
				return go;
			});
			// the leader dead: the first of the others living leads on, a Friendly or Coin-minded one first (the lines are theirs)
			if (!r.party.empty() && (!Leader() || r.party.front() != lead)) {
				auto it = std::ranges::find_if(r.party, [](const RE::ActorHandle& h) {
					auto a = h.get();
					const int t = a ? Visitors::Temper(a.get()) : -1;
					return a && !a->IsDead() && (t == 0 || t == 1);
				});
				if (it == r.party.end()) it = std::ranges::find_if(r.party, [](const RE::ActorHandle& h) { auto a = h.get(); return a && !a->IsDead(); });
				if (it != r.party.end()) {
					std::iter_swap(r.party.begin(), it);
					if (auto a = r.party.front().get(); a) Visitors::LeadParty(a.get());   // (the party's own lead and its title too, on a death)
					changed = true;
					Note(fmt::format("a new leader, {:08X}", r.party.front().get() ? r.party.front().get()->GetFormID() : 0u));
				}
			}
			if (changed) {
				Seat();
				Evaluate();
				SyncMembers();
			}
		}

		// the leader now and then (Say, outside a talk): near the player, neither in combat, no talk open, on a timer started
		// the first time it is asked (so nothing is said the moment the walk or the inside begins)
		void Chatter(RE::PlayerCharacter* a_pc, RE::Actor* a_lead, RE::FormID a_topic, float a_min, float a_max)
		{
			auto& r = g_run;
			const auto now = Clock::now();
			auto next = [&] { return now + std::chrono::milliseconds(static_cast<int>(std::uniform_real_distribution<float>(a_min, a_max)(g_rng) * 1000.0f)); };
			if (r.chatterAt == Clock::time_point{}) {
				r.chatterAt = next();
				return;
			}
			if (now < r.chatterAt) return;
			auto*       ui = RE::UI::GetSingleton();
			const char* held = a_pc->IsInCombat() ? "the player in combat" : a_lead->IsInCombat() ? "the leader in combat" :
			                   !Near(a_lead, a_pc, kChatterNear) ? "the leader not near" :
			                   ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) ? "a talk open" : nullptr;
			const char* kind = a_topic == kTopicInside ? "inside" : "on-the-way";
			if (held) {
				if (!r.chatterHeld) Note(fmt::format("the leader's {} line due, held: {}", kind, held));
				r.chatterHeld = true;
				return;
			}
			Say(a_lead, a_topic);
			r.chatterAt = next();
			r.chatterHeld = false;
			Note(fmt::format("the leader's {} line said", kind));
		}

		// the leader's walk to the player has made no headway for a_secs (a cliff, or a river with no way across within the
		// loaded area). Never while the player is indoors (the search is outdoors), or once the leader is within kGreetNear
		// the end's talk waiting on the leader's force-greet (AGAdvTagPkgDone): that package set going again whenever another
		// runs out of a fight, and once the leader has been near the player kEndWaitLogSecs with no talk, what may stand in its
		// way logged once (in a test, 2026-12-03: the leader stood by the player for some 40 seconds before it opened)
		void EndWait(RE::PlayerCharacter* a_pc, RE::Actor* a_lead)
		{
			auto& r = g_run;
			auto* greet = Hall<RE::TESPackage>(kGreetDone);
			auto* pkg = a_lead->GetCurrentPackage();
			if (greet && pkg != greet && !a_lead->IsInCombat()) a_lead->EvaluatePackage(true, false);
			if (r.endWaitLogged || Secs(r.since) < kEndWaitLogSecs || !Near(a_lead, a_pc, kEndWaitNear)) return;
			r.endWaitLogged = true;
			const auto* ls = a_lead->AsActorState();
			const auto* ps = a_pc->AsActorState();
			Note(fmt::format("the end's talk not come in {:.0f} s, the leader {:.0f} from the player: package {:08X} (the end's walk up {:08X}{}); "
				"in combat: the leader {}, the player {}; weapon out: the leader {}, the player {}; the player sneaking {}",
				Secs(r.since), a_lead->GetPosition().GetDistance(a_pc->GetPosition()), pkg ? pkg->GetFormID() : 0u, greet ? greet->GetFormID() : 0u,
				pkg && pkg == greet ? ", running" : ", not running", a_lead->IsInCombat(), a_pc->IsInCombat(), ls && ls->IsWeaponDrawn(),
				ps && ps->IsWeaponDrawn(), a_pc->IsSneaking()));
		}

		// the walk with the player: a stand of the leader's (kStillSecs, the player within kStillNear) logged once, with what may
		// hold him: the package he runs and whose it is, where he and the player are, a talk or a fight, his party's distances
		// from him, and whether the hall's outdoor navmesh is fitted
		void WatchStill(RE::PlayerCharacter* a_pc, RE::Actor* a_lead)
		{
			auto&       r = g_run;
			const auto  p = a_lead->GetPosition();
			const bool  close = SamePlace(a_lead, a_pc) && p.GetDistance(a_pc->GetPosition()) < kStillNear;
			if (r.stillSince == Clock::time_point{} || p.GetDistance(r.stillAt) > kStillMove || !close) {
				r.stillAt = p;
				r.stillSince = Clock::now();
				r.stillLogged = false;
				return;
			}
			if (r.stillLogged || Secs(r.stillSince) < kStillSecs) return;
			r.stillLogged = true;
			auto*       pkg = a_lead->GetCurrentPackage();
			const auto* file = pkg ? pkg->GetFile(0) : nullptr;
			auto*       ui = RE::UI::GetSingleton();
			std::string others;
			for (auto& h : r.party)
				if (auto a = h.get(); a && a.get() != a_lead) {
					auto* op = a->GetCurrentPackage();
					others += fmt::format("{}{:08X} {} (package {:08X})", others.empty() ? "" : ", ", a->GetFormID(),
						SamePlace(a.get(), a_lead) ? fmt::format("{:.0f}", a->GetPosition().GetDistance(p)) : std::string("elsewhere"), op ? op->GetFormID() : 0u);
				}
			const auto* lc = a_lead->GetParentCell();
			const auto  pp = a_pc->GetPosition();
			Note(fmt::format("the walk: the leader has stood {:.0f} s at ({:.0f}, {:.0f}, {:.0f}) in {:08X}, the player {:.0f} from him at ({:.0f}, {:.0f}, {:.0f}): "
				"package {:08X} ({}); a talk open {}, in combat: the leader {}, the player {}; the others from him: {}; {}",
				Secs(r.stillSince), p.x, p.y, p.z, lc ? lc->GetFormID() : 0u, p.GetDistance(pp), pp.x, pp.y, pp.z, pkg ? pkg->GetFormID() : 0u,
				file ? file->GetFilename() : "?", ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME), a_lead->IsInCombat(), a_pc->IsInCombat(),
				others.empty() ? "none" : others, Nav::OutdoorStatus().starts_with("outdoor navmesh in by swap") ? "the hall's outdoor navmesh in" : "the hall's outdoor navmesh not in"));
		}

		bool Stuck(RE::PlayerCharacter* a_pc, RE::Actor* a_lead, float a_secs)
		{
			auto& r = g_run;
			if (r.walkBestAt == Clock::time_point{}) r.walkBestAt = Clock::now();   // (a run taken up from a save)
			auto* cell = a_pc->GetParentCell();
			const float w = cell && !cell->IsInteriorCell() ? Walk::FromPlayer(a_lead->GetPosition()) : 0.0f;
			if (w <= kGreetNear || (w != Walk::kNone && (r.walkBest == Walk::kNone || w < r.walkBest - kHeadway))) {
				if (w != Walk::kNone) r.walkBest = w;
				r.walkBestAt = Clock::now();
				return false;
			}
			return Secs(r.walkBestAt) > a_secs;
		}

		bool MayMeet(RE::PlayerCharacter* a_pc, RE::Actor* a_lead)
		{
			if (!Seen(a_pc, a_lead, kMeet) || a_pc->IsInCombat() || a_lead->IsInCombat()) return false;
			if (float w = Walk::kNone; !Walk::Reachable(a_lead->GetPosition(), &w) || w > kMeetWalk) return false;
			if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) return false;
			auto* challenge = Hall<RE::TESGlobal>(kChallengeState);
			return !challenge || challenge->value == 0.0f;   // never in the middle of a challenge
		}

		void Step(RE::PlayerCharacter* a_pc)
		{
			auto& r = g_run;
			Prune(a_pc);
			if (r.party.empty()) return Cleanup("the party is gone");
			auto* lead = Leader();
			if (!lead) return;   // only bodies left: they go when out of sight
			auto  edge = r.edge.get();
			if (!r.shareLine.empty() && Secs(r.shareAt) > kShareWaitSecs) ShareOnItsOwn();
			if (r.state == kAtDoor || r.state == kInside) JobAt();
			switch (r.state) {
			case kHeading:
				if (BossesDown()) return Part(false, "the place was cleared before they got there");
				if (!r.met && Guild::Rank() >= 0) {   // (nobody invites a player the Guild has not registered)
					if (MayMeet(a_pc, lead)) return Invite();
					// on the way to the player (the approach, until the hour is out) with no way to them: on to the dungeon alone
					if (Hours() < r.pollAt && Stuck(a_pc, lead, kApproachStuck)) return Part(false, "no way to the player on foot");
				}
				return;
			case kInviting:
				if (!SamePlace(lead, a_pc) || Gone(lead, a_pc)) return Decline("the player went away");
				if (r.menuClosed && Secs(r.menuClosedAt) > kMenuGraceSecs) return Decline("the talk closed without an answer");
				// WEScript's poll: the leader unloaded, or (the one safety, at the same poll) the talk never came
				if (!r.talked && Hours() >= r.pollAt) return Decline(lead->Is3DLoaded() ? "the leader never reached the player in a game hour" : "the leader unloaded");
				if (!r.talked && Stuck(a_pc, lead, kInviteStuck)) return Decline("the leader's walk up made no headway");
				return;
			case kDeclined:
				// declined, on their way: the change of mind is open until they reach the dungeon's door
				if (edge && Near(lead, edge.get(), kArrive)) SetRejoin(false);
				return;
			case kWalking:
			case kAtDoor:
				{
					if (BossesDown()) return Part(false, "the place was cleared before they went in");
					if (r.state == kWalking && edge && Near(lead, edge.get(), kArrive)) {
						SetState(kAtDoor);
						Evaluate();
						JobAt();
						Note("at the door, waiting for the player");
					}
					if (InDungeon(a_pc)) return Inside(true);
					if (r.state == kAtDoor && Near(lead, a_pc, kDoorNear) && Seen(a_pc, lead, kDoorNear)) return Inside(true);
					if (r.state == kWalking && ShowState()) {
						Evaluate();
						Note(HallLeg() ? "the walk: in the Guild Hall, they follow the player out" : "the walk: out of the Guild Hall, the leader leads on");
					}
					if (r.state == kWalking) {
						WatchStill(a_pc, lead);
						Chatter(a_pc, lead, kTopicOnWay, kOnWayMin, kOnWayMax);
					}
					return;
				}
			case kLead:
				// the player leads (they follow, the leader's on-the-way line not said): inside as the player goes in; the door
				// line was said as they took the lead
				if (BossesDown()) return Part(false, "the place was cleared before they went in");
				if (InDungeon(a_pc)) return Inside(false);
				return;
			case kInside:
				{
					const bool in = InDungeon(a_pc);
					if (in) r.entered = true;
					// the end on the game's own "cleared", the same as the DUNGEON CLEARED toast (Dungeons.cpp), so the two never
					// disagree and the share rides that toast (2026-12-02). The leader's word waits for calm, as Nessa's
					// in Steady Hands: neither they nor the player in combat for kCalmBeats beats running (a force-greet in or just
					// after a fight runs as a passing remark with no talk opened: a test, 2026-12-02)
					if (!r.cleared && r.dungeon && r.dungeon->IsCleared()) {
						r.cleared = true;
						r.calmBeats = 0;
						if (r.job) Script("JobDone", Hall<RE::TESQuest>(kJob));   // (the journal with the toast; End's call then does nothing)
						Note("the dungeon is cleared: the leader's word once all is calm");
					}
					if (r.cleared) {
						r.calmBeats = !a_pc->IsInCombat() && !lead->IsInCombat() ? r.calmBeats + 1 : 0;
						if (r.calmBeats >= kCalmBeats) return End("the dungeon is cleared, all calm");
					} else {
						// out and away from the door, whether or not they went in: outside it the location's border follows cells,
						// and a fight on Bleak Falls Barrow's stairs read as out of the dungeon (2026-12-04)
						const bool farFromDoor = !edge || !Near(a_pc, edge.get(), kDoorArea);
						if (!in && farFromDoor) return Left(r.entered ? "out of the dungeon" : "never went in");
						// the door line not said at the door (a fight there, or the leader not near): said once all is calm
						if (!r.doorSaid && !a_pc->IsInCombat() && !lead->IsInCombat() && Near(lead, a_pc, kDoorNear)) {
							Say(lead, kTopicDoor);
							r.doorSaid = true;
							r.chatterAt = Clock::time_point{};
							Note("the door line said, once calm");
						} else if (r.doorSaid)
							Chatter(a_pc, lead, kTopicInside, kInsideMin, kInsideMax);
					}
					// the follow above everything: one not in a fight and on another package is set going again
					auto* follow = Hall<RE::TESPackage>(kFollowPlayer);
					if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) return;   // (not in the middle of a talk or a trade)
					for (auto& h : r.party)
						if (auto a = h.get(); a && !a->IsDead() && !a->IsInCombat() && follow && a->GetCurrentPackage() != follow) a->EvaluatePackage(true, false);
					return;
				}
			case kDone:
				if (r.menuClosed && Secs(r.menuClosedAt) > kMenuGraceSecs) return Part(true, "the end's talk over");
				if (!r.talked) EndWait(a_pc, lead);
				// (the player gone out of the place: the force-greet may still bring the leader to them, until WEScript's poll)
				if (!r.talked && Gone(lead, a_pc)) return Part(false, "the player went away before the end's talk");
				if (!r.talked && Hours() >= r.pollAt) return Part(false, lead->Is3DLoaded() ? "the end's talk never came in a game hour" : "the leader unloaded");
				return;
			case kEndSaid:
				// the end's line said in a talk, its farewell open: closed without it, they part with the parting line (after a
				// load, with no talk open, at once)
				if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) return;
				if (!r.menuClosed || Secs(r.menuClosedAt) > kMenuGraceSecs) return Part(true, "the end's talk closed without the farewell");
				return;
			case kParting:
				if (!r.onwardToInn && edge && Near(lead, edge.get(), kArrive)) {
					r.onwardToInn = true;
					if (auto* inn = Roads::InnIn(HoldOf(r.dungeon))) {
						Force(kAliasOnward, inn);
						Evaluate();
						Note(fmt::format("out at the edge marker: on to the inn {:08X}", inn->GetFormID()));
					}
				}
				return;
			default:
				return;
			}
		}

		struct Sinks final : RE::BSTEventSink<RE::MenuOpenCloseEvent>, RE::BSTEventSink<RE::TESActivateEvent>
		{
			static Sinks* Get()
			{
				static Sinks s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (!a_e || a_e->menuName != RE::DialogueMenu::MENU_NAME) return RE::BSEventNotifyControl::kContinue;
				const bool opening = a_e->opening;
				SKSE::GetTaskInterface()->AddTask([opening] {
					std::lock_guard l(g_lock);
					auto& r = g_run;
					if (r.state != kInviting && r.state != kDone && r.state != kEndSaid) return;
					if (opening) {
						// the leader's talk (the force-greet's), not someone else's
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

			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_e, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				if (!a_e || !a_e->objectActivated || !a_e->actionRef || !a_e->actionRef->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
				if (auto* a = a_e->objectActivated->As<RE::Actor>()) {   // (the ask's roll before the talk's choices are built)
					std::lock_guard l(g_lock);
					AskRoll(a, true);
				}
				const auto id = a_e->objectActivated->GetFormID();
				SKSE::GetTaskInterface()->AddTask([id] {
					std::lock_guard l(g_lock);
					auto& r = g_run;
					if (r.state == kInside && std::ranges::find(r.containers, id) != r.containers.end()) r.containerOpened = true;
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void LoadConfig()
	{
		float chance = 25.0f, renown = 3.0f, pay = 0.5f, repShare = 0.5f;
		try {
			std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/guild.json");
			if (f) {
				auto j = nlohmann::json::parse(f, nullptr, true, true);
				if (j.contains("tagAlong")) {
					chance = std::clamp(j.at("tagAlong").value("chance", chance), 0.0f, 100.0f);
					renown = std::max(0.0f, j.at("tagAlong").value("renown", renown));
					pay = std::max(0.0f, j.at("tagAlong").value("payShare", pay));
					repShare = std::max(0.0f, j.at("tagAlong").value("dungeonRepShare", repShare));
				}
			}
		} catch (const std::exception& e) {
			SKSE::log::error("TagAlong: guild.json: {}", e.what());
		}
		g_chance = chance;
		g_renown = renown;
		g_payShare = pay;
		g_repShare = repShare;
		SKSE::log::info("TagAlong: {}% of road parties led by a Friendly or Coin-minded adventurer on their way to a dungeon; the party's Renown {} with a member along", chance, renown);
	}

	void Install()
	{
		if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) events->AddEventSink<RE::TESActivateEvent>(Sinks::Get());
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

	bool Roll(RE::Actor* a_leader, std::string* a_why)
	{
		const auto no = [&](const char* a_w) {
			if (a_why) *a_why = a_w;
			return false;
		};
		const float chance = g_chance;
		if (!g_on) return no("tag-alongs off (MCM)");
		if (chance <= 0.0f) return no("0% in guild.json");
		if (!a_leader) return no("no leader");
		if (Guild::Rank() < 0) return no("the player not registered");   // (nobody invites a player the Guild has not registered)
		const int t = Visitors::Temper(a_leader);
		if (t != 0 && t != 1) return no("the leader neither Friendly nor Coin-minded");
		std::lock_guard l(g_lock);
		if (g_run.state != kNone) return no("another tag-along under way");
		if (std::uniform_real_distribution<float>(0.0f, 100.0f)(g_rng) >= chance) return no("not rolled");
		return true;
	}

	std::string Take(const std::vector<RE::Actor*>& a_party, RE::BGSLocation* a_hold)
	{
		std::lock_guard l(g_lock);
		if (g_run.state != kNone) return "a tag-along is already under way";
		auto* f = Hall<RE::TESFaction>(kFaction);
		if (!Quest() || !f || !Hall<RE::TESGlobal>(kStateGlobal)) return "no tag-along records in the hall's plugin";
		if (a_party.size() < 2) return "not a party";
		std::string why;
		auto        pick = g_forcedPick ? std::exchange(g_forcedPick, std::nullopt) : PickDungeon(a_hold, why);
		if (!pick) return why;
		Run r;
		r.dungeon = pick->loc;
		r.edge = pick->edge->GetHandle();
		r.bosses = pick->bosses;
		r.containers = pick->containers;
		for (auto* a : a_party)
			if (a && r.party.size() <= kCrew) r.party.push_back(a->GetHandle());
		g_run = std::move(r);
		SetState(kHeading);
		for (auto& h : g_run.party)
			if (auto a = h.get()) Visitors::SetStepOf(a.get(), kTagStep);
		Seat();
		Force(kAliasEdge, pick->edge);
		Force(kAliasBoss, RE::TESForm::LookupByID<RE::TESObjectREFR>(pick->bosses.front()));
		Force(kAliasOnward, pick->edge);
		Script("SetLocation", static_cast<RE::TESQuest*>(Quest()), static_cast<std::int32_t>(kAliasDungeon), static_cast<RE::BGSLocation*>(pick->loc));
		NameDungeonInChoices(pick->loc);
		if (!pick->containers.empty()) Force(kAliasContainer, RE::TESForm::LookupByID<RE::TESObjectREFR>(pick->containers.front()));
		Script("Allies", f);
		Evaluate();
		SyncMembers();
		auto* lead = Leader();
		Note(fmt::format("a party of {} led by {:08X} (temperament {}) on its way to {} ({} Boss(es), edge marker {:08X} {:.0f} from the player)", g_run.party.size(),
			lead ? lead->GetFormID() : 0u, lead ? Visitors::Temper(lead) : -1, pick->loc->GetFullName(), pick->bosses.size(), pick->edge->GetFormID(), pick->dist));
		return "";
	}

	namespace
	{
		bool JobAtLocked(RE::BGSLocation* a_dungeon)
		{
			const auto& r = g_run;
			if (!a_dungeon || !r.dungeon || !r.job) return false;
			if (a_dungeon != r.dungeon && !Under(a_dungeon, r.dungeon) && !Under(r.dungeon, a_dungeon)) return false;
			return r.state == kInside || r.state == kDone || r.state == kEndSaid || r.state == kParting || r.state == kLead;
		}
	}

	bool JobAt(RE::BGSLocation* a_dungeon)
	{
		std::lock_guard l(g_lock);
		return JobAtLocked(a_dungeon);
	}

	std::string ClearedLine(RE::BGSLocation* a_dungeon, int a_rank)
	{
		std::lock_guard l(g_lock);
		auto& r = g_run;
		if (!JobAtLocked(a_dungeon)) return {};
		if (const auto how = Reward(a_rank); !how.empty()) Note(fmt::format("the bonus given as the dungeon was cleared{}", how));
		auto line = std::move(r.shareLine);
		r.shareLine.clear();
		return line;
	}

	bool Busy(RE::Actor* a_actor)
	{
		if (!a_actor) return false;
		std::lock_guard m(g_membersLock);
		return std::ranges::find(g_members, a_actor->GetFormID()) != g_members.end();
	}

	bool OnJob(RE::Actor* a_actor)
	{
		if (!a_actor) return false;
		std::lock_guard m(g_membersLock);
		return !g_jobOver && std::ranges::find(g_members, a_actor->GetFormID()) != g_members.end();
	}

	std::vector<RE::Actor*> JobPartyOf(RE::Actor* a_actor)
	{
		std::vector<RE::Actor*> out;
		if (!a_actor) return out;
		std::lock_guard m(g_membersLock);
		if (std::ranges::find(g_members, a_actor->GetFormID()) == g_members.end()) return out;
		for (const auto id : g_members)
			if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id); a && !a->IsDead() && !a->IsDeleted() && !a->IsDisabled()) out.push_back(a);
		return out;
	}

	void Choose(int a_choice)
	{
		if (a_choice >= 5 && a_choice <= 7) {
			SKSE::GetTaskInterface()->AddTask([a_choice] {
				RE::NiPointer<RE::Actor> lead;
				std::optional<Pick>      pick;
				{
					std::lock_guard l(g_lock);
					lead = g_offerLeader.get();
					g_offerLeader = {};
				}
				auto* ask = Hall<RE::TESFaction>(kJobAsk);
				auto* mtm = RE::MenuTopicManager::GetSingleton();
				if (!lead && mtm) lead = RE::NiPointer<RE::Actor>(mtm->speaker.get() ? mtm->speaker.get()->As<RE::Actor>() : nullptr);
				// the offer taken or declined is gone; a no said keeps the dungeon the AI may still be talked into (AiOf)
				if (lead) {
					std::lock_guard l(g_lock);
					if (const auto it = g_offers.find(lead->GetFormID()); it != g_offers.end()) {
						if (a_choice == 5 && it->second.yes) pick = it->second.pick;
						if (a_choice != 7) g_offers.erase(it);
					}
				}
				if (lead && ask) lead->AddToFaction(ask, 3);   // asked and answered: the choice shows no more
				if (a_choice != 5 || !lead || !pick) return;
				if (!g_on) return Note("the player took the job asked for, but tag-alongs are off (MCM)");
				// the ask's yes taken: the dungeon the one named in the choice
				SetOut(lead.get(), std::move(pick), "the player took the job asked for: they lead to the dungeon");
			});
			return;
		}
		SKSE::GetTaskInterface()->AddTask([a_choice] {
			std::lock_guard l(g_lock);
			auto& r = g_run;
			r.menuClosed = false;
			if (a_choice == 0 && r.state == kInviting) return Decline("the player said no");
			if (a_choice == 1 && r.state == kInviting) {
				SetState(kWalking);
				Evaluate();
				JobStart();
				return Note("the player tags along: they lead to the dungeon");
			}
			if (a_choice == 4 && (r.state == kWalking || r.state == kAtDoor || r.state == kInside || r.state == kLead)) return Left("the player abandoned the job");
			// "Allow me to lead the way. (Take the lead)": they follow the player from here, for the rest of the job; the leader's
			// "you take the lead" at the door is said by now (their answer), so it is not said again
			if (a_choice == 9 && r.state == kWalking) {
				r.doorSaid = true;
				r.chatterAt = Clock::time_point{};
				SetState(kLead);
				Evaluate();
				return Note("the player takes the lead: they follow");
			}
			if (a_choice == 3 && r.state == kDeclined) {
				SetRejoin(false);
				SetState(kWalking);
				Evaluate();
				JobStart();
				return Note("the player changed their mind: they lead to the dungeon");
			}
			if (a_choice == 2 && r.state == kDone) {
				// in a talk: on to the farewell (the player's "Farewell."), where the force-greet no longer runs; they part on it, or
				// as the talk closes (the end-said step)
				if (r.talked) {
					PayShare("in a talk");
					SetState(kEndSaid);
					Evaluate();
					return Note("the end's line said in a talk: the farewell open");
				}
				// said with no talk window opened (a passing remark): back to following the player (its package), and the end's
				// force-greet set going again once all is calm (the inside step's cleared rule), kEndTries times in all; the
				// last of them pays the share, as the leader parts on it
				if (++r.endTries >= kEndTries) {
					PayShare("outside a talk, the last try");
					return Part(true, "the end's line said outside a talk, again");
				}
				r.calmBeats = 0;
				SetState(kInside);
				Evaluate();
				return Note("the end's line ran with no talk opened: the force-greet again once calm");
			}
			if (a_choice == 8 && (r.state == kDone || r.state == kEndSaid)) return Part(false, "the player's farewell, answered with the parting line");
			SKSE::log::info("TagAlong: answer {} in state {}, nothing waiting for it", a_choice, r.state);
		});
	}

	Ai AiOf(RE::Actor* a_actor)
	{
		Ai out;
		if (!a_actor || a_actor->IsDead()) return out;
		std::lock_guard l(g_lock);
		const auto& r = g_run;
		// the job's ask: as the menu shows it (tag-alongs on, a party's leader, registered player, not challenging, not in
		// trouble, no tag-along under way), with a dungeon picked as their job was rolled (a no by the odds: the AI's alone)
		if (g_on && r.state == kNone && Guild::Rank() >= 0) {
			auto*      ask = Hall<RE::TESFaction>(kJobAsk);
			auto*      who = Hall<RE::TESFaction>(kChallengerFaction);
			auto*      rescue = Hall<RE::TESFaction>(kRescueFaction);
			const int  now = ask ? a_actor->GetFactionRank(ask, false) : -1;
			const auto it = g_offers.find(a_actor->GetFormID());
			const bool busy = (who && a_actor->GetFactionRank(who, false) >= 0) || (rescue && a_actor->GetFactionRank(rescue, false) >= 0);
			if (now >= 1 && now <= 3 && it != g_offers.end() && !busy) {
				const auto members = PartyOf(a_actor);
				if (members.size() >= 2 && std::ranges::none_of(members, [](RE::Actor* m) { return Visitors::StepOf(m) == kVisitLeave; })) {
					out.offer = it->second.yes ? 1 : 0;
					out.dungeon = it->second.pick.loc && it->second.pick.loc->GetFullName() ? it->second.pick.loc->GetFullName() : "";
				}
			}
		}
		// the run's leader: "Changed my mind." while a declined party may still take the player along; "Allow me to lead the
		// way." on the walk (outside the Guild Hall, where the state global reads "the player leads" already); "Change of plans."
		// until the job is done. Tag-alongs off: the first two are not offered (the next beat parts the party)
		auto* lead = r.party.empty() ? nullptr : r.party.front().get().get();
		if (lead == a_actor) {
			auto* may = Hall<RE::TESGlobal>(kMayRejoin);
			out.rejoin = g_on && r.state == kDeclined && may && may->value >= 1.0f;
			out.lead = g_on && r.state == kWalking && !HallLeg();
			out.abandon = r.state == kWalking || r.state == kAtDoor || r.state == kInside || r.state == kLead;
		}
		return out;
	}

	std::string AiDo(RE::Actor* a_actor, std::string_view a_what)
	{
		if (!a_actor) return "refused: no one";
		const auto ai = AiOf(a_actor);
		if (a_what == "Offer") {
			if (ai.offer < 0) return "refused: no job to offer the player now";
			SKSE::GetTaskInterface()->AddTask([h = a_actor->GetHandle(), yes = ai.offer == 1] {
				auto lead = h.get();
				if (!lead) return;
				std::optional<Pick> pick;
				{
					std::lock_guard l(g_lock);
					if (!g_on) return Note("the AI's job offer, but tag-alongs are off (MCM)");
					if (g_run.state != kNone) return Note("the AI's job offer, but another tag-along is under way");
					const auto it = g_offers.find(lead->GetFormID());
					if (it == g_offers.end()) return Note(fmt::format("the AI's job offer, but {:08X} has no dungeon picked any more", lead->GetFormID()));
					pick = it->second.pick;
					g_offers.erase(it);
					if (g_offerLeader == lead->GetHandle()) g_offerLeader = {};
				}
				if (auto* ask = Hall<RE::TESFaction>(kJobAsk)) lead->AddToFaction(ask, 3);   // asked and answered: the menu's choice shows no more
				SetOut(lead.get(), std::move(pick), yes ? "the AI's job offer (their roll's yes): they lead to the dungeon" : "the AI talked round (their roll said no): they lead to the dungeon");
			});
			return "setting out with the player to " + (ai.dungeon.empty() ? std::string("a dungeon nearby") : ai.dungeon);
		}
		if (a_what == "Rejoin") {
			if (!ai.rejoin) return "refused: no declined invitation to take up again";
			Choose(3);
			return "taking the player along after all";
		}
		if (a_what == "Lead") {
			if (!ai.lead) return "refused: not on the walk to the dungeon";
			Choose(9);
			return "the party follows the player from here";
		}
		if (a_what == "Abandon") {
			if (!ai.abandon) return "refused: no job under way";
			Choose(4);
			return "the player has left the job";
		}
		return "refused: no such tag-along action";
	}

	void Beat()
	{
		std::lock_guard l(g_lock);
		RollNear();
		if (g_run.state == kNone) return;
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc || !pc->Is3DLoaded()) return;
		if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return;
		// tag-alongs turned off with one under way and not yet over: the party parts, as at an end that came early (out to
		// the dungeon's edge marker, then on to an inn; the job fails once they are gone), and no change of mind is offered
		if (!g_on && !Over(g_run.state)) {
			SetRejoin(false);
			Part(false, "tag-alongs turned off (MCM)");
		}
		Step(pc);
	}

	void OnGameLoaded()
	{
		// tag-alongs as this save left it, before a tag-along it holds is taken up (the menu's own setting reaches the DLL
		// later, from Papyrus: a beat before it would part a party this save has on its way)
		if (auto* on = Hall<RE::TESGlobal>(kOnGlobal)) g_on = on->value != 0.0f;
		std::lock_guard l(g_lock);
		g_run = Run{};
		g_offers.clear();
		g_offerLeader = {};
		auto* q = Quest();
		auto* g = Hall<RE::TESGlobal>(kStateGlobal);
		auto* f = Hall<RE::TESFaction>(kFaction);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!q || !g || !f || !pc) return SyncMembers();
		int state = static_cast<int>(g->value);
		// the job's journal quest: its name is not in the save (the quest's own record's), so given again from the marker that
		// carries the leader's name
		auto* job = Hall<RE::TESQuest>(kJob);
		std::string jobLeader;
		if (job && job->IsRunning())
			if (auto* m = AliasRef(job, 4))
				if (const auto* x = m->extraList.GetByType<RE::ExtraTextDisplayData>(); x && x->displayName.c_str()) {
					jobLeader = x->displayName.c_str();
					NameJob(job, jobLeader);
				}
		// the save's party, as its aliases hold them
		std::vector<RE::ActorHandle> party;
		for (std::uint32_t i = 0; i <= kCrew; ++i)
			if (auto* ref = AliasRef(q, i))
				if (auto* a = ref->As<RE::Actor>(); a && !a->IsDeleted() && !a->IsDisabled()) party.push_back(a->GetHandle());
		auto* edge = AliasRef(q, kAliasEdge);
		RE::BGSLocation* dungeon = nullptr;
		if (auto* dh = RE::TESDataHandler::GetSingleton(); dh && edge)
			for (auto* loc : dh->GetFormArray<RE::BGSLocation>())
				if (loc && !dungeon)
					for (auto& sr : loc->specialRefs)
						if (sr.type && sr.type->GetFormID() == kEdgeType && sr.refData.refID == edge->GetFormID()) {
							dungeon = loc;
							break;
						}
		// the edge alias holds the dungeon's door where it has one (PickDungeon: DoorOf), never a special ref of its
		// location: the dungeon is then the one the door leads into
		if (!dungeon) dungeon = DungeonOfDoor(edge);
		// anyone left on the tag-along's step who is not of the party (a save from an older run): taken away
		std::vector<RE::Actor*> strays;
		{
			const auto& [map, lock] = RE::TESForm::GetAllForms();
			const RE::BSReadLockGuard rl{ lock.get() };
			if (map)
				for (auto& [id, form] : *map)
					if (id >= 0xFF000000)
						if (auto* a = form ? form->As<RE::Actor>() : nullptr; a && !a->IsDeleted() && Visitors::StepOf(a) == kTagStep)
							if (state == kNone || std::ranges::find(party, a->GetHandle()) == party.end()) strays.push_back(a);
		}
		for (auto* a : strays) Visitors::Unmake(a);
		// the lead's 11 read while the player or the leader is in the hall is the walk's way out of it (HallLeg): the player's
		// own lead is never offered there
		if (auto lead = party.empty() ? RE::NiPointer<RE::Actor>() : party.front().get(); state == kLead && (GuildHall::PlayerInHall() || (lead && GuildHall::InHall(lead.get()))))
			state = kWalking;
		if (state == kNone) {
			if (!strays.empty()) Note(fmt::format("{} of an earlier tag-along in the save taken away", strays.size()));
			return SyncMembers();
		}
		if (state < kNone || state > kLead || party.empty() || !edge || !dungeon) {
			Note(fmt::format("a tag-along in the save let go (state {}, {} of the party, edge marker {}, dungeon {}; {} taken away)", state, party.size(),
				edge != nullptr, dungeon != nullptr, strays.size()));
			g_run.party = std::move(party);
			return Cleanup("not taken up again after the load");
		}
		auto& r = g_run;
		r.party = std::move(party);
		r.edge = edge->GetHandle();
		r.dungeon = dungeon;
		NameDungeonInChoices(dungeon);
		BossesOf(dungeon, r.bosses, r.containers);
		r.state = state;
		ShowState();
		r.since = Clock::now();
		r.pollAt = Hours() + kPollHours;
		r.met = state != kHeading;
		r.doorSaid = state >= kInside;   // (kLead too: said as the player took the lead)
		r.entered = state == kInside && InDungeon(pc);
		r.onwardToInn = state == kParting && AliasRef(q, kAliasOnward) != edge;
		r.job = job && job->IsRunning() && job->GetCurrentStageID() < 100 && state >= kWalking && state != kDeclined;
		r.jobAt = r.job && job->GetCurrentStageID() >= 20;
		r.leaderName = jobLeader;
		// cleared before the save: the share was given then (Reward's own flag is not in the save); the leader's word waits for
		// calm again
		r.cleared = (state == kInside || state == kDone) && dungeon->IsCleared();
		r.rewarded = r.cleared || state == kDone || state == kParting || state == kEndSaid;
		Script("Allies", f);
		Evaluate();
		SyncMembers();
		Note(fmt::format("taken up again after the load: {} ({} of the party, {})", kStateNames[state], r.party.size(), dungeon->GetFullName()));
	}

	std::string DebugStart(int a_count, int a_temper)
	{
		{
			std::lock_guard l(g_lock);
			if (g_run.state != kNone) return "a tag-along is already under way (DebugAdvTagEnd)";
		}
		if (!Quest()) return "no tag-along records in the hall's plugin";
		if (const auto why = Roads::MeetTag(std::clamp(a_count, 2, 4), a_temper); !why.empty()) return "none made: " + why;
		std::lock_guard l(g_lock);
		auto  edge = g_run.edge.get();
		auto* pc = RE::PlayerCharacter::GetSingleton();
		return fmt::format("made: a party of {} on its way to {} (edge marker {:.0f} from the player); DebugAdvTagJump(2) for the invitation now",
			g_run.party.size(), g_run.dungeon ? g_run.dungeon->GetFullName() : "?", edge && pc ? edge->GetPosition().GetDistance(pc->GetPosition()) : -1.0f);
	}

	std::string DebugJump(int a_state)
	{
		if (a_state != kInviting && a_state != kWalking && a_state != kAtDoor && a_state != kInside && a_state != kLeft && a_state != kDone && a_state != kLead)
			return "jump to 2 (the invitation), 3 (accepted), 5 (at the door), 6 (inside), 7 (the player left), 8 (the Boss dead) or 11 (the player leads)";
		{
			std::lock_guard l(g_lock);
			if (g_run.state == kNone) return "no tag-along under way (DebugAdvTag)";
		}
		SKSE::GetTaskInterface()->AddTask([a_state] {
			std::lock_guard l(g_lock);
			auto& r = g_run;
			if (r.state == kNone) return;
			Note(fmt::format("DevBench: from {} to {}", kStateNames[r.state], kStateNames[a_state]));
			switch (a_state) {
			case kInviting:
				return Invite();
			case kWalking:
				r.met = true;
				SetState(kWalking);
				return Evaluate();
			case kAtDoor:
				{
					r.met = true;
					auto  edge = r.edge.get();
					float off = 0.0f;
					for (auto& h : r.party)
						if (auto a = h.get(); a && !a->IsDead() && edge) {
							Script("MoveNear", a.get(), static_cast<RE::TESObjectREFR*>(edge.get()), off);
							off += 80.0f;
						}
					SetState(kAtDoor);
					return Evaluate();
				}
			case kInside:
				r.met = true;
				return Inside(false);
			case kLeft:
				return Left("DevBench");
			case kDone:
				return End("DevBench: as if the Boss were dead");
			case kLead:
				r.met = true;
				r.doorSaid = true;
				SetState(kLead);
				return Evaluate();
			default:
				return;
			}
		});
		return fmt::format("queued: to {}", kStateNames[a_state]);
	}

	std::string DebugEnd()
	{
		SKSE::GetTaskInterface()->AddTask([] {
			std::lock_guard l(g_lock);
			if (g_run.state != kNone) Cleanup("DevBench");
		});
		return "queued";
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		const auto& r = g_run;
		auto*       g = Hall<RE::TESGlobal>(kStateGlobal);
		auto*       pc = RE::PlayerCharacter::GetSingleton();
		std::string out = fmt::format("tag along: {} (state global {}); settings: {}% of the parties that may, the party's Renown {}; last: {}",
			r.state >= kNone && r.state <= kLead ? kStateNames[r.state] : "?", g ? g->value : -1.0f, g_chance.load(), g_renown.load(), g_last);
		if (r.state == kNone) return out;
		auto edge = r.edge.get();
		out += fmt::format("\ndungeon {} {:08X}, cleared {}; edge marker {:08X} {:.0f} from the player; the player inside {}, has been in {}; met {}, door line {}, talked {}, container opened {}",
			r.dungeon ? r.dungeon->GetFullName() : "?", r.dungeon ? r.dungeon->GetFormID() : 0u, r.dungeon && r.dungeon->IsCleared(), edge ? edge->GetFormID() : 0u,
			edge && pc && SamePlace(edge.get(), pc) ? edge->GetPosition().GetDistance(pc->GetPosition()) : -1.0f, pc && InDungeon(pc), r.entered, r.met, r.doorSaid,
			r.talked, r.containerOpened);
		out += "\nBosses:";
		for (const auto id : r.bosses) {
			auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
			out += fmt::format(" {:08X} {}", id, !a ? "gone" : a->IsDead() ? "dead" : "alive");
		}
		out += "\nparty:";
		for (auto& h : r.party)
			if (auto a = h.get()) {
				auto* pkg = a->GetCurrentPackage();
				out += fmt::format("\n  {:08X} {} temperament {} {} step {} package {:08X} {:.0f} from the player{}", a->GetFormID(), a->GetDisplayFullName(),
					Visitors::Temper(a.get()), a->IsDead() ? "dead" : "alive", Visitors::StepOf(a.get()), pkg ? pkg->GetFormID() : 0u,
					pc && SamePlace(a.get(), pc) ? a->GetPosition().GetDistance(pc->GetPosition()) : -1.0f, h == r.party.front() ? " (leader)" : "");
			}
		return out;
	}
}
