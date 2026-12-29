// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Recruit.h"
#include "AdvActions.h"
#include "BioSeeds.h"
#include "MemberCards.h"
#include "NamedParties.h"

#include "Challenge.h"
#include "Fallen.h"
#include "Guild.h"
#include "RankCore.h"
#include "Roads.h"
#include "Rescue.h"
#include "TagAlong.h"
#include "Visitors.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <random>
#include <memory>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace AG::Recruit
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		// npcgen's adventurers expansion, the recruiting's block (0xA300, in this order): the quest (alias i holds recruit
		// record i), the roll's faction, the recruits' faction (on the recruit records), the fee and place globals, ... the
		// topic of the line said after the fight
		constexpr RE::FormID kQuest = 0xA300, kRollFaction = 0xA301, kRecruitsFaction = 0xA302, kFeeGlobal = 0xA303, kPlaceGlobal = 0xA304;
		constexpr RE::FormID kTopicBeaten = 0xA30D;
		// the recruits' bare outfit, the block's last (2026-12-04: KeepGear)
		constexpr RE::FormID kBareOutfit = 0xA30F;
		// npcgen's interactions' switches (0x9F50-0x9F5F): AGAdvRecruitOn, 1 while recruiting is on (the asks' answers read it)
		constexpr RE::FormID kOnGlobal = 0x9F50;
		// the recruit's gear checked this often after the swap, this many times, until all of it is on (its 3D comes a moment
		// after it is placed)
		constexpr int kDressTries = 10, kDressMs = 500;
		// the won-over faction (npcgen's 0xA481): rank 0 rescued, 1 beaten in a lone challenge (WonOver)
		constexpr RE::FormID kWonOverFaction = 0xA481;
		// the expansion's temperament faction (Visitors.cpp: rank 0 Friendly, 1 Coin-minded, 2 Arrogant, 3 Brute) and the
		// hall visitor's base (its name is the random adventurer's own, "Adventurer", before any naming mod)
		constexpr RE::FormID kTemperFaction = 0xA000, kVisitorBase = 0x9E0A;
		// the roll's faction ranks: what the adventurer answers "Want to join me?" with (kInParty: a party's member, who
		// refuses to leave their party; kLeads: a party's leader, who always refuses; kLeaves: a party's member who would leave
		// it for the player, free or, Coin-minded, for twice their fee; kBruteYes / kBruteNo: a Brute the player's side beat in
		// a challenge, who joins free or refuses, rolled once at a party member's odds). kPending / kBrutePending: the odds to
		// be rolled as the player first talks to them (a lone Friendly or Coin-minded one, a party's member who might leave it;
		// a beaten Brute), with the player's Speech then: no answer shows for either. One who would be asked while every recruit
		// record of their kind is in use refuses, as any refusal (final): kRefuses, kInParty or kBruteNo
		enum Roll : int { kRefuses = 0, kAgrees = 1, kFightFirst = 2, kBeaten = 3, kAnswered = 4, kInParty = 5, kLeads = 6, kLeaves = 7, kBruteYes = 8, kBruteNo = 9,
			kPending = 10, kBrutePending = 11 };
		// npcgen's party block (0xA540): the faction every random adventurer in a party is in (rank 0), for their greeting
		constexpr RE::FormID kInPartyFaction = 0xA540;
		// Skyrim.esm: vanilla's follower quest, the factions its follower lines and dismissal read, the hireling fee, the two
		// follower voice lists and the six adventurer voices vanilla gives no follower lines (FemaleCommoner, MaleCommoner,
		// MaleCondescending and the High Elves' FemaleElfHaughty and MaleElfHaughty read the Neutral set, MaleSoldier the Rough
		// set; their takes ship with the hall)
		constexpr RE::FormID kDialogueFollower = 0x0750BA, kPotentialFollower = 0x05C84D, kHirelingGold = 0x0BCC96, kXMarker = 0x00003B;
		constexpr RE::FormID kFollowerCount = 0x0BCC98;   // PlayerFollowerCount: 1 while vanilla's follower place is taken
		constexpr RE::FormID kVoicesNeutral = 0x0D23AC, kVoicesRough = 0x0D23AE;
		constexpr RE::FormID kFemaleCommoner = 0x013ADE, kMaleCommoner = 0x013AD3, kMaleCondescending = 0x013AD9, kMaleSoldier = 0x01B55F;
		constexpr RE::FormID kFemaleElfHaughty = 0x013AF1, kMaleElfHaughty = 0x013AF0;   // the High Elf adventurers' (Visitors.cpp)
		// the odds an adventurer agrees, in percent, by their Guild rank against the player's: below, the same, one above, more
		// (a party's member leaving it, a beaten Brute: half of it); and the player's Speech on top, kSpeechBonus for every
		// kSpeechStep of the skill (Fortify Speech counted)
		constexpr float kOdds[] = { 50.0f, 30.0f, 15.0f, 5.0f };
		constexpr float kSpeechStep = 20.0f, kSpeechBonus = 5.0f;
		// (2026-12-05) goodwill: one the player rescued, saw a tag-along's job through with, or beat in a challenge
		// agrees more readily, kGoodwill on top (after a party member's half). Only at a roll still to come: an answer given
		// stands. Kept in the co-save (their FormIDs), under its own lock: given from Rescue's, TagAlong's and Challenge's
		constexpr float kGoodwill = 20.0f;
		std::mutex          g_goodwillLock;
		std::set<RE::FormID> g_goodwill;
		bool HasGoodwill(RE::Actor* a_actor)
		{
			std::lock_guard g(g_goodwillLock);
			return a_actor && g_goodwill.contains(a_actor->GetFormID());
		}
		constexpr float kRehireDays = 1.0f;     // dismissed, a paid recruit comes back free for a day (vanilla's SetHirelingRehire)
		constexpr float kStayDays = 7.0f;       // dismissed and not hired again, a recruit stays at the Guild Hall this long, then leaves for good
		constexpr float kBeatenSecs = 6.0f;     // after the fight: the beaten one's line said, then they join
		constexpr float kGone = 11000.0f;       // DevBench's adventurers: taken away beyond this, unseen (the road's)
		constexpr float kSeen = 8000.0f;
		constexpr float kJoinSecs = 10.0f;      // a recruit not yet the player's teammate this soon after joining is not dismissed
		// with SkyrimNet or CHIM: an answer still to be rolled (kPending, kBrutePending) is rolled as the player comes this near,
		// so the AI knows it before any talk; without them, as the player first talks to them (Decide)
		constexpr float kTalkReach = 2048.0f;
		// the challenge's challenger faction (npcgen's 0xA102): the menu's "who answers" leaves them out
		constexpr RE::FormID kChallengerFaction = 0xA102;

		struct Settings
		{
			std::vector<int> fee;                           // the fee by the adventurer's Guild rank (E..S); unset or negative: vanilla's HirelingGold
			float            orcParentNamePercent{ 0.0f };  // of the Orcs named from AG's lists, the share given a gro-/gra- parent name
		};

		struct Record
		{
			RE::TESNPC*   npc = nullptr;
			RE::FormID    kind = 0;      // the vanilla adventurer record it is templated on
			RE::TESNPC*   face = nullptr;   // that kind's face record (a fallback match: the record the face comes from)
			std::uint32_t alias = 0;
		};

		struct Entry
		{
			RE::FormID  record = 0;     // the recruit record (its local ID in the hall's plugin)
			std::string name;
			int         temper = -1;
			int         level = 1;
			int         rank = 0;       // their Guild rank when they joined (the fee's)
			bool        paid = false;   // joined for a fee (vanilla's CurrentHireling)
			bool        with = true;    // the player's follower now
			float       dismissedDay = -1.0f;
			bool        dead = false;
			// seen on SeverActions' companion roster while with the player. SeverActions takes on a follower another mod made
			// (its teammate monitor) as hands-off, and its dismissal of one leaves the teammate flag on: off its roster and out
			// of vanilla's follower quest is how that dismissal shows (Watch)
			bool        sever = false;
			Clock::time_point joined{};   // (not saved) vanilla's follower quest is given a few seconds to take them
		};

		struct Names
		{
			std::vector<std::string> men, women, family;
			std::string              prefixMen, prefixWomen;
		};

		std::mutex                    g_lock;
		std::atomic<bool>             g_on{ true };   // MCM > NPC Adventurers > Recruitment
		Settings                      g_cfg;
		std::vector<Record>           g_records;
		std::vector<Entry>            g_entries;
		std::set<std::string>         g_used;        // given names a recruit has had in this save
		std::unordered_map<RE::FormID, Names> g_names;   // AG's lists, by race (Skyrim.esm)
		std::vector<std::pair<RE::ActorHandle, Clock::time_point>> g_beaten;   // won over in the fight: they join once their line is said
		// one who said yes and cannot be taken away safely yet (still talking, or another's package aimed at them:
		// Visitors::WaitsOn): the whole swap waits, retried each beat (Beat). They count as answered from their yes, as
		// the swap has always marked them
		struct Waiting
		{
			RE::ActorHandle   who;
			bool              paid = false;
			std::string       why;
			Clock::time_point since;
			bool              warned = false;
			int               rank = -1;  // their roll rank before (put back if the swap is given up; -1: in no roll)
		};
		std::vector<Waiting>          g_waiting;
		struct SavedWaiting
		{
			RE::FormID  who = 0;
			bool        paid = false;
			std::string why;
			int         rank = -1;
		};
		std::vector<SavedWaiting>     g_savedWaiting;   // the co-save's waiting swaps, read before OnGameLoaded puts them back
		std::vector<RE::ActorHandle>  g_debugMade;
		int                           g_forced = -1;  // DevBench: the next roll's outcome
		// the refusals said (the answer's fragment, Choose 0): the answer they had before it and their base, kept in the co-save.
		// The roll's faction then reads "answered", as for anyone never asked, so this is how SkyrimNet and CHIM know one who
		// turned the player down (AiAnswerOf)
		struct SaidNo
		{
			int        rank = -1;
			RE::FormID base = 0;
		};
		std::unordered_map<RE::FormID, SaidNo> g_saidNo;
		// random adventurers another mod has with the player (Visitors::LetGo): watched until it lets go of them (WatchOthers).
		// A companion it dismisses becomes one of AG's recruits, already dismissed (SwapNow); one who only walked along is
		// taken away once out of sight, as a visitor is. Kept in the co-save (FormID, companion). Their own lock: Visitors
		// hands them over from under any file's
		struct Other
		{
			RE::ActorHandle who;
			RE::FormID      id = 0;
			bool            companion = false;
			bool            fresh = true;   // not yet taken out of AG's other lists (on the next beat)
		};
		std::mutex                               g_otherLock;
		std::vector<Other>                       g_others;
		std::vector<std::pair<RE::FormID, bool>> g_savedOthers;   // the co-save's, read before OnGameLoaded
		// SeverActions' busy bits (its NATIVE_API.md) besides those Visitors::WithPlayer reads: held at home, work or relax by
		// its schedule; a child
		constexpr std::uint32_t kSeverSchedule = 256, kSeverChild = 512, kSeverRoster = 1024;

		bool OnOthers(RE::Actor* a_actor)
		{
			std::lock_guard o(g_otherLock);
			const auto id = a_actor->GetFormID();
			return std::ranges::any_of(g_others, [&](const Other& x) { return x.id == id; });
		}
		std::mt19937                  g_rng{ std::random_device{}() };
		std::string                   g_last = "none yet";

		float Secs(Clock::time_point a_since) { return std::chrono::duration<float>(Clock::now() - a_since).count(); }

		void Note(std::string a_what)
		{
			SKSE::log::info("Recruit: {}", a_what);
			g_last = std::move(a_what);
		}

		template <class T>
		T* Hall(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kPlugin) ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
		}
		RE::TESQuest*   Quest() { return Hall<RE::TESQuest>(kQuest); }
		RE::TESFaction* RollFaction() { return Hall<RE::TESFaction>(kRollFaction); }
		RE::FormID      Local(RE::FormID a_id) { return a_id & ((a_id >> 24) == 0xFE ? 0xFFF : 0xFFFFFF); }

		RE::Actor* AliasActor(std::uint32_t a_alias)
		{
			auto* q = Quest();
			if (!q) return nullptr;
			for (auto* al : q->aliases)
				if (al && al->aliasID == a_alias)
					if (auto* ra = skyrim_cast<RE::BGSRefAlias*>(al))
						if (auto* r = ra->GetReference()) return r->As<RE::Actor>();
			return nullptr;
		}

		// AGAdvRecruit's globals (the hall's scripts): vanilla's follower quest called as the game's own scripts call it
		template <class... Args>
		void Script(const char* a_fn, Args... a_args)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(std::move(a_args)...);
			vm->DispatchStaticCall("AGAdvRecruit", a_fn, args, cb);
			delete args;
		}

		// the line said after the fight (AG_QuestHelper.SayLine: ObjectReference.Say), as the challenge's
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

		const Record* RecordOf(RE::TESNPC* a_npc)
		{
			for (auto& r : g_records)
				if (r.npc == a_npc) return &r;
			return nullptr;
		}
		const Record* RecordById(RE::FormID a_local)
		{
			for (auto& r : g_records)
				if (Local(r.npc->GetFormID()) == a_local) return &r;
			return nullptr;
		}
		Entry* EntryOf(RE::Actor* a_actor)
		{
			const auto* rec = a_actor ? RecordOf(a_actor->GetActorBase()) : nullptr;
			if (!rec) return nullptr;
			const auto id = Local(rec->npc->GetFormID());
			for (auto& e : g_entries)
				if (e.record == id && !e.dead) return &e;
			return nullptr;
		}

		bool Has(RE::FormID a_kind)
		{
			return std::ranges::any_of(g_records, [&](const Record& r) { return r.kind == a_kind; });
		}

		// The vanilla kind an adventurer was made from: the record vanilla's leveled list picked (the brawler test in
		// Visitors::MakeAt reads the same), else its template chain, else the kind whose face and voice it has (a Storm, Fire or
		// Ice battlemage takes its face from its race's battlemage). 0 when none of the recruit records is of its kind.
		RE::FormID KindOf(RE::Actor* a_actor)
		{
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			if (!base) return 0;
			if (const auto* lc = a_actor->extraList.GetByType<RE::ExtraLeveledCreature>(); lc && lc->templateBase && Has(lc->templateBase->GetFormID()))
				return lc->templateBase->GetFormID();
			RE::TESForm* f = base;
			for (int i = 0; f && i < 8; ++i) {
				if (Has(f->GetFormID())) return f->GetFormID();
				auto* npc = f->As<RE::TESNPC>();
				f = npc ? npc->baseTemplateForm : nullptr;
			}
			auto* face = base->GetRootFaceNPC();
			auto* voice = base->GetVoiceType();
			for (auto& r : g_records) {
				auto* kind = RE::TESForm::LookupByID<RE::TESNPC>(r.kind);
				if (face && r.face == face && kind && kind->GetVoiceType() == voice) return r.kind;
			}
			return 0;
		}

		// a recruit record of that kind nobody has: none in use, or one whose recruit died and whose body is gone from sight
		// (its reference deleted, and the record free for another)
		const Record* FreeRecord(RE::FormID a_kind)
		{
			for (auto& r : g_records) {
				if (r.kind != a_kind) continue;
				const auto id = Local(r.npc->GetFormID());
				const auto e = std::ranges::find_if(g_entries, [&](const Entry& x) { return x.record == id; });
				if (e == g_entries.end()) return &r;
				if (!e->dead) continue;
				auto* a = AliasActor(r.alias);
				if (a && a->Is3DLoaded()) continue;
				if (a) {
					Visitors::Discard(a);
					// (queued: emptied only while it still holds this one, as the next recruit may be put in it first)
					Script("Clear", static_cast<RE::TESQuest*>(Quest()), static_cast<std::int32_t>(r.alias), a);
				}
				g_entries.erase(e);
				return &r;
			}
			return nullptr;
		}

		// their Guild rank: AG's wanderer faction (Guild keeps it at their rank), else from their level
		int AdvRank(RE::Actor* a_actor)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* wanderer = dh ? dh->LookupForm<RE::TESFaction>(0xC80, "AdventurersGuild.esp") : nullptr;
			const int r = wanderer ? a_actor->GetFactionRank(wanderer, false) : -1;
			return r >= 0 ? r : FromLevel(a_actor->GetLevel());
		}

		int FeeFor(int a_rank)
		{
			const auto i = static_cast<std::size_t>(std::clamp(a_rank, 0, kRankCount - 1));
			if (i < g_cfg.fee.size() && g_cfg.fee[i] >= 0) return g_cfg.fee[i];
			auto* hireling = RE::TESForm::LookupByID<RE::TESGlobal>(kHirelingGold);
			return hireling ? static_cast<int>(hireling->value) : 0;
		}
		int FeeOf(RE::Actor* a_actor)
		{
			if (const auto* e = EntryOf(a_actor)) return FeeFor(e->rank);
			// one leaving their party for the player asks twice their fee
			auto* roll = RollFaction();
			const int mult = roll && a_actor->GetFactionRank(roll, false) == kLeaves ? 2 : 1;
			return FeeFor(AdvRank(a_actor)) * mult;
		}

		// the player's follower place free, as vanilla's recruit lines test it (a follower framework keeps it 0 while it has
		// room); the joining answers wait for it, and so does joining itself (vanilla's SetFollower over a follower would
		// leave the first one following outside the follower quest)
		bool SlotFree()
		{
			auto* g = RE::TESForm::LookupByID<RE::TESGlobal>(kFollowerCount);
			return !g || g->value < 1.0f;
		}

		// the party they are in, its leader first: their hall visit's, their road group's, or (handed over before the road
		// records a group, and out of the hall's list) a party in trouble's or a tag-along's; empty or one alone when none.
		// So a rescued party, or a tag-along's past the job's end, is asked by a party's rules, as anyone met on the road
		std::vector<RE::Actor*> PartyOf(RE::Actor* a_actor)
		{
			std::vector<RE::Actor*> g;
			for (auto* of : { &Visitors::GroupOf, &Roads::GroupOf, &Rescue::PartyOf, &TagAlong::JobPartyOf })
				if (g = of(a_actor); g.size() > 1) return g;
			return {};
		}

		// in a party: a random party's member by its record (Visitors::PartyOf), kept until they leave it themselves (a party of
		// one when the rest died), whoever of it has gone out of the hall or from sight first; else by those with them (PartyOf)
		bool Lone(RE::Actor* a_actor) { return Visitors::PartyOf(a_actor).name.empty() && PartyOf(a_actor).size() <= 1; }

		// the leader of the party they are in: a named party's, a random party's by its record, or first in their party (PartyOf)
		bool Leads(RE::Actor* a_actor)
		{
			if (NamedParties::IsNamed(a_actor)) return NamedParties::IsLeader(a_actor);
			if (const auto p = Visitors::PartyOf(a_actor); !p.name.empty()) return p.leads;
			const auto g = PartyOf(a_actor);
			return g.size() > 1 && g.front() == a_actor;
		}

		bool Chance(float a_percent) { return std::uniform_real_distribution<float>(0.0f, 100.0f)(g_rng) < a_percent; }

		// the odds they agree: by their Guild rank against the player's (a_half: half of it), and the player's Speech now
		float Speech()
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			return pc ? pc->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech) : 0.0f;
		}
		float Odds(RE::Actor* a_actor, bool a_half)
		{
			const int   diff = AdvRank(a_actor) - Guild::Rank();
			const float base = diff < 0 ? kOdds[0] : diff == 0 ? kOdds[1] : diff == 1 ? kOdds[2] : kOdds[3];
			return (a_half ? base * 0.5f : base) + kSpeechBonus * std::floor(std::max(0.0f, Speech()) / kSpeechStep) + (HasGoodwill(a_actor) ? kGoodwill : 0.0f);
		}
		std::string OddsNote(RE::Actor* a_actor, bool a_half)
		{
			return fmt::format("rank {} against the player's {}, Speech {:.0f}{}: {:.1f}%", AdvRank(a_actor), Guild::Rank(), Speech(),
				HasGoodwill(a_actor) ? fmt::format(", goodwill +{:.0f}", kGoodwill) : std::string(), Odds(a_actor, a_half));
		}

		// rolled once: Friendly and Coin-minded by the odds; an Arrogant one wants a fight first if fight-minded (the challenge's
		// own roll, Challenge::FightMinded), else refuses
		int RollFor(RE::Actor* a_actor, int a_temper)
		{
			if (g_forced >= 0) {
				const int f = std::exchange(g_forced, -1);
				return a_temper == 2 ? (f ? kFightFirst : kRefuses) : (f ? kAgrees : kRefuses);
			}
			if (a_temper == 2) return Challenge::FightMinded(a_actor) ? kFightFirst : kRefuses;
			return Chance(Odds(a_actor, false)) ? kAgrees : kRefuses;
		}

		// a party's member, rolled once: the leader always refuses; an Arrogant one or a Brute never leaves their party; a
		// Friendly or Coin-minded one leaves it for the player at half a lone one's odds, while a recruit record of their kind
		// is free
		int RollInParty(RE::Actor* a_actor, int a_temper)
		{
			if (Leads(a_actor)) return kLeads;
			if (a_temper == 2 || a_temper == 3) return kInParty;
			const auto kind = KindOf(a_actor);
			if (!kind || !FreeRecord(kind)) return kInParty;
			if (g_forced >= 0) return std::exchange(g_forced, -1) ? kLeaves : kInParty;
			return Chance(Odds(a_actor, true)) ? kLeaves : kInParty;
		}

		// A name: the one a naming mod has given the adventurer (anything but the base's own "Adventurer"), else one drawn from
		// AG's lists for their race and sex, never a given name used before in this save
		std::string KeptName(RE::Actor* a_actor)
		{
			const char* shown = a_actor->GetDisplayFullName();
			if (!shown || !*shown) return {};
			std::string s = shown;
			// a named party's member: the name on their record is their own (NamedParties gave it to the record)
			if (NamedParties::IsNamed(a_actor)) return s;
			auto* visitor = Hall<RE::TESNPC>(kVisitorBase);
			auto* base = a_actor->GetActorBase();
			const char* plain = visitor ? visitor->GetFullName() : nullptr;
			if ((plain && s == plain) || (base && base->GetFullName() && s == base->GetFullName())) return {};
			return s;
		}

		std::string Pick(const std::vector<std::string>& a_list, bool a_unused)
		{
			std::vector<const std::string*> pool;
			for (auto& n : a_list)
				if (!a_unused || !g_used.contains(n)) pool.push_back(&n);
			if (pool.empty()) return {};
			return *pool[std::uniform_int_distribution<std::size_t>(0, pool.size() - 1)(g_rng)];
		}

		std::string DrawName(RE::Actor* a_actor)
		{
			auto* npc = a_actor->GetActorBase();
			auto* race = a_actor->GetRace();
			const auto it = race ? g_names.find(race->GetFormID()) : g_names.end();
			if (!npc || it == g_names.end()) return {};
			const bool female = npc->IsFemale();
			const auto& list = female ? it->second.women : it->second.men;
			auto given = Pick(list, true);
			if (given.empty()) {
				given = Pick(list, false);
				if (!given.empty()) SKSE::log::warn("Recruit: every name of the list for {:06X} ({}) given in this save; {} again", race->GetFormID(), female ? "women" : "men", given);
			}
			if (given.empty()) return {};
			g_used.insert(given);
			std::string full = given;
			if (!it->second.family.empty()) full += " " + Pick(it->second.family, false);
			const auto& prefix = female ? it->second.prefixWomen : it->second.prefixMen;
			if (!prefix.empty() && Chance(g_cfg.orcParentNamePercent))
				if (const auto parent = Pick(it->second.men, false); !parent.empty() && parent != given) full += " " + prefix + parent;
			return full;
		}

		void LoadNames()
		{
			g_names.clear();
			try {
				std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/recruit_names.json");
				if (!f) {
					SKSE::log::warn("Recruit: no recruit_names.json: a recruit no naming mod has named keeps \"Adventurer\"");
					return;
				}
				const auto j = nlohmann::json::parse(f, nullptr, true, true);
				for (auto& [key, v] : j.value("races", nlohmann::json::object()).items()) {
					const auto id = static_cast<RE::FormID>(std::stoul(v.value("race", std::string("0")), nullptr, 16));
					Names n;
					n.men = v.value("men", std::vector<std::string>{});
					n.women = v.value("women", std::vector<std::string>{});
					n.family = v.value("family", std::vector<std::string>{});
					if (v.contains("parentPrefix")) {
						n.prefixMen = v.at("parentPrefix").value("men", std::string());
						n.prefixWomen = v.at("parentPrefix").value("women", std::string());
					}
					g_names[id] = std::move(n);
				}
				SKSE::log::info("Recruit: names for {} races", g_names.size());
			} catch (const std::exception& e) {
				SKSE::log::error("Recruit: recruit_names.json: {}", e.what());
			}
		}

		// the four adventurer voices with no vanilla follower lines joined to the follower voice lists their recorded lines
		// were picked by: into the lists' own forms, as GuildHall::JoinVoiceLists does (a script-added form is replaced by a
		// save's change record of the list)
		// a mod that already gives this voice its own recruit lines (Relationship Dialogue Overhaul gives FemaleCommoner its own
		// "Follow me. I need your help." and the rest of a follower's talk): an INFO not of AG's testing GetIsVoiceType == this very
		// voice and GetInFaction PotentialFollowerFaction == 1. Joined to vanilla's list as well, the voice would be offered
		// vanilla's recruit choice beside theirs (2026-12-02, two "Follow me. I need your help." in a test with RDO installed)
		const RE::TESFile* OwnRecruitLines(RE::FormID a_voice)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!dh) return nullptr;
			using F = RE::FUNCTION_DATA::FunctionID;
			using Op = RE::CONDITION_ITEM_DATA::OpCode;
			for (auto* t : dh->GetFormArray<RE::TESTopic>()) {
				if (!t || !t->topicInfos) continue;
				for (std::uint32_t k = 0; k < t->numTopicInfos; ++k) {
					auto* info = t->topicInfos[k];
					const auto* file = info ? info->GetFile(0) : nullptr;
					if (!file || file->GetFilename() == kPlugin || file->GetFilename() == "AdventurersGuild.esp") continue;
					bool voice = false, potential = false;
					for (auto* c = info->objConditions.head; c; c = c->next) {
						const auto& d = c->data;
						if (d.flags.global || d.flags.opCode != Op::kEqualTo || d.comparisonValue.f != 1.0f) continue;
						const auto* form = static_cast<const RE::TESForm*>(d.functionData.params[0]);
						if (!form) continue;
						const auto fn = d.functionData.function.get();
						if (fn == F::kGetIsVoiceType && form->GetFormID() == a_voice) voice = true;
						else if (fn == F::kGetInFaction && form->GetFormID() == kPotentialFollower) potential = true;
					}
					if (voice && potential) return file;
				}
			}
			return nullptr;
		}

		// that mod's lines for the voice in each of vanilla's other follower choices (follow, wait, trade, favor, dismissal): an
		// INFO not of AG's in that topic testing GetIsVoiceType == the voice. RDO covers all of them for FemaleCommoner,
		// MaleCommoner and FemaleElfHaughty, but not "Follow me." after a wait for MaleCondescending, MaleSoldier or
		// MaleElfHaughty: left out of vanilla's list, a recruit of such a voice told to wait could never be asked to follow again
		std::string MissingFollowerTopics(RE::FormID a_voice)
		{
			using F = RE::FUNCTION_DATA::FunctionID;
			constexpr std::pair<RE::FormID, const char*> topics[] = { { 0x075083, "follow" }, { 0x075084, "wait" }, { 0x060020, "trade" },
				{ 0x026E0E, "favor" }, { 0x05C80C, "dismissal" } };
			std::string missing;
			for (const auto& [id, name] : topics) {
				auto* t = RE::TESForm::LookupByID<RE::TESTopic>(id);
				bool  covered = false;
				for (std::uint32_t k = 0; t && t->topicInfos && k < t->numTopicInfos && !covered; ++k) {
					auto*       info = t->topicInfos[k];
					const auto* file = info ? info->GetFile(0) : nullptr;
					if (!file || file->GetFilename() == kPlugin || file->GetFilename() == "AdventurersGuild.esp") continue;
					for (auto* c = info->objConditions.head; c && !covered; c = c->next) {
						const auto* form = static_cast<const RE::TESForm*>(c->data.functionData.params[0]);
						covered = c->data.functionData.function.get() == F::kGetIsVoiceType && form && form->GetFormID() == a_voice;
					}
				}
				if (!covered) missing += fmt::format("{}{}", missing.empty() ? "" : ", ", name);
			}
			return missing;
		}

		void JoinVoiceLists()
		{
			const std::pair<RE::FormID, RE::FormID> joins[] = { { kVoicesNeutral, kFemaleCommoner }, { kVoicesNeutral, kMaleCommoner },
				{ kVoicesNeutral, kMaleCondescending }, { kVoicesRough, kMaleSoldier }, { kVoicesNeutral, kFemaleElfHaughty }, { kVoicesNeutral, kMaleElfHaughty } };
			int         joined = 0;
			std::string own;   // the voices another mod gives lines of its own (one line for all, below)
			for (const auto& [list, voice] : joins) {
				auto* l = RE::TESForm::LookupByID<RE::BGSListForm>(list);
				auto* v = RE::TESForm::LookupByID(voice);
				if (!l || !v) {
					SKSE::log::warn("Recruit: voice list {:06X} or voice {:06X} not found", list, voice);
					continue;
				}
				if (const auto* file = OwnRecruitLines(voice)) {
					if (const auto missing = MissingFollowerTopics(voice); missing.empty()) {
						own += fmt::format("{}{:06X} not joined ({})", own.empty() ? "" : "; ", voice, file->GetFilename());
						continue;
					} else
						own += fmt::format("{}{:06X} joined although {} has its recruit lines (none for {})", own.empty() ? "" : "; ", voice, file->GetFilename(), missing);
				}
				if (!l->HasForm(v)) {
					l->forms.push_back(v);
					++joined;
				}
			}
			SKSE::log::info("Recruit: {} adventurer voice(s) joined to vanilla's follower voice lists{}{}", joined, own.empty() ? "" : "; voices with another mod's lines: ", own);
		}

		// AG's recruits' answers to "It's time for us to part ways." (npcgen's ten, 0xA5C0-0xA5C9 in the hall's plugin) first in
		// vanilla's dismissal topic (DialogueFollowerDismissTopic), whatever the load order and other mods' answers there: the
		// first answer whose conditions pass is the one said, and with Relationship Dialogue Overhaul installed its or vanilla's came
		// first (2026-12-02, Lu'ah dismissed with no word of the Guild Hall). At load, before any talk; the log gives the
		// topic's order before and after
		constexpr RE::FormID kDismissTopic = 0x05C80C, kDismissFirst = 0xA5C0;
		constexpr std::uint32_t kDismissCount = 10;
		void DismissalFirst()
		{
			auto* topic = RE::TESForm::LookupByID<RE::TESTopic>(kDismissTopic);
			if (!topic || !topic->topicInfos || topic->numTopicInfos == 0) return;
			std::vector<RE::TESTopicInfo*> ours;
			for (RE::FormID id = kDismissFirst; id < kDismissFirst + kDismissCount; ++id)
				if (auto* i = Hall<RE::TESTopicInfo>(id)) ours.push_back(i);
			if (ours.empty()) {
				SKSE::log::info("Recruit: no dismissal answers of AG's in vanilla's dismissal topic (not built)");
				return;
			}
			auto* b = topic->topicInfos;
			auto* e = b + topic->numTopicInfos;
			auto  isOurs = [&](RE::TESTopicInfo* i) { return std::ranges::find(ours, i) != ours.end(); };
			auto  head = [&]() {
				std::string s;
				for (std::uint32_t k = 0; k < std::min<std::uint32_t>(topic->numTopicInfos, 4); ++k) {
					const auto* f = b[k] ? b[k]->GetFile(0) : nullptr;
					s += fmt::format("{}{:08X} ({})", k ? ", " : "", b[k] ? b[k]->GetFormID() : 0u, f ? f->GetFilename() : "?");
				}
				return s;
			};
			const auto firstOurs = std::find_if(b, e, isOurs) - b;
			const auto before = head();
			std::stable_partition(b, e, isOurs);
			// (the order in full only when ours were not first already: another mod's answers ahead of them)
			if (firstOurs == 0) SKSE::log::info("Recruit: the dismissal topic's {} answers: AG's {} first", topic->numTopicInfos, ours.size());
			else SKSE::log::info("Recruit: the dismissal topic's {} answers: AG's {} were from place {}, now first. Before: {}...", topic->numTopicInfos, ours.size(),
				firstOurs, before);
		}

		// The recruit given the adventurer's own gear (2026-12-04: recruits came out in other clothes). The recruit
		// record takes its kind's gear (npcgen: templated for Inventory), rolled again for the reference put in the adventurer's
		// place; so the record's outfit is AG's bare one (Actor::SetDefaultOutfit, as Papyrus SetOutfit: the old outfit's items
		// taken away, the change kept in the save), the kind's rolled armour, weapons and ammunition taken away, and the
		// adventurer's own given: the armour and ammunition they wore worn, the weapons in the hands they held them
		bool IsGear(const RE::TESBoundObject& a_o) { return a_o.IsArmor() || a_o.IsWeapon() || a_o.IsAmmo(); }

		struct Gear
		{
			std::vector<std::pair<RE::TESBoundObject*, std::int32_t>> items;
			std::vector<RE::TESBoundObject*> worn;   // armour and ammunition
			RE::TESBoundObject*              right = nullptr;
			RE::TESBoundObject*              left = nullptr;
		};

		bool OneHanded(RE::TESBoundObject* a_o)
		{
			const auto* w = a_o ? a_o->As<RE::TESObjectWEAP>() : nullptr;
			if (!w) return false;
			using T = RE::WEAPON_TYPE;
			const auto t = w->GetWeaponType();
			return t == T::kOneHandSword || t == T::kOneHandDagger || t == T::kOneHandAxe || t == T::kOneHandMace || t == T::kStaff;
		}

		Gear GearOf(RE::Actor* a_actor)
		{
			Gear g;
			for (auto& [obj, data] : a_actor->GetInventory([](RE::TESBoundObject& a_o) { return IsGear(a_o); })) {
				if (!obj || data.first <= 0) continue;
				g.items.emplace_back(obj, data.first);
				if (!obj->IsWeapon() && data.second && data.second->IsWorn()) g.worn.push_back(obj);
			}
			auto weapon = [](RE::TESForm* a_f) { return a_f && a_f->IsWeapon() ? a_f->As<RE::TESBoundObject>() : nullptr; };
			g.right = weapon(a_actor->GetEquippedObject(false));
			g.left = weapon(a_actor->GetEquippedObject(true));
			if (!OneHanded(g.left)) g.left = nullptr;   // (a two-handed one is the right hand's)
			return g;
		}

		bool Worn(RE::Actor* a_actor, RE::TESBoundObject* a_obj)
		{
			for (auto& [obj, data] : a_actor->GetInventory([a_obj](RE::TESBoundObject& a_o) { return &a_o == a_obj; }))
				if (data.second && data.second->IsWorn()) return true;
			return false;
		}

		// the hand's equip slot (vanilla's default objects; GetObject is also a Windows macro)
#pragma push_macro("GetObject")
#undef GetObject
		const RE::BGSEquipSlot* HandSlot(bool a_left)
		{
			auto* dom = RE::BGSDefaultObjectManager::GetSingleton();
			return dom ? dom->GetObject<RE::BGSEquipSlot>(a_left ? RE::DEFAULT_OBJECT::kLeftHandEquip : RE::DEFAULT_OBJECT::kRightHandEquip) : nullptr;
		}
#pragma pop_macro("GetObject")

		// what of the gear is not on yet, put on (queued: the engine puts it on once the 3D is there); how many were not
		int Dress(RE::Actor* a_actor, const Gear& a_gear)
		{
			auto* em = RE::ActorEquipManager::GetSingleton();
			if (!em) return 0;
			int off = 0;
			for (auto* o : a_gear.worn)
				if (!Worn(a_actor, o)) {
					em->EquipObject(a_actor, o, nullptr, 1, nullptr, true, false, false, false);
					++off;
				}
			// a one-handed weapon into the hand it was in; a two-handed one (a bow, a greatsword) with its own slot (both hands)
			auto hand = [&](RE::TESBoundObject* a_o, bool a_left) {
				if (!a_o || a_actor->GetEquippedObject(a_left) == a_o || (a_left && !OneHanded(a_o))) return;
				em->EquipObject(a_actor, a_o, nullptr, 1, OneHanded(a_o) ? HandSlot(a_left) : nullptr, true, false, false, false);
				++off;
			};
			hand(a_gear.right, false);
			hand(a_gear.left, true);
			return off;
		}

		// "" when done, else what is missing
		std::string KeepGear(RE::Actor* a_from, RE::Actor* a_to)
		{
			auto* bare = Hall<RE::BGSOutfit>(kBareOutfit);
			if (!bare) return "no bare outfit (the hall's plugin is older)";
			const auto gear = GearOf(a_from);
			a_to->InitInventoryIfRequired();
			a_to->SetDefaultOutfit(bare, false);
			int removed = 0;
			for (auto& [obj, data] : a_to->GetInventory([](RE::TESBoundObject& a_o) { return IsGear(a_o); }))
				if (obj && data.first > 0) {
					a_to->RemoveItem(obj, data.first, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
					removed += data.first;
				}
			for (const auto& [obj, n] : gear.items) a_to->AddObjectToContainer(obj, nullptr, n, nullptr);
			Dress(a_to, gear);
			// on again until all of it is on (once the 3D is there), or kDressTries looks
			std::thread([h = a_to->GetHandle(), gear] {
				for (int i = 0; i < kDressTries; ++i) {
					std::this_thread::sleep_for(std::chrono::milliseconds(kDressMs));
					auto done = std::make_shared<std::atomic_bool>(false);
					SKSE::GetTaskInterface()->AddTask([h, gear, done, i] {
						auto a = h.get();
						if (!a || a->IsDead()) return done->store(true);
						if (!a->Is3DLoaded()) return;
						if (const int off = Dress(a.get(), gear); off == 0) done->store(true);
						else if (i == kDressTries - 1) SKSE::log::warn("Recruit: {:08X}: {} of the adventurer's gear still not on after {} ms", a->GetFormID(), off, kDressTries * kDressMs);
					});
					std::this_thread::sleep_for(std::chrono::milliseconds(50));
					if (done->load()) return;
				}
			}).detach();
			SKSE::log::info("Recruit: {:08X} given {:08X}'s gear: {} item(s), {} worn, weapons {:08X} / {:08X}; {} of its kind's taken away", a_to->GetFormID(), a_from->GetFormID(),
				gear.items.size(), gear.worn.size(), gear.right ? gear.right->GetFormID() : 0u, gear.left ? gear.left->GetFormID() : 0u, removed);
			return "";
		}

		// why a_old cannot be swapped for a recruit ("" when they can)
		std::string CannotSwap(RE::Actor* a_old)
		{
			if (!a_old || a_old->IsDead() || a_old->IsDeleted() || a_old->IsDisabled() || !Quest()) return "no adventurer, or no recruiting records";
			// (the swap would take away the reference another mod holds)
			if (Visitors::WithPlayer(a_old, false) != Visitors::With::kNo) return fmt::format("{:08X} is with the player through another mod", a_old->GetFormID());
			const auto kind = KindOf(a_old);
			if (!kind) return fmt::format("{:08X}: no recruit record of its kind", a_old->GetFormID());
			if (!FreeRecord(kind)) return fmt::format("{:08X}: every recruit record of its kind {:08X} is in use", a_old->GetFormID(), kind);
			return "";
		}

		// the answer to put back when a join fails: kBeaten (the "beat me first" fight won) has no answer to "Want to join me?"
		// and is never rolled again, so a beaten one whose join fails wants the fight again, as before it (a record of their
		// kind free), else refuses as anyone does with every record in use. Any other answer stands. g_lock held
		int AnswerAfterFailedJoin(RE::Actor* a_actor, int a_rank)
		{
			if (a_rank != kBeaten) return a_rank;
			const auto kind = KindOf(a_actor);
			return kind && FreeRecord(kind) ? kFightFirst : kRefuses;
		}

		// The swap: one of AG's recruit records of the adventurer's kind put where they stand, with their level, name and
		// temperament, held in its alias, and made a follower (AGAdvRecruit.Join: vanilla's DialogueFollower.SetFollower);
		// the random adventurer taken away. "" when done, else why not. a_dismissed: one another mod had with the player and
		// has dismissed (WatchOthers): the recruit is placed as dismissed (vanilla's dismissal steps, AGAdvRecruit.Release),
		// and from then on Watch runs them as any dismissed recruit (to the Guild Hall)
		std::string SwapNow(RE::Actor* a_old, bool a_paid, std::string_view a_why, bool a_dismissed = false)
		{
			if (auto why = CannotSwap(a_old); !why.empty()) return why;
			auto*       quest = Quest();
			auto*       roll = RollFaction();
			auto*       temperFaction = Hall<RE::TESFaction>(kTemperFaction);
			const auto* rec = FreeRecord(KindOf(a_old));
			std::string name = KeptName(a_old);
			const bool  kept = !name.empty();
			if (kept) g_used.insert(name);
			else name = DrawName(a_old);
			const int level = std::max<int>(1, a_old->GetLevel());
			const int temper = Visitors::Temper(a_old);
			const int rank = AdvRank(a_old);
			auto*     npc = rec->npc;
			npc->actorData.level = static_cast<std::uint16_t>(level);
			npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kPCLevelMult);
			if (!name.empty()) npc->fullName = name;
			npc->AddChange(RE::TESNPC::ChangeFlags::kBaseData | RE::TESNPC::ChangeFlags::kFullName);
			auto  placed = a_old->PlaceObjectAtMe(npc, true);
			auto* a = placed ? placed->As<RE::Actor>() : nullptr;
			if (!a) return "the recruit record was not placed";
			a->SetAngle(a_old->GetAngle());
			if (const auto why = KeepGear(a_old, a); !why.empty()) SKSE::log::warn("Recruit: {:08X} keeps its kind's gear: {}", a->GetFormID(), why);
			if (temperFaction && temper >= 0) a->AddToFaction(temperFaction, static_cast<std::int8_t>(temper));
			if (roll) {
				a->AddToFaction(roll, kAnswered);
				a_old->AddToFaction(roll, kAnswered);
			}
			quest->ForceRefIntoAlias(rec->alias, a);
			if (quest->GetAliasedRef(rec->alias).get().get() != a)   // (the engine's call returns nothing: read back)
				SKSE::log::warn("Recruit: {:08X} not in alias {} of {:08X} after ForceRefIntoAlias (the quest {}running)", a->GetFormID(), rec->alias, quest->GetFormID(),
					quest->IsRunning() ? "" : "not ");
			// a named party's member who left it for the player: out of the party (its place filled later, as a death's)
			// and taken away as any adventurer
			if (NamedParties::IsNamed(a_old)) NamedParties::Leave(a_old);
			MemberCards::Transfer(a_old, a);
			BioSeeds::Carry(a_old, a);   // the same past
			Visitors::QuitParty(a_old);   // (left it themselves: one who led it hands the lead on)
			Visitors::Forget(a_old);
			Roads::Forget(a_old);
			Visitors::UnmakeReplaced(a_old);
			Entry e;
			e.record = Local(npc->GetFormID());
			e.name = name;
			e.temper = temper;
			e.level = level;
			e.rank = rank;
			e.paid = a_paid;
			e.joined = Clock::now();
			if (a_dismissed) {
				e.with = false;
				e.dismissedDay = Guild::Day();
			}
			g_entries.push_back(e);
			if (a_dismissed) {
				Script("Release", a);
				a->EvaluatePackage(true, false);
			} else
				Script("Join", a, a_paid);
			Note(fmt::format("{:08X} {} {} ({:08X}, record {:08X}, alias {}): level {}, rank {}, temperament {}, {}{} ({})", a_old->GetFormID(),
				a_dismissed ? "is now the dismissed recruit" : "joins the player as", name.empty() ? "an unnamed adventurer" : name, a->GetFormID(), npc->GetFormID(),
				rec->alias, level, rank, temper, a_paid ? "paid" : "free", kept ? ", the name it had" : "", a_why));
			return "";
		}

		// the swap now, or (a_old cannot be taken away safely yet: Visitors::WaitsOn) on the waiting list, done on a later
		// beat (Beat). "" when done or waiting, else why not
		std::string Swap(RE::Actor* a_old, bool a_paid, std::string_view a_why)
		{
			if (auto why = CannotSwap(a_old); !why.empty()) return why;
			const auto h = a_old->GetHandle();
			if (std::ranges::any_of(g_waiting, [&](const Waiting& w) { return w.who == h; })) return "";
			if (Visitors::WaitsOn(a_old).empty()) return SwapNow(a_old, a_paid, a_why);
			auto*     roll = RollFaction();
			const int rank = roll ? a_old->GetFactionRank(roll, false) : -1;
			if (roll) a_old->AddToFaction(roll, kAnswered);
			g_waiting.push_back({ h, a_paid, std::string(a_why), Clock::now(), false, rank });
			return "";
		}

		// each beat: a waiting swap done once nothing holds the adventurer, its wait logged once if long; given up (their
		// answer put back, as a swap that fails at once leaves it) if they are gone, or the player's follower place was taken
		void SwapWaiting()
		{
			std::erase_if(g_waiting, [](Waiting& w) {
				auto       a = w.who.get();
				const auto giveUp = [&](std::string_view a_reason) {
					Note(fmt::format("{:08X} not joined: {}", a ? a->GetFormID() : 0u, a_reason));
					if (a) {
						if (auto* roll = RollFaction(); roll && w.rank >= 0) a->AddToFaction(roll, static_cast<std::int8_t>(AnswerAfterFailedJoin(a.get(), w.rank)));
						else if (roll) a->RemoveFromFaction(roll);
						Visitors::Unhold(a.get());
					}
					return true;
				};
				if (!a || a->IsDead() || a->IsDeleted() || a->IsDisabled()) return giveUp("gone before the swap");
				if (!SlotFree()) return giveUp("the player's follower place is taken");
				if (const auto on = Visitors::WaitsOn(a.get()); !on.empty()) {
					if (!w.warned && Secs(w.since) >= 120.0f) {
						w.warned = true;
						SKSE::log::warn("Recruit: {:08X} has waited {:.0f} s to join the player: {}", a->GetFormID(), Secs(w.since), on);
					}
					return false;
				}
				if (const auto why = SwapNow(a.get(), w.paid, w.why); !why.empty()) return giveUp(why);
				return true;
			});
		}

		// one already a recruit (a new hire after the free window): back in vanilla's follower faction and following again
		void Rehire(RE::Actor* a_actor, Entry& a_e, bool a_paid)
		{
			if (auto* potential = RE::TESForm::LookupByID<RE::TESFaction>(kPotentialFollower)) a_actor->AddToFaction(potential, 0);
			if (auto* roll = RollFaction()) a_actor->AddToFaction(roll, kAnswered);
			a_e.paid = a_paid;
			a_e.joined = Clock::now();
			Script("Join", a_actor, a_paid);
			Note(fmt::format("{} ({:08X}) hired again{}", a_e.name, a_actor->GetFormID(), a_paid ? " for the fee" : ""));
		}

		void Join(RE::Actor* a_actor, bool a_paid, std::string_view a_why)
		{
			if (!g_on) return Note(fmt::format("{:08X} not joined: recruitment is off (MCM)", a_actor->GetFormID()));
			if (!SlotFree()) return Note(fmt::format("{:08X} not joined: the player's follower place is taken", a_actor->GetFormID()));
			if (auto* e = EntryOf(a_actor)) return Rehire(a_actor, *e, a_paid);
			if (const auto why = Swap(a_actor, a_paid, a_why); !why.empty()) Note("not joined: " + why);
		}

		// lone random adventurers in reach rolled once (in the roll's faction from then on); a party's members marked "in a
		// party" (they refuse to leave it; one in no party any more is rolled again as a lone one); a lone Brute who does not
		// want the fight marked as refusing, the tag-along's as never asked. None is rolled while the player is not registered (the ask waits for it). One won
		// over (WonOver) is never rolled: "agrees" while a recruit record of their kind is free (their answer is the won-over
		// yes, npcgen), else "answered" (the ask does not show) until one is. Every visitor in reach is kept in the in-party
		// faction while they are in a party, out of it when not (their party greeting, npcgen)
		void RollNew()
		{
			auto* roll = RollFaction();
			auto* pl = RE::ProcessLists::GetSingleton();
			auto* won = Hall<RE::TESFaction>(kWonOverFaction);
			auto* inParty = Hall<RE::TESFaction>(kInPartyFaction);
			if (!roll || !pl) return;
			const bool registered = Guild::Rank() >= 0;
			for (auto& h : pl->highActorHandles) {
				auto a = h.get();
				// (one taken away, disabled until it is deleted, is no longer asked)
				if (!a || a->IsDead() || a->IsDisabled() || !Visitors::IsVisitor(a.get())) continue;
				// (one whose swap waits keeps "answered": the ask not shown again)
				if (std::ranges::any_of(g_waiting, [&](const Waiting& w) { return w.who == h; })) continue;
				const bool lone = Lone(a.get()) && !NamedParties::IsNamed(a.get());   // (a named party's member is always in their party)
				// held outside by a challenge (Visitors::Hold), the hall's visit no longer knows their party and they would read
				// as alone: they keep the party mark and answer they had until let go
				const bool held = Visitors::Held(a.get());
				if (inParty && !held) {
					const bool marked = a->GetFactionRank(inParty, false) >= 0;
					if (!lone && !marked) a->AddToFaction(inParty, 0);
					else if (lone && marked) a->RemoveFromFaction(inParty);
				}
				if (won && a->GetFactionRank(won, false) >= 0) {
					const int  now = a->GetFactionRank(roll, false);
					const auto kind = KindOf(a.get());
					// every record of their kind in use: no longer won over, they refuse as anyone does (the plain refusals)
					if (kind && now != kBeaten && !FreeRecord(kind)) {
						a->RemoveFromFaction(won);
						a->AddToFaction(roll, kRefuses);
						SKSE::log::info("Recruit: {:08X} won over, but every recruit record of their kind is in use: refuses", a->GetFormID());
						continue;
					}
					const int want = kind ? kAgrees : kAnswered;
					if (now != kBeaten && now != want) a->AddToFaction(roll, static_cast<std::int8_t>(want));
					continue;
				}
				if (!registered) continue;
				if (held) continue;
				const int  now = a->GetFactionRank(roll, false);
				const bool partyRoll = now == kInParty || now == kLeads || now == kLeaves;
				// a member who has become their party's leader (the lead passed on a death) answers as its leader now
				if ((partyRoll || now == kPending) && !lone && now != kLeads && Leads(a.get())) {
					a->AddToFaction(roll, kLeads);
					SKSE::log::info("Recruit: {:08X} now leads their party: refuses as its leader", a->GetFormID());
					continue;
				}
				if (now >= 0 && !(partyRoll && lone)) continue;
				const int temper = Visitors::Temper(a.get());
				// a lone Brute: the challenge again if fight-minded (the challenge's own roll, Challenge::FightMinded), the fight
				// won rolled by BruteBeaten; else refuses (never without the fight)
				if (temper == 3 && lone && !TagAlong::OnJob(a.get())) {
					const bool forced = g_forced >= 0;
					const bool fight = forced ? std::exchange(g_forced, -1) != 0 : Challenge::FightMinded(a.get());
					a->AddToFaction(roll, static_cast<std::int8_t>(fight ? kFightFirst : kRefuses));
					SKSE::log::info("Recruit: {:08X} (a Brute) {}{}", a->GetFormID(), fight ? "answers with the challenge" : "refuses", forced ? " (DevBench)" : "");
					continue;
				}
				if (temper < 0 || TagAlong::OnJob(a.get())) {
					a->AddToFaction(roll, kAnswered);
					SKSE::log::info("Recruit: {:08X} never asked: {}", a->GetFormID(),
						temper < 0 ? "no temperament (a voice with none of our lines)" : "on a tag-along's job");
					continue;
				}
				if (!lone) {
					// the leader, an Arrogant one or a Brute, or one with no recruit record of their kind free: answered now; else
					// the odds at the first talk (Decide)
					const auto kind = KindOf(a.get());
					const bool odds = !Leads(a.get()) && temper != 2 && temper != 3 && kind && FreeRecord(kind);
					const int  r = odds ? kPending : RollInParty(a.get(), temper);
					a->AddToFaction(roll, static_cast<std::int8_t>(r));
					// (one left to the first talk says so then, with the odds: Decide)
					if (r == kPending) SKSE::log::debug("Recruit: {:08X} (temperament {}) is in a party: might leave it: rolled at the first talk", a->GetFormID(), temper);
					else SKSE::log::info("Recruit: {:08X} (temperament {}) is in a party: {}", a->GetFormID(), temper, r == kLeads ? "its leader, refuses" : "refuses to leave it");
					continue;
				}
				const auto kind = KindOf(a.get());
				if (!kind) {
					if (partyRoll) a->RemoveFromFaction(roll);   // (a party left: not that answer)
					static std::unordered_set<RE::FormID> said;   // (this branch runs on every beat: one line for each)
					if (said.insert(a->GetFormID()).second)
						SKSE::log::info("Recruit: {:08X} never asked: no recruit record of their kind (another mod's adventurer kind)", a->GetFormID());
					continue;
				}
				if (!FreeRecord(kind)) {   // every record of their kind in use: they refuse, as any refusal
					a->AddToFaction(roll, kRefuses);
					SKSE::log::info("Recruit: {:08X} (temperament {}): every recruit record of their kind in use: refuses", a->GetFormID(), temper);
					continue;
				}
				// an Arrogant one: the challenge's roll now; a Friendly or Coin-minded one: the odds at the first talk (Decide)
				const int r = temper == 2 ? RollFor(a.get(), temper) : kPending;
				a->AddToFaction(roll, static_cast<std::int8_t>(r));
				if (r == kPending) SKSE::log::debug("Recruit: {:08X} (temperament {}) rolled at the first talk", a->GetFormID(), temper);
				else SKSE::log::info("Recruit: {:08X} (temperament {}) {}", a->GetFormID(), temper, r == kFightFirst ? "a fight first" : "refuses");
			}
		}

		// the odds rolled as the player first talks to one (kPending, kBrutePending), with the player's Speech then; one with
		// no recruit record of their kind free waits (no answer shows) until one is. g_lock held
		void Decide(RE::Actor* a_actor, std::string_view a_when)
		{
			auto* roll = RollFaction();
			if (!a_actor || !roll || a_actor->IsDead() || a_actor->IsDisabled() || !Visitors::IsVisitor(a_actor) || Guild::Rank() < 0) return;
			const int now = a_actor->GetFactionRank(roll, false);
			// challenges off: an Arrogant one's "beat me first" (rolled while they were on) can be no fight, so they refuse, as
			// one who is not fight-minded does (an answer given stands)
			if (now == kFightFirst && !Challenge::On()) {
				a_actor->AddToFaction(roll, kRefuses);
				SKSE::log::info("Recruit: {:08X} wanted a fight first, but challenges are off (MCM): refuses ({})", a_actor->GetFormID(), a_when);
				return;
			}
			if (now != kPending && now != kBrutePending) return;
			// one on a tag-along's job (a roll left pending from before it set out): answered, as the beat's roll answers them
			if (TagAlong::OnJob(a_actor)) {
				a_actor->AddToFaction(roll, kAnswered);
				SKSE::log::info("Recruit: {:08X} is on a tag-along's job: answered ({})", a_actor->GetFormID(), a_when);
				return;
			}
			const auto kind = KindOf(a_actor);
			if (!kind) return;
			if (!FreeRecord(kind)) {   // every record of their kind in use: they refuse, as any refusal
				const bool lone = Lone(a_actor) && !NamedParties::IsNamed(a_actor) && !Visitors::Held(a_actor);
				a_actor->AddToFaction(roll, static_cast<std::int8_t>(now == kBrutePending ? kBruteNo : lone ? kRefuses : kInParty));
				SKSE::log::info("Recruit: {:08X}: every recruit record of their kind in use: refuses ({})", a_actor->GetFormID(), a_when);
				return;
			}
			const int  temper = Visitors::Temper(a_actor);
			// (one held outside by a challenge with a pending answer was in its party: Visitors no longer knows that party)
			const bool lone = Lone(a_actor) && !NamedParties::IsNamed(a_actor) && !Visitors::Held(a_actor);
			int        r;
			bool       half = true;
			if (now == kBrutePending) r = (g_forced >= 0 ? std::exchange(g_forced, -1) != 0 : Chance(Odds(a_actor, true))) ? kBruteYes : kBruteNo;
			else if (lone) {
				half = false;
				r = RollFor(a_actor, temper);
			} else r = RollInParty(a_actor, temper);
			a_actor->AddToFaction(roll, static_cast<std::int8_t>(r));
			SKSE::log::info("Recruit: {:08X} (temperament {}) rolled {}: {}; {}", a_actor->GetFormID(), temper, a_when, OddsNote(a_actor, half),
				r == kAgrees || r == kLeaves || r == kBruteYes ? "agrees" : r == kLeads ? "leads their party, refuses" : "refuses");
		}

		// Nether's Follower Framework active in the load order
		bool NffLoaded()
		{
			static const bool nff = [] {
				auto* dh = RE::TESDataHandler::GetSingleton();
				return dh && dh->LookupLoadedModByName("nwsFollowerFramework.esp");   // (active, not only in Data)
			}();
			return nff;
		}

		// in any alias of vanilla's follower quest (DialogueFollower: its Follower, and the aliases follower frameworks add)
		bool InFollowerQuest(RE::Actor* a_actor)
		{
			auto* dlg = RE::TESForm::LookupByID<RE::TESQuest>(kDialogueFollower);
			if (!dlg) return false;
			for (auto* alias : dlg->aliases)
				if (auto* ra = alias ? skyrim_cast<RE::BGSRefAlias*>(alias) : nullptr)
					if (ra->GetReference() == a_actor) return true;
			return false;
		}

		// the recruits: dismissed (no longer the player's teammate: their alias's package takes them to the Guild Hall), hired
		// again, or dead. A paid one dismissed more than a day ago is out of vanilla's follower faction (no free line) and
		// may be asked again as a new hire. One dismissed kStayDays ago and not hired again leaves for good (their dismissal
		// line says so): taken away the first time they are not loaded, so nobody sees them vanish, and their record is free
		// for another adventurer of their kind
		void Watch()
		{
			auto*       roll = RollFaction();
			auto*       potential = RE::TESForm::LookupByID<RE::TESFaction>(kPotentialFollower);
			const float today = Guild::Day();
			std::vector<RE::FormID> gone;
			for (auto& e : g_entries) {
				if (e.dead) continue;
				const auto* rec = RecordById(e.record);
				auto*       a = rec ? AliasActor(rec->alias) : nullptr;
				if (!a) continue;
				if (a->IsDead()) {
					e.dead = true;
					Note(fmt::format("{} ({:08X}) died", e.name, a->GetFormID()));
					continue;
				}
				const bool following = a->IsPlayerTeammate();
				// dismissed through SeverActions (its DismissFollower or FollowerLeaves on a follower another mod made): off its
				// roster, out of vanilla's follower quest, still the player's teammate. Vanilla's dismissal steps, then (the
				// teammate flag off on a later beat) the dismissal below. Not with Nether's Follower Framework: it leads them from
				// its own quest, SeverActions' sweeps may drop it from the roster while NFF still does, and NFF's own dismissal
				// turns the teammate flag off
				if (e.with && following && !NffLoaded()) {
					const bool roster = (Visitors::SeverBusy(a) & kSeverRoster) != 0;
					if (roster) e.sever = true;
					else if (e.sever && !InFollowerQuest(a)) {
						e.sever = false;
						Script("Release", a);
						Note(fmt::format("{} ({:08X}) dismissed through SeverActions (still the player's teammate): released", e.name, a->GetFormID()));
					}
				} else if (!e.with)
					e.sever = false;
				if (e.with && !following && Secs(e.joined) > kJoinSecs) {
					e.with = false;
					e.dismissedDay = today;
					a->EvaluatePackage(true, false);
					Note(fmt::format("{} ({:08X}) dismissed: to the Guild Hall", e.name, a->GetFormID()));
				} else if (!e.with && following) {
					e.with = true;
					e.dismissedDay = -1.0f;
					if (roll) a->AddToFaction(roll, kAnswered);
					Note(fmt::format("{} ({:08X}) follows the player again", e.name, a->GetFormID()));
				}
				if (!e.with && e.paid && e.dismissedDay >= 0.0f && today > e.dismissedDay + kRehireDays && potential && a->IsInFaction(potential)) {
					a->RemoveFromFaction(potential);
					if (roll) a->AddToFaction(roll, kAgrees);
					Note(fmt::format("{} ({:08X}): the free day is over; hired again only for the fee", e.name, a->GetFormID()));
				}
				if (!e.with && e.dismissedDay >= 0.0f && today > e.dismissedDay + kStayDays && !a->Is3DLoaded()) {
					Note(fmt::format("{} ({:08X}) waited {:.0f} days at the Guild Hall and left for good; record {:X} free", e.name, a->GetFormID(), kStayDays, e.record));
					Visitors::Discard(a);
					Script("Clear", static_cast<RE::TESQuest*>(Quest()), static_cast<std::int32_t>(rec->alias), a);
					gone.push_back(e.record);
				}
			}
			std::erase_if(g_entries, [&](const Entry& x) { return !x.dead && std::ranges::find(gone, x.record) != gone.end(); });
		}

		// far from the player (or not loaded) and not in their sight: taken away now, nobody sees them vanish
		bool OutOfSight(RE::Actor* a_actor)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (!pc) return false;
			const bool away = !a_actor->Is3DLoaded() || a_actor->GetWorldspace() != pc->GetWorldspace() || a_actor->GetPosition().GetDistance(pc->GetPosition()) > kGone;
			bool       los = false;
			const bool seen = a_actor->Is3DLoaded() && a_actor->GetPosition().GetDistance(pc->GetPosition()) < kSeen && pc->HasLineOfSight(a_actor, los);
			return away && !seen;
		}

		void TakeAwayDebugMade()
		{
			std::erase_if(g_debugMade, [&](const RE::ActorHandle& h) {
				auto a = h.get();
				if (!a || a->IsDeleted() || a->IsDisabled() || !Visitors::IsVisitor(a.get())) return true;
				if (!OutOfSight(a.get())) return false;
				Visitors::Unmake(a.get());
				return true;
			});
		}

		// each beat: the random adventurers another mod has with the player. A visitor in reach it has just taken up is let go
		// of at once (the hall's visit stops steering them, and "Want to join me?" no longer shows); each on the list is first
		// taken out of AG's other lists (the visit, their party, the road's group, a named party); one the other mod has let
		// go of becomes one of AG's recruits, dismissed (a companion), or is taken away once out of sight (one who walked
		// along). One SeverActions keeps at a home or on a schedule is SeverActions' for good. g_lock held
		void WatchOthers()
		{
			if (auto* pl = RE::ProcessLists::GetSingleton())
				for (auto& h : pl->highActorHandles)
					if (auto a = h.get(); a && Visitors::IsVisitor(a.get()))
						if (const auto w = Visitors::WithPlayer(a.get(), false); w != Visitors::With::kNo) Visitors::LetGo(a.get(), w);
			std::vector<Other> work;
			{
				std::lock_guard o(g_otherLock);
				work.swap(g_others);
			}
			auto* roll = RollFaction();
			std::erase_if(work, [&](Other& o) {
				auto a = o.who.get();
				if (!a || a->IsDeleted() || a->IsDisabled()) return true;
				if (a->IsDead()) {   // a body: lootable until it is far and unseen (Fallen.cpp)
					Fallen::Keep(a.get());
					return true;
				}
				if (o.fresh) {
					o.fresh = false;
					Visitors::Forget(a.get());
					Visitors::LeaveParty(a.get());
					Roads::Forget(a.get());
					// (a named party's leader stays its leader: their party takes them back once the other mod lets go)
					if (NamedParties::IsNamed(a.get()) && !NamedParties::IsLeader(a.get())) NamedParties::Leave(a.get());
					if (roll) a->AddToFaction(roll, kAnswered);
				}
				const auto w = Visitors::WithPlayer(a.get());
				if (w == Visitors::With::kCompanion) {
					if (!o.companion) Note(fmt::format("{:08X} is the player's companion through another mod now", o.id));
					o.companion = true;
					return false;
				}
				if (w == Visitors::With::kAlong) return false;
				// let go of. Still held by SeverActions otherwise (an arrest, a brawl, a captive, ...): waited out
				if (const auto busy = Visitors::SeverBusy(a.get()); busy & ~kSeverChild) {
					if (!(busy & kSeverSchedule)) return false;
					Note(fmt::format("{:08X}: SeverActions keeps them at a home or on a schedule: theirs for good", o.id));
					return true;
				}
				if (o.companion && NamedParties::IsLeader(a.get())) {
					Note(fmt::format("{:08X}, a named party's leader dismissed by another mod: back to their party", o.id));
					o.companion = false;
				}
				if (o.companion) {
					if (!Visitors::WaitsOn(a.get()).empty()) return false;
					const auto why = SwapNow(a.get(), false, "dismissed by another mod", true);
					if (why.empty()) return true;
					Note(fmt::format("{:08X}, dismissed by another mod, cannot become one of AG's recruits ({}): taken away once out of sight", o.id, why));
					o.companion = false;
				}
				if (!OutOfSight(a.get())) return false;
				Note(fmt::format("{:08X}, no longer with the player through another mod, taken away", o.id));
				Visitors::Unmake(a.get());
				return true;
			});
			std::lock_guard o(g_otherLock);
			for (auto& x : work)
				if (std::ranges::none_of(g_others, [&](const Other& y) { return y.id == x.id; })) g_others.push_back(x);
		}

		// with SkyrimNet or CHIM: the answers still to be rolled, of those within kTalkReach of the player, rolled now (Decide),
		// so the AI knows them before any talk. g_lock held
		void RollNear()
		{
			if (!AdvActions::AiPresent()) return;
			auto* roll = RollFaction();
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* pl = RE::ProcessLists::GetSingleton();
			if (!roll || !pc || !pl || Guild::Rank() < 0) return;
			for (auto& h : pl->highActorHandles) {
				auto a = h.get();
				if (!a || a->IsDead() || !Visitors::IsVisitor(a.get())) continue;
				const int now = a->GetFactionRank(roll, false);
				if ((now == kPending || now == kBrutePending) && a->GetPosition().GetDistance(pc->GetPosition()) <= kTalkReach)
					Decide(a.get(), "as the player came near (SkyrimNet or CHIM)");
			}
		}

		// The menu's "Want to join me?" as SkyrimNet and CHIM may answer it (AiJoin): the same people the menu asks, while the
		// player's follower place is free. yes: 1 their answer is yes (rolled, won over, or AG's recruit to be hired again), 0
		// their answer is no or they have said it (the AI may still be talked round), -1 not one to ask now. Never an Arrogant
		// one not yet beaten, a Brute the player's side has not beaten, a party's leader, or one with no recruit record of their
		// kind free. paid: a fee first (a Coin-minded one, as the menu's pay choice; a party's member leaving it, twice it).
		// g_lock held
		AiJoinAnswer AiAnswerOf(RE::Actor* a_actor)
		{
			AiJoinAnswer out;
			auto* roll = RollFaction();
			if (!g_on || !a_actor || !roll || a_actor->IsDead() || a_actor->IsPlayerTeammate() || Guild::Rank() < 0 || !SlotFree()) return out;
			if (OnOthers(a_actor) || Visitors::WithPlayer(a_actor, false) != Visitors::With::kNo) return out;   // (another mod's)
			const int now = a_actor->GetFactionRank(roll, false);
			// AG's recruit, dismissed: back free while vanilla's rehire day lasts (in its follower faction), after it for the fee
			if (auto* e = EntryOf(a_actor)) {
				if (e->dead || e->with) return out;
				auto* potential = RE::TESForm::LookupByID<RE::TESFaction>(kPotentialFollower);
				if (now == kAgrees) out = { 1, true, FeeOf(a_actor) };
				else if (potential && a_actor->IsInFaction(potential)) out = { 1, false, 0 };
				return out;
			}
			if (!Visitors::IsVisitor(a_actor)) return out;
			if (std::ranges::any_of(g_waiting, [&](const Waiting& w) { return w.who.get().get() == a_actor; })) return out;
			if (std::ranges::any_of(g_beaten, [&](const auto& b) { return b.first.get().get() == a_actor; })) return out;
			if (auto* who = Hall<RE::TESFaction>(kChallengerFaction); who && a_actor->GetFactionRank(who, false) >= 0) return out;
			if (TagAlong::Busy(a_actor)) return out;
			const auto kind = KindOf(a_actor);
			if (!kind || !FreeRecord(kind)) return out;
			int  r = now;
			bool said = false;
			if (now == kAnswered) {
				const auto it = g_saidNo.find(a_actor->GetFormID());
				auto*      base = a_actor->GetActorBase();
				if (it == g_saidNo.end() || !base || it->second.base != base->GetFormID()) return out;
				r = it->second.rank;
				said = true;
			}
			const int  temper = Visitors::Temper(a_actor);
			auto*      won = Hall<RE::TESFaction>(kWonOverFaction);
			const bool wonOver = won && a_actor->GetFactionRank(won, false) >= 0;
			bool       yes = false;
			switch (r) {
			case kAgrees:
			case kLeaves:
			case kBruteYes:
				yes = true;
				break;
			case kRefuses:   // (a lone Arrogant one who is not fight-minded refuses too: never without the fight)
				if (temper != 0 && temper != 1) return out;
				break;
			case kInParty:   // (an Arrogant member never leaves their party; the leader answers kLeads)
				if ((temper != 0 && temper != 1) || Leads(a_actor)) return out;
				break;
			case kBruteNo:
				break;
			default:
				return out;
			}
			const bool brute = r == kBruteYes || r == kBruteNo;
			const bool member = r == kLeaves || r == kInParty;
			out.yes = yes && !said ? 1 : 0;
			out.paid = temper == 1 && !wonOver && !brute;
			out.fee = out.paid ? FeeFor(AdvRank(a_actor)) * (member ? 2 : 1) : 0;
			return out;
		}

		struct Sinks final : RE::BSTEventSink<RE::MenuOpenCloseEvent>, RE::BSTEventSink<RE::TESActivateEvent>
		{
			static Sinks* Get()
			{
				static Sinks s;
				return &s;
			}

			// the player activates an adventurer: the talk's answer rolled now, before the talk's choices are put up
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_e, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				if (!a_e || !a_e->objectActivated || !a_e->actionRef || !a_e->actionRef->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
				auto* a = a_e->objectActivated->As<RE::Actor>();
				if (!a || !Visitors::IsVisitor(a)) return RE::BSEventNotifyControl::kContinue;
				std::lock_guard l(g_lock);
				Decide(a, "as the player talks to them");
				return RE::BSEventNotifyControl::kContinue;
			}

			// as a talk opens: the fee of the one talked to, and whether the challenge's fight may happen here
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (!a_e || a_e->menuName != RE::DialogueMenu::MENU_NAME || !a_e->opening) return RE::BSEventNotifyControl::kContinue;
				SKSE::GetTaskInterface()->AddTask([] {
					auto* mtm = RE::MenuTopicManager::GetSingleton();
					auto  speaker = mtm ? mtm->speaker.get() : RE::NiPointer<RE::TESObjectREFR>();
					auto* a = speaker ? speaker->As<RE::Actor>() : nullptr;
					if (!a) return;
					std::lock_guard l(g_lock);
					Decide(a, "as the talk opened (not as the player activated them: the choices may show only in the next talk)");
					if (auto* g = Hall<RE::TESGlobal>(kFeeGlobal)) {
						g->value = static_cast<float>(FeeOf(a));
						Script("UpdateFee", static_cast<RE::TESQuest*>(Quest()), g);   // (the pay choice's text shows the quest's copy)
					}
					if (auto* g = Hall<RE::TESGlobal>(kPlaceGlobal)) g->value = static_cast<float>(Challenge::FightPlace(a));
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
				if (j.contains("recruit")) {
					const auto& b = j.at("recruit");
					c.orcParentNamePercent = std::clamp(b.value("orcParentNamePercent", c.orcParentNamePercent), 0.0f, 100.0f);
					for (auto& v : b.value("fee", nlohmann::json::array())) c.fee.push_back(v.is_number() ? v.get<int>() : -1);
				}
			}
		} catch (const std::exception& e) {
			SKSE::log::error("Recruit: guild.json: {}", e.what());
		}
		std::lock_guard l(g_lock);
		g_cfg = c;
		std::string fees;
		for (int r = 0; r < kRankCount; ++r) fees += fmt::format("{}{}", r ? " " : "", FeeFor(r));
		SKSE::log::info("Recruit: fees by rank E-S {}, Orc parent names {}%", fees, c.orcParentNamePercent);
	}

	void Install()
	{
		std::lock_guard l(g_lock);
		g_records.clear();
		auto* dh = RE::TESDataHandler::GetSingleton();
		auto* recruits = Hall<RE::TESFaction>(kRecruitsFaction);
		auto* quest = Quest();
		if (!dh || !recruits || !quest) {
			SKSE::log::info("Recruit: no recruiting records in the hall's plugin: recruiting is off");
			return;
		}
		for (auto* npc : dh->GetFormArray<RE::TESNPC>()) {
			if (!npc || !npc->baseTemplateForm) continue;
			const auto* file = npc->GetFile(0);
			if (!file || file->GetFilename() != kPlugin) continue;
			if (std::ranges::none_of(npc->factions, [&](const RE::FACTION_RANK& f) { return f.faction == recruits; })) continue;
			auto* kind = npc->baseTemplateForm->As<RE::TESNPC>();
			g_records.push_back({ npc, npc->baseTemplateForm->GetFormID(), kind ? kind->GetRootFaceNPC() : nullptr, 0 });
		}
		std::ranges::sort(g_records, {}, [](const Record& r) { return r.npc->GetFormID(); });
		for (std::size_t i = 0; i < g_records.size(); ++i) g_records[i].alias = static_cast<std::uint32_t>(i);
		if (quest->aliases.size() < g_records.size())
			SKSE::log::error("Recruit: {} recruit records but {} aliases on AGAdvRecruitQuest", g_records.size(), quest->aliases.size());
		LoadNames();
		JoinVoiceLists();
		DismissalFirst();
		if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(Sinks::Get());
		if (auto* src = RE::ScriptEventSourceHolder::GetSingleton()) src->AddEventSink<RE::TESActivateEvent>(Sinks::Get());
		SKSE::log::info("Recruit: {} recruit records; joining odds by rank {}/{}/{}/{}% + {}% for every {} Speech", g_records.size(), kOdds[0], kOdds[1], kOdds[2], kOdds[3],
			kSpeechBonus, kSpeechStep);
	}

	void Beat()
	{
		std::lock_guard l(g_lock);
		if (!Quest() || g_records.empty()) return;
		TakeAwayDebugMade();
		SwapWaiting();
		// won over in the fight: once their line has been said, they join (free)
		std::erase_if(g_beaten, [](const std::pair<RE::ActorHandle, Clock::time_point>& b) {
			auto a = b.first.get();
			if (!a || a->IsDead() || a->IsDeleted()) return true;
			if (Secs(b.second) < kBeatenSecs) return false;
			if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) return false;
			if (!SlotFree()) {
				// (the place taken since the fight began: as before it, they want a fight first, and the hall's visit may
				// take them up again)
				if (auto* roll = RollFaction()) a->AddToFaction(roll, kFightFirst);
				Visitors::Unhold(a.get());
				Note(fmt::format("{:08X} won over, but the player's follower place is taken: not joined", a->GetFormID()));
				return true;
			}
			if (const auto why = Swap(a.get(), false, "won over in the fight"); !why.empty()) {
				if (auto* roll = RollFaction()) a->AddToFaction(roll, static_cast<std::int8_t>(AnswerAfterFailedJoin(a.get(), kBeaten)));
				Visitors::Unhold(a.get());
				Note("not joined after the fight: " + why);
			}
			return true;
		});
		Watch();
		WatchOthers();
		RollNew();
		RollNear();
	}

	void OnGameLoaded()
	{
		// recruitment as this save left it (the menu's own setting reaches the DLL later, from Papyrus)
		if (auto* on = Hall<RE::TESGlobal>(kOnGlobal)) g_on = on->value != 0.0f;
		std::lock_guard l(g_lock);
		g_beaten.clear();
		g_waiting.clear();
		g_debugMade.clear();
		// a swap still waiting when the game was saved waits again (lost, the answer stayed "answered" for good); one gone
		// since is given up on the next beat, its answer put back (SwapWaiting)
		for (auto& w : g_savedWaiting) {
			auto* a = RE::TESForm::LookupByID<RE::Actor>(w.who);
			if (!a) {
				SKSE::log::warn("Recruit: {:08X}, waiting to join the player when the game was saved, is not in the game", w.who);
				continue;
			}
			g_waiting.push_back({ a->GetHandle(), w.paid, w.why, Clock::now(), false, w.rank });
		}
		g_savedWaiting.clear();
		if (!g_waiting.empty()) SKSE::log::info("Recruit: {} swap(s) waiting again from the co-save", g_waiting.size());
		{
			std::lock_guard o(g_otherLock);
			g_others.clear();
			for (const auto& [id, companion] : g_savedOthers)
				if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id); a && !a->IsDeleted() && !a->IsDead())
					g_others.push_back({ a->GetHandle(), id, companion, true });
			g_savedOthers.clear();
			if (!g_others.empty()) SKSE::log::info("Recruit: {} adventurer(s) with the player through another mod, from the co-save", g_others.size());
		}
		auto* temperFaction = Hall<RE::TESFaction>(kTemperFaction);
		auto* roll = RollFaction();
		int   put = 0;
		for (auto& e : g_entries) {
			const auto* rec = RecordById(e.record);
			if (!rec) {
				SKSE::log::warn("Recruit: {} (record {:X}) is not in the hall's plugin any more", e.name, e.record);
				continue;
			}
			auto* npc = rec->npc;
			npc->actorData.level = static_cast<std::uint16_t>(std::max(1, e.level));
			npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kPCLevelMult);
			if (!e.name.empty()) npc->fullName = e.name;
			if (auto* a = AliasActor(rec->alias); a && !e.dead) {
				if (temperFaction && e.temper >= 0) a->AddToFaction(temperFaction, static_cast<std::int8_t>(e.temper));
				const bool newHire = !e.with && e.paid && e.dismissedDay >= 0.0f && Guild::Day() > e.dismissedDay + kRehireDays;
				if (roll) a->AddToFaction(roll, newHire ? kAgrees : kAnswered);
			}
			++put;
		}
		// one won over in the fight and saved before joining: joins now
		if (auto* pl = RE::ProcessLists::GetSingleton(); pl && roll)
			for (auto& h : pl->highActorHandles)
				if (auto a = h.get(); a && !a->IsDead() && Visitors::IsVisitor(a.get()) && a->GetFactionRank(roll, false) == kBeaten)
					g_beaten.emplace_back(a->GetHandle(), Clock::now() - std::chrono::seconds(60));
		if (put) SKSE::log::info("Recruit: {} recruit(s) put back from the co-save", put);
	}

	std::string DrawCrewName(RE::Actor* a_actor)
	{
		std::lock_guard l(g_lock);
		return a_actor ? DrawName(a_actor) : std::string();
	}

	void Choose(RE::Actor* a_speaker, int a_choice)
	{
		if (!a_speaker) return;
		SKSE::GetTaskInterface()->AddTask([h = a_speaker->GetHandle(), a_choice] {
			std::lock_guard l(g_lock);
			auto a = h.get();
			auto* roll = RollFaction();
			if (!a || !roll) return;
			switch (a_choice) {
			case 0:
				if (const int before = a->GetFactionRank(roll, false); before >= 0 && before != kAnswered)
					g_saidNo[a->GetFormID()] = { before, a->GetActorBase() ? a->GetActorBase()->GetFormID() : 0 };
				a->AddToFaction(roll, kAnswered);
				Note(fmt::format("{:08X} refused; never asked again", a->GetFormID()));
				return;
			case 1:
				return Join(a.get(), false, "joins free");
			case 2:
				{
					const int fee = FeeOf(a.get());
					if (!g_on) return Note(fmt::format("{:08X}: the fee not taken: recruitment is off (MCM)", a->GetFormID()));
					if (!SlotFree()) return Note(fmt::format("{:08X}: the fee not taken: the player's follower place is taken", a->GetFormID()));
					if (!Guild::PayGold(fee)) {
						Note(fmt::format("{:08X}: the fee {} not paid (the player has {})", a->GetFormID(), fee, Guild::Gold()));
						return;
					}
					return Join(a.get(), true, fmt::format("the fee {} paid", fee));
				}
			case 3:
				if (const auto why = Challenge::StartFight(a.get()); !why.empty()) Note(fmt::format("{:08X}: no fight: {}", a->GetFormID(), why));
				else Note(fmt::format("{:08X}: the fight to win them over", a->GetFormID()));
				return;
			default:
				Note(fmt::format("{:08X}: {}", a->GetFormID(), a_choice == 4 ? "the player walked away from the fight" : "not now"));
				return;
			}
		});
	}

	void OnBeaten(RE::Actor* a_actor)
	{
		if (!a_actor) return;
		SKSE::GetTaskInterface()->AddTask([h = a_actor->GetHandle()] {
			std::lock_guard l(g_lock);
			auto a = h.get();
			auto* roll = RollFaction();
			if (!a || !roll || a->IsDead()) return;
			a->AddToFaction(roll, kBeaten);
			Say(a.get(), kTopicBeaten);
			g_beaten.emplace_back(a->GetHandle(), Clock::now());
			Note(fmt::format("{:08X} beaten in the fight: joins once their word is said", a->GetFormID()));
		});
	}

	void TakeOver(RE::Actor* a_actor, bool a_companion)
	{
		if (!a_actor) return;
		std::lock_guard o(g_otherLock);
		const auto id = a_actor->GetFormID();
		if (auto it = std::ranges::find_if(g_others, [&](const Other& x) { return x.id == id; }); it != g_others.end()) {
			it->companion = it->companion || a_companion;
			return;
		}
		g_others.push_back({ a_actor->GetHandle(), id, a_companion, true });
		SKSE::log::info("Recruit: {:08X} is with the player through another mod ({}): never taken away, watched until it lets go of them", id,
			a_companion ? "a companion" : "walking along");
	}

	bool IsRecruit(RE::Actor* a_actor)
	{
		std::lock_guard l(g_lock);
		return a_actor && RecordOf(a_actor->GetActorBase());
	}

	void BruteBeaten(RE::Actor* a_actor)
	{
		if (!a_actor) return;
		SKSE::GetTaskInterface()->AddTask([h = a_actor->GetHandle()] {
			std::lock_guard l(g_lock);
			auto  a = h.get();
			auto* roll = RollFaction();
			if (!a || !roll || a->IsDead() || !Visitors::IsVisitor(a.get()) || Visitors::Temper(a.get()) != 3 || Leads(a.get())) return;
			if (const int now = a->GetFactionRank(roll, false); now == kBruteYes || now == kBruteNo || now == kBrutePending) return;   // rolled once
			// a party member's odds (half a lone one's base), rolled as the player first talks to them (Decide)
			a->AddToFaction(roll, kBrutePending);
			Note(fmt::format("{:08X} (a Brute) beaten in a challenge: may be asked, rolled at the first talk", a->GetFormID()));
		});
	}

	AiJoinAnswer AiJoin(RE::Actor* a_actor)
	{
		std::lock_guard l(g_lock);
		return AiAnswerOf(a_actor);
	}

	std::string AiJoinNow(RE::Actor* a_actor)
	{
		AiJoinAnswer ans;
		{
			std::lock_guard l(g_lock);
			ans = AiAnswerOf(a_actor);
		}
		if (ans.yes < 0) return "refused: not one who can be asked to join the player now";
		if (ans.paid && Guild::Gold() < ans.fee) return fmt::format("refused: the fee is {} gold and the player has {}", ans.fee, Guild::Gold());
		SKSE::GetTaskInterface()->AddTask([h = a_actor->GetHandle()] {
			std::lock_guard l(g_lock);
			auto a = h.get();
			if (!a) return;
			const auto now = AiAnswerOf(a.get());
			if (now.yes < 0) return Note(fmt::format("{:08X}: the AI's yes, but they can no longer be asked to join", a->GetFormID()));
			if (now.paid && !Guild::PayGold(now.fee)) return Note(fmt::format("{:08X}: the AI's yes, the fee {} not paid (the player has {})", a->GetFormID(), now.fee, Guild::Gold()));
			g_saidNo.erase(a->GetFormID());
			Join(a.get(), now.paid, now.paid ? fmt::format("the AI's yes, the fee {} paid", now.fee) : std::string("the AI's yes, free"));
		});
		return ans.paid ? fmt::format("joining the player for the fee of {} gold", ans.fee) : std::string("joining the player");
	}

	void WonOver(RE::Actor* a_actor, int a_how)
	{
		// (no lock: the faction only; Recruit's beat sets the roll from it)
		auto* won = Hall<RE::TESFaction>(kWonOverFaction);
		if (!won || !a_actor || a_actor->IsDead() || !Visitors::IsVisitor(a_actor)) return;
		const int t = Visitors::Temper(a_actor);
		if (t < 0 || t == 3) return;   // a Brute never joins
		a_actor->AddToFaction(won, static_cast<std::int8_t>(a_how));
		SKSE::log::info("Recruit: {:08X} (temperament {}) won over: {}", a_actor->GetFormID(), t, a_how == kWonRescued ? "rescued" : "beaten in a lone challenge");
	}

	void NotAsked(RE::Actor* a_actor)
	{
		// (no lock: the faction only)
		if (auto* roll = RollFaction(); roll && a_actor) a_actor->AddToFaction(roll, kAnswered);
	}

	void Goodwill(RE::Actor* a_actor, std::string_view a_why)
	{
		if (!a_actor || a_actor->IsDead()) return;
		{
			std::lock_guard g(g_goodwillLock);
			if (!g_goodwill.insert(a_actor->GetFormID()).second) return;
		}
		SKSE::log::info("Recruit: {:08X} goodwill ({}): +{:.0f} to their odds, if not asked yet", a_actor->GetFormID(), a_why, kGoodwill);
	}

	void AskAgain(RE::Actor* a_actor)
	{
		// (no lock: the faction only) only NotAsked's mark lifted: any other answer they have stays
		if (auto* roll = RollFaction(); roll && a_actor && a_actor->GetFactionRank(roll, false) == kAnswered) a_actor->RemoveFromFaction(roll);
	}

	bool CanJoin(RE::Actor* a_actor)
	{
		std::lock_guard l(g_lock);
		if (!a_actor || !Quest() || g_records.empty()) return false;
		const auto kind = KindOf(a_actor);
		return kind && FreeRecord(kind);
	}

	std::string JoinFree(RE::Actor* a_actor, std::string_view a_why)
	{
		std::lock_guard l(g_lock);
		if (!g_on) return "recruitment is off (MCM)";
		if (!a_actor || a_actor->IsDead() || !Quest()) return "no adventurer, or no recruiting records";
		if (!SlotFree()) return "the player's follower place is taken";
		if (auto* e = EntryOf(a_actor)) {
			Rehire(a_actor, *e, false);
			return "";
		}
		return Swap(a_actor, false, a_why);
	}

	void SetOn(bool a_on)
	{
		g_on = a_on;
		if (auto* g = Hall<RE::TESGlobal>(kOnGlobal)) g->value = a_on ? 1.0f : 0.0f;   // (the log: Papyrus.cpp's one line for the switches)
	}

	bool On() { return g_on; }

	nlohmann::json Save()
	{
		std::lock_guard l(g_lock);
		auto list = nlohmann::json::array();
		for (auto& e : g_entries)
			list.push_back({ { "record", fmt::format("{:06X}", e.record) }, { "name", e.name }, { "temper", e.temper }, { "level", e.level }, { "rank", e.rank },
				{ "paid", e.paid }, { "with", e.with }, { "dismissedDay", e.dismissedDay }, { "dead", e.dead }, { "sever", e.sever } });
		// goodwill: only for those still in the game (the road's and the hall's adventurers are taken away when unseen)
		auto good = nlohmann::json::array();
		{
			std::lock_guard g(g_goodwillLock);
			std::erase_if(g_goodwill, [](RE::FormID id) { auto* a = RE::TESForm::LookupByID<RE::Actor>(id); return !a || a->IsDeleted() || a->IsDead(); });
			for (const auto id : g_goodwill) good.push_back(fmt::format("{:08X}", id));
		}
		auto waiting = nlohmann::json::array();
		for (auto& w : g_waiting)
			if (auto a = w.who.get(); a && !a->IsDeleted())
				waiting.push_back({ { "who", fmt::format("{:08X}", a->GetFormID()) }, { "paid", w.paid }, { "why", w.why }, { "rank", w.rank } });
		// the refusals said: only for those still in the game, as the same actor (the road's and the hall's FormIDs come again)
		auto saidNo = nlohmann::json::array();
		for (auto it = g_saidNo.begin(); it != g_saidNo.end();) {
			auto* a = RE::TESForm::LookupByID<RE::Actor>(it->first);
			if (!a || a->IsDeleted() || a->IsDead() || !a->GetActorBase() || a->GetActorBase()->GetFormID() != it->second.base) {
				it = g_saidNo.erase(it);
				continue;
			}
			saidNo.push_back({ { "who", fmt::format("{:08X}", it->first) }, { "rank", it->second.rank }, { "base", fmt::format("{:08X}", it->second.base) } });
			++it;
		}
		auto others = nlohmann::json::array();
		{
			std::lock_guard o(g_otherLock);
			for (auto& x : g_others)
				if (auto a = x.who.get(); a && !a->IsDeleted()) others.push_back({ { "who", fmt::format("{:08X}", x.id) }, { "companion", x.companion } });
		}
		return { { "list", list }, { "names", g_used }, { "goodwill", good }, { "waiting", waiting }, { "saidNo", saidNo }, { "others", others } };
	}

	void Load(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_lock);
		g_entries.clear();
		g_used.clear();
		g_savedWaiting.clear();
		g_saidNo.clear();
		try {
			for (auto& v : a_j.value("list", nlohmann::json::array())) {
				Entry e;
				e.record = static_cast<RE::FormID>(std::stoul(v.value("record", std::string("0")), nullptr, 16));
				e.name = v.value("name", std::string());
				e.temper = v.value("temper", -1);
				e.level = v.value("level", 1);
				e.rank = v.value("rank", 0);
				e.paid = v.value("paid", false);
				e.with = v.value("with", true);
				e.dismissedDay = v.value("dismissedDay", -1.0f);
				e.sever = v.value("sever", false);   // (none in a save from before)
				e.dead = v.value("dead", false);
				g_entries.push_back(std::move(e));
			}
			g_used = a_j.value("names", std::set<std::string>{});
			std::lock_guard g(g_goodwillLock);
			g_goodwill.clear();
			for (auto& v : a_j.value("goodwill", nlohmann::json::array())) g_goodwill.insert(static_cast<RE::FormID>(std::stoul(v.get<std::string>(), nullptr, 16)));
			for (auto& v : a_j.value("waiting", nlohmann::json::array()))   // (none in a save from before)
				g_savedWaiting.push_back({ static_cast<RE::FormID>(std::stoul(v.value("who", std::string("0")), nullptr, 16)), v.value("paid", false),
					v.value("why", std::string()), v.value("rank", -1) });
			for (auto& v : a_j.value("saidNo", nlohmann::json::array()))   // (none in a save from before)
				g_saidNo[static_cast<RE::FormID>(std::stoul(v.value("who", std::string("0")), nullptr, 16))] =
					{ v.value("rank", -1), static_cast<RE::FormID>(std::stoul(v.value("base", std::string("0")), nullptr, 16)) };
			std::lock_guard o(g_otherLock);
			g_savedOthers.clear();
			for (auto& v : a_j.value("others", nlohmann::json::array()))   // (none in a save from before)
				g_savedOthers.emplace_back(static_cast<RE::FormID>(std::stoul(v.value("who", std::string("0")), nullptr, 16)), v.value("companion", false));
		} catch (const std::exception& e) {
			SKSE::log::error("Recruit: co-save: {}", e.what());
		}
	}

	void Revert()
	{
		std::lock_guard l(g_lock);
		g_entries.clear();
		g_used.clear();
		g_beaten.clear();
		g_waiting.clear();
		g_savedWaiting.clear();
		g_saidNo.clear();
		g_forced = -1;
		{
			std::lock_guard o(g_otherLock);
			g_others.clear();
			g_savedOthers.clear();
		}
		std::lock_guard g(g_goodwillLock);
		g_goodwill.clear();
	}

	std::string DebugMake(int a_temper, int a_rank)
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* dh = RE::TESDataHandler::GetSingleton();
		auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
		auto* cell = pc ? pc->GetParentCell() : nullptr;
		if (!pc || !dh || !xmarker || !cell || !Quest()) return "no game, or no recruiting records in the hall's plugin";
		// about 300 units ahead of the player, at their height
		const float yaw = pc->GetAngleZ();
		auto        at = pc->GetPosition();
		at.x += std::sin(yaw) * 300.0f;
		at.y += std::cos(yaw) * 300.0f;
		auto marker = dh->CreateReferenceAtLocation(xmarker, at, RE::NiPoint3(0.0f, 0.0f, yaw + 3.14159f), cell, cell->IsExteriorCell() ? pc->GetWorldspace() : nullptr,
			nullptr, nullptr, RE::ObjectRefHandle(), false, true).get();
		if (!marker) return "no marker made";
		auto* a = Visitors::Make(marker.get(), 4);
		Visitors::Unmake(marker.get());
		if (!a) return "nobody made";
		if (a_rank >= 0 && a_rank < kRankCount - 1)
			if (auto* npc = a->GetActorBase(); npc && npc->IsDynamicForm()) {
				const int lo = MinLevel(a_rank), hi = MinLevel(a_rank + 1);
				npc->actorData.level = static_cast<std::uint16_t>(std::max(lo, (lo + hi) / 2));
				npc->AddChange(RE::TESNPC::ChangeFlags::kBaseData);
				a->InitValues();
			}
		if (a_temper >= 0 && a_temper <= 2) Visitors::DebugSetTemper(a, a_temper);
		else if (a_rank >= 0 && Visitors::Temper(a) >= 0) Visitors::DebugSetTemper(a, Visitors::Temper(a));   // (the wares of the rank set)
		std::lock_guard l(g_lock);
		g_debugMade.push_back(a->GetHandle());
		auto*     roll = RollFaction();
		const int temper = Visitors::Temper(a);
		if (roll && temper >= 0 && temper <= 2 && a->GetFactionRank(roll, false) < 0) a->AddToFaction(roll, static_cast<std::int8_t>(temper == 2 ? RollFor(a, temper) : kPending));
		return fmt::format("{:08X} level {} rank {} temperament {} kind {:08X}: roll {}", a->GetFormID(), a->GetLevel(), AdvRank(a), Visitors::Temper(a), KindOf(a),
			roll ? a->GetFactionRank(roll, false) : -9);
	}

	std::string DebugForceRoll(int a_outcome)
	{
		std::lock_guard l(g_lock);
		g_forced = std::clamp(a_outcome, -1, 1);
		return fmt::format("the next roll: {}", g_forced < 0 ? "rolled" : g_forced ? "agrees (an Arrogant one: a fight first)" : "refuses");
	}

	std::string DebugRecruitNearest(bool a_paid)
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* pl = RE::ProcessLists::GetSingleton();
		if (!pc || !pl || !Quest()) return "no game, or no recruiting records";
		RE::Actor* best = nullptr;
		float      bestD = 1e30f;
		for (auto& h : pl->highActorHandles) {
			auto a = h.get();
			if (!a || a->IsDead() || !Visitors::IsVisitor(a.get()) || Visitors::Temper(a.get()) == 3 || !Lone(a.get())) continue;
			if (const float d = a->GetPosition().GetDistance(pc->GetPosition()); d < bestD) {
				bestD = d;
				best = a.get();
			}
		}
		if (!best) return "no lone adventurer nearby (DebugAdvRecruitMake)";
		const auto handle = best->GetHandle();
		SKSE::GetTaskInterface()->AddTask([handle, a_paid] {
			std::lock_guard l(g_lock);
			if (auto a = handle.get()) {
				if (!SlotFree()) return Note("DevBench: not joined: the player's follower place is taken");
				if (const auto why = Swap(a.get(), a_paid, "DevBench"); !why.empty()) Note("DevBench: not joined: " + why);
			}
		});
		return fmt::format("queued: {:08X}, {:.0f} away", best->GetFormID(), bestD);
	}

	std::string DebugAge(float a_days)
	{
		std::lock_guard l(g_lock);
		int n = 0;
		for (auto& e : g_entries)
			if (!e.dead && !e.with && e.dismissedDay >= 0.0f) { e.dismissedDay -= a_days; ++n; }
		return fmt::format("{} dismissed recruit(s) aged {:.2f} days", n, a_days);
	}

	std::string DebugDismiss()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return "no game";
		std::lock_guard l(g_lock);
		RE::Actor* best = nullptr;
		float      bestD = 1e30f;
		for (auto& e : g_entries) {
			const auto* rec = RecordById(e.record);
			auto*       a = rec && !e.dead ? AliasActor(rec->alias) : nullptr;
			if (!a || !a->IsPlayerTeammate()) continue;
			if (const float d = a->GetPosition().GetDistance(pc->GetPosition()); d < bestD) {
				bestD = d;
				best = a;
			}
		}
		if (!best) return "no recruit following the player";
		// vanilla's follower (its Follower alias): DismissFollower(0, 0), as the hall folk's own line; otherwise (a framework's
		// follower) vanilla's own steps of a dismissal
		auto*      dlg = RE::TESForm::LookupByID<RE::TESQuest>(kDialogueFollower);
		RE::Actor* vanilla = nullptr;
		if (dlg)
			for (auto* alias : dlg->aliases)
				if (alias && alias->aliasName == "Follower")
					if (auto* ra = skyrim_cast<RE::BGSRefAlias*>(alias))
						if (auto* ref = ra->GetReference()) vanilla = ref->As<RE::Actor>();
		if (vanilla == best) {
			auto*      vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			const auto handle = vm ? vm->GetObjectHandlePolicy()->GetHandleForObject(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), dlg) : 0;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(static_cast<std::int32_t>(0), static_cast<std::int32_t>(0));
			const bool called = vm && handle && vm->DispatchMethodCall(handle, "DialogueFollowerScript", "DismissFollower", args, cb);
			delete args;
			return fmt::format("{:08X} dismissed through vanilla's follower quest{}", best->GetFormID(), called ? "" : " (not called)");
		}
		Script("Release", best);
		return fmt::format("{:08X} released (not in vanilla's follower alias)", best->GetFormID());
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		constexpr const char* kTempers[] = { "Friendly", "Coin-minded", "Arrogant", "Brute" };
		std::string out = fmt::format("recruiting: {} records, {} recruits, {} name(s) given; next roll {}; Orc parent names {}%; fee E {}; follower place {}; beaten waiting {}; swaps waiting {}; last: {}",
			g_records.size(), g_entries.size(), g_used.size(), g_forced < 0 ? "rolled" : g_forced ? "agrees" : "refuses", g_cfg.orcParentNamePercent,
			FeeFor(0), SlotFree() ? "free" : "taken", g_beaten.size(), g_waiting.size(), g_last);
		const float today = Guild::Day();
		for (auto& e : g_entries) {
			const auto* rec = RecordById(e.record);
			auto*       a = rec ? AliasActor(rec->alias) : nullptr;
			out += fmt::format("\n{} record {:X} alias {} ref {:08X}: {} level {} rank {} {}; {}{}{}", e.name.empty() ? "(unnamed)" : e.name, e.record,
				rec ? static_cast<int>(rec->alias) : -1, a ? a->GetFormID() : 0u, e.temper >= 0 && e.temper <= 3 ? kTempers[e.temper] : "no temperament", e.level, e.rank,
				e.paid ? "paid" : "free", e.dead ? "dead" : e.with ? "with the player" :
					fmt::format("dismissed {:.2f} days ago (leaves in {:.2f})", today - e.dismissedDay, std::max(0.0f, e.dismissedDay + kStayDays - today)),
				a && !e.dead ? fmt::format(", teammate {}", a->IsPlayerTeammate()) : "",
				a ? fmt::format(", {}", a->GetParentCell() ? (a->GetParentCell()->GetFullName() ? a->GetParentCell()->GetFullName() : "a cell") : "nowhere") : "");
		}
		return out;
	}
}
