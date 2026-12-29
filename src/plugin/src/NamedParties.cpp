// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#include "NamedParties.h"
#include "Guild.h"
#include "GuildHall.h"
#include "LeaderBoard.h"
#include "RankCore.h"
#include "Recruit.h"
#include "Roads.h"
#include "Visitors.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

namespace AG::NamedParties
{
	namespace
	{
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		constexpr const char*      kTablePath = "Data/SKSE/Plugins/AdventurersGuild/Hall/named_parties.json";
		// npcgen's party block: the faction every named party's member is in, the quest whose aliases carry their packages
		constexpr RE::FormID kNamedFaction = 0xA580;
		constexpr RE::FormID kVisitorFaction = 0x9E00;   // the hall's visitors' faction: our lines and trading are for its members
		// the step faction's ranks for their packages (Roads.cpp's): 9 the leader walks to where they are going, 10 the others
		// follow, 11 they stay about the place
		constexpr int   kWalk = 9, kFollow = 10, kStay = 11;
		constexpr float kArrive = 400.0f;   // the leader this near where they are going: arrived
		constexpr float kStopBy = 14.0f;    // met on the road before this hour: to the day's stop first
		constexpr float kStopLeave = 16.0f; // from this hour: from the stop on to tonight's inn
		constexpr float kGone = 11000.0f;   // farther than this from the player (unseen): off the stage
		constexpr float kSight = 8000.0f;
		constexpr RE::FormID kCenterMarkerType = 0x01BDF1;

		struct Member
		{
			RE::FormID  record = 0;   // the hall plugin's local ID (npcgen's)
			RE::FormID  ref = 0;      // the placed reference (made once, kept in the save)
			std::string name;         // a crew member's name (a leader's is the record's own)
			int         level = 1;
			bool        dead = false;
			int         madeTick = -1;   // (not saved) the Tick it was placed on: never rotated out on that Tick
		};
		enum Stage : int { kOff = 0, kRoad = 1, kInn = 2, kHall = 3 };
		struct Party
		{
			// named_parties.json
			std::string                         id, board, leaderName;
			RE::FormID                          leader = 0;
			int                                 temper = 0, rank = 0;
			std::uint32_t                       alias = 0;
			RE::FormID                          hold = 0;
			std::vector<RE::FormID>             inns, stops;
			std::vector<std::vector<RE::FormID>> crew;   // per member, the records of the kinds that member may be
			// the game's (co-save)
			std::vector<Member> who;   // [0] the leader, then the crew by recipe slot (record 0: none drawn, or gone)
			bool                disbanded = false;
			int                 stage = kOff;
			int                 metDay = -1;        // the day the player met them on the road
			int                 visitedWeek = -1;   // the week their hall visit was made
			int                 rotatedMonth = -1;
			RE::FormID          dest = 0;           // where they are going / staying while on the stage
			// this session's: the beats Off has waited on a member nothing may disable yet (Visitors::WaitsOn)
			int                 offWait = 0;
		};
		std::recursive_mutex g_lock;
		std::vector<Party>   g_parties;
		int                  g_tick = 0;   // NamedParties::Tick's count (a member's madeTick)
		int                  g_monthDays = 30, g_rotatePercent = 10, g_replaceDeadPercent = 50, g_roadPercent = 25;
		int                  g_hallFrom = 8, g_hallTo = 20, g_nightFrom = 18, g_nightTo = 8;
		int                  g_innPercent = 33;   // the chance a party is at tonight's inn at all
		std::vector<int>     g_extraVisits{ 40, 15 };   // the week's second and third hall visit, percent at Random Adventurers 100%
		std::mt19937         g_rng{ std::random_device{}() };

		template <class T>
		T* Hall(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kPlugin) ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
		}
		RE::FormID Hex(const std::string& a_s) { return a_s.empty() ? 0 : static_cast<RE::FormID>(std::stoul(a_s, nullptr, 16)); }
		bool       Chance(int a_percent) { return std::uniform_int_distribution<int>(0, 99)(g_rng) < a_percent; }

		RE::Actor* ActorOf(const Member& a_m)
		{
			if (!a_m.ref) return nullptr;
			auto* a = RE::TESForm::LookupByID<RE::Actor>(a_m.ref);
			return a && !a->IsDeleted() ? a : nullptr;
		}

		// one who leaves the party for good (rotated out, a disbanded party's crew, a body no party keeps): out of the named
		// faction first, as Leave does, so Visitors deletes the reference instead of keeping it off the stage for a meeting
		// that never comes
		void LetGo(RE::Actor* a_actor)
		{
			if (!a_actor) return;
			if (auto* f = Hall<RE::TESFaction>(kNamedFaction)) a_actor->RemoveFromFaction(f);
			Visitors::Discard(a_actor);
		}

		int   Today() { auto* c = RE::Calendar::GetSingleton(); return c ? static_cast<int>(c->GetDaysPassed()) : 0; }
		float Hour() { auto* c = RE::Calendar::GetSingleton(); return c ? c->GetHour() : 12.0f; }
		bool  Night() { const float h = Hour(); return h >= static_cast<float>(g_nightFrom) || h < static_cast<float>(g_nightTo); }

		// tonight's inn: the party's inns in turn, one a night (the home inn first); after midnight, the night that began
		RE::BGSLocation* InnTonight(const Party& a_p)
		{
			if (a_p.inns.empty()) return nullptr;
			int day = Today();
			if (Hour() < static_cast<float>(g_nightTo)) --day;
			return RE::TESForm::LookupByID<RE::BGSLocation>(a_p.inns[static_cast<std::size_t>(std::max(0, day)) % a_p.inns.size()]);
		}

		// whether they stay at tonight's inn at all: rolled once a night for each party (the same answer all night, and across loads)
		bool AtInnTonight(const Party& a_p)
		{
			int day = Today();
			if (Hour() < static_cast<float>(g_nightTo)) --day;
			const auto   index = static_cast<std::uint32_t>(&a_p - g_parties.data());
			std::mt19937 rng(static_cast<std::uint32_t>(std::max(0, day)) * 2654435761u + index * 40503u + 0x1AAu);
			return std::uniform_int_distribution<int>(0, 99)(rng) < g_innPercent;
		}

		// an inn's center marker (the special ref vanilla's WERoad07 travels to), else its world marker
		RE::TESObjectREFR* CenterOf(RE::BGSLocation* a_loc)
		{
			if (!a_loc) return nullptr;
			for (auto& sr : a_loc->specialRefs)
				if (sr.type && sr.type->GetFormID() == kCenterMarkerType)
					if (auto* r = RE::TESForm::LookupByID<RE::TESObjectREFR>(sr.refData.refID)) return r;
			return a_loc->worldLocMarker.get().get();
		}

		bool Within(RE::BGSLocation* a_loc, RE::BGSLocation* a_in)
		{
			for (auto* l = a_loc; l; l = l->parentLoc)
				if (l == a_in) return true;
			return false;
		}

		bool Seen(RE::PlayerCharacter* a_pc, RE::Actor* a_actor)
		{
			if (!a_actor || !a_actor->Is3DLoaded() || a_actor->IsDisabled()) return false;
			if (a_actor->GetParentCell() != a_pc->GetParentCell() && a_actor->GetWorldspace() != a_pc->GetWorldspace()) return false;
			if (a_pc->GetPosition().GetDistance(a_actor->GetPosition()) > kSight) return false;
			bool unused = false;
			return a_pc->HasLineOfSight(a_actor, unused);
		}

		std::vector<RE::Actor*> Living(const Party& a_p)
		{
			std::vector<RE::Actor*> out;
			for (auto& m : a_p.who)
				if (auto* a = m.record && !m.dead ? ActorOf(m) : nullptr; a && !a->IsDead()) out.push_back(a);
			return out;
		}

		// a record's name and level as this game has them (a record change is not kept by the save: put back on load)
		void Apply(Member& a_m)
		{
			auto* npc = Hall<RE::TESNPC>(a_m.record);
			if (!npc) return;
			npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kPCLevelMult);
			npc->actorData.level = static_cast<std::uint16_t>(std::max(1, a_m.level));
			if (!a_m.name.empty()) npc->fullName = a_m.name;
		}

		// the member made: placed once at the party's home inn (or near the player), off the stage, in our factions, with the
		// party's temperament (the leader's) and trading, in their alias
		RE::Actor* Place(Party& a_p, Member& a_m, std::size_t a_slot)
		{
			auto* npc = Hall<RE::TESNPC>(a_m.record);
			if (!npc) {
				SKSE::log::warn("NamedParties: {}: member record {:06X} is not in the hall's plugin: not placed", a_p.board, a_m.record);
				return nullptr;
			}
			Apply(a_m);
			// made at the home inn (its marker may be in an unloaded cell: then beside the player, disabled at once)
			RE::NiPointer<RE::TESObjectREFR> made;
			if (auto* at = CenterOf(a_p.inns.empty() ? nullptr : RE::TESForm::LookupByID<RE::BGSLocation>(a_p.inns.front())))
				made = at->PlaceObjectAtMe(npc, false);
			if (!made)
				if (auto* pc = RE::PlayerCharacter::GetSingleton()) made = pc->PlaceObjectAtMe(npc, false);
			auto* a = made ? made->As<RE::Actor>() : nullptr;
			if (!a) {
				SKSE::log::warn("NamedParties: {}: member record {:06X} not placed: the game made no actor", a_p.board, a_m.record);
				return nullptr;
			}
			a->Disable();
			a_m.ref = a->GetFormID();
			a_m.madeTick = g_tick;
			if (auto* f = Hall<RE::TESFaction>(kVisitorFaction)) a->AddToFaction(f, 0);
			Visitors::NoGuildCrimes(a);   // (a save made during a hall visit)
			// the leader's temperament is the party's; a crew member's rolled by their voice, as any adventurer's
			Visitors::DebugSetTemper(a, a_slot == 0 ? a_p.temper : Visitors::RollTemperFor(a));
			if (auto* q = Hall<RE::TESQuest>(0xA581)) q->ForceRefIntoAlias(a_p.alias + static_cast<std::uint32_t>(a_slot), a);
			// (said in full by Ensure, one line for the party, or by Draw for one crew member)
			SKSE::log::debug("NamedParties: {} of {} placed ({:08X}, record {:06X}): {}", a_m.name.empty() ? npc->GetName() : a_m.name, a_p.board, a->GetFormID(), a_m.record,
				Visitors::Brief(a));
			return a;
		}

		// a crew member drawn for a slot: a kind of the recipe none of the others is, a level at or below the leader's rank, a name
		void Draw(Party& a_p, std::size_t a_slot, bool a_say = true)   // a_say false: the caller says it (Ensure, for the party)
		{
			auto& m = a_p.who[a_slot];
			const auto& kinds = a_p.crew[a_slot - 1];
			std::vector<RE::FormID> free;
			for (const auto r : kinds)
				if (std::ranges::none_of(a_p.who, [&](const Member& o) { return o.record == r && !o.dead; })) free.push_back(r);
			if (free.empty()) {
				m = {};
				SKSE::log::info("NamedParties: {}: every kind for crew place {} is in the party already: the place stays empty", a_p.board, a_slot);
				return;
			}
			m = {};
			m.record = free[std::uniform_int_distribution<std::size_t>(0, free.size() - 1)(g_rng)];
			m.level = Visitors::DrawLevel(a_p.rank, 0);
			auto* a = Place(a_p, m, a_slot);
			if (!a) return;
			m.name = Recruit::DrawCrewName(a);
			Apply(m);
			if (a_say)
				SKSE::log::info("NamedParties: {} joins {} ({:08X}, record {:06X}): {}", m.name.empty() ? std::string("a crew member") : m.name, a_p.board, a->GetFormID(), m.record,
					Visitors::Brief(a));
		}

		// every member there is: the leader, and the crew drawn the first time the party is needed
		void Ensure(Party& a_p)
		{
			if (a_p.who.empty()) {
				a_p.who.resize(1 + a_p.crew.size());
				a_p.who[0].record = a_p.leader;
				a_p.who[0].level = std::max(MinLevel(a_p.rank), (MinLevel(a_p.rank) + MinLevel(a_p.rank + 1)) / 2);
			}
			// (one line for the party: those placed now, each with who they are)
			std::string placed;
			auto        say = [&](std::size_t i) {
				const auto& m = a_p.who[i];
				if (auto* a = ActorOf(m))
					placed += fmt::format("{}{} {:08X} ({})", placed.empty() ? "" : "; ", m.name.empty() ? std::string(a->GetName()) : m.name, a->GetFormID(), Visitors::Brief(a));
			};
			if (!ActorOf(a_p.who[0]) && !a_p.disbanded) {
				Place(a_p, a_p.who[0], 0);
				say(0);
			}
			for (std::size_t i = 1; i < a_p.who.size(); ++i)
				if (!a_p.who[i].dead && (!a_p.who[i].record || !ActorOf(a_p.who[i])) && !a_p.disbanded) {
					Draw(a_p, i, false);
					say(i);
				}
			if (!placed.empty()) SKSE::log::info("NamedParties: {} placed: {}", a_p.board, placed);
		}

		void Stage(Party& a_p, int a_stage, RE::TESObjectREFR* a_dest)
		{
			a_p.stage = a_stage;
			a_p.dest = a_dest ? a_dest->GetFormID() : 0;
			if (auto* q = Hall<RE::TESQuest>(0xA581); q && a_dest) q->ForceRefIntoAlias(a_p.alias + 6, a_dest);
		}

		// each member disabled once nothing holds them (Visitors::WaitsOn: no conversation, fight, or another's package aimed
		// at them); the party is off the stage when all are, and Play calls this again on later beats for the rest
		void Off(Party& a_p)
		{
			std::string on;
			RE::FormID  who = 0;
			for (auto& m : a_p.who)
				if (auto* a = ActorOf(m); a && !a->IsDead() && !a->IsDisabled()) {
					// one with the player through another mod stays with them: let go of (Recruit takes them out of the party)
					if (const auto w = Visitors::WithPlayer(a); w != Visitors::With::kNo) {
						Visitors::LetGo(a, w);
						continue;
					}
					if (auto why = Visitors::WaitsOn(a); !why.empty()) {
						on = std::move(why);
						who = a->GetFormID();
						continue;
					}
					Visitors::SetStepOf(a, 0);
					a->Disable();
				}
			if (!on.empty()) {
				if (++a_p.offWait == 24) SKSE::log::warn("NamedParties: {} has waited {} beats to go off the stage: {:08X}, {}", a_p.board, a_p.offWait, who, on);
				return;
			}
			a_p.offWait = 0;
			if (a_p.stage != kOff) SKSE::log::info("NamedParties: {} off the stage", a_p.board);
			a_p.stage = kOff;
		}

		// on the stage: each brought to a_at, enabled, on their step (the leader walking or all staying), named as a party
		void On(Party& a_p, RE::TESObjectREFR* a_at, RE::TESObjectREFR* a_dest, int a_stage, bool a_walk)
		{
			// a dead crew member is replaced at the party's next meeting, by chance
			for (std::size_t i = 1; i < a_p.who.size(); ++i)
				if (a_p.who[i].dead && Chance(g_replaceDeadPercent)) {
					a_p.who[i].dead = false;
					Draw(a_p, i);
				}
			Stage(a_p, a_stage, a_dest);
			const auto who = Living(a_p);
			for (std::size_t i = 0; i < who.size(); ++i) {
				if (Visitors::WithPlayer(who[i], false) != Visitors::With::kNo) continue;   // (with the player through another mod: left with them)
				who[i]->MoveTo(a_at);
				who[i]->Enable(false);
				Visitors::SetStepOf(who[i], a_walk ? (i == 0 ? kWalk : kFollow) : kStay);
			}
			Visitors::NamePartyAs(who, a_p.board);
		}

		bool Disbanded(const Party& a_p) { return a_p.disbanded || LeaderBoard::IsDisbanded(a_p.board); }

		// the leader dead: the party disbands (the board: missing until the card is handed in); the crew leave the world
		void Deaths(Party& a_p)
		{
			if (a_p.disbanded || a_p.who.empty()) return;
			if (auto* l = ActorOf(a_p.who[0]); l && l->IsDead()) {
				a_p.disbanded = true;
				a_p.who[0].dead = true;
				LeaderBoard::Disband(a_p.board, false);
				SKSE::log::info("NamedParties: {}'s leader {} is dead: the party is disbanded", a_p.board, a_p.leaderName);
				return;
			}
			for (std::size_t i = 1; i < a_p.who.size(); ++i)
				if (auto* a = ActorOf(a_p.who[i]); a && a->IsDead() && !a_p.who[i].dead) {
					a_p.who[i].dead = true;
					SKSE::log::info("NamedParties: {} of {} is dead", a_p.who[i].name, a_p.board);
				}
		}

		// once a month, now and then, one of the crew leaves and another is drawn, out of sight (never the leader). A party's
		// first month is never rolled, and a member placed on this Tick is never the one to leave (2026-12-02: a save with no
		// named parties yet made all seven on the first beat after the load, and the same beat's first roll sent away
		// Ugruma, placed a moment before: a CTD in the engine's movement code on the deleted actor)
		void Rotate(Party& a_p)
		{
			const int month = Today() / std::max(1, g_monthDays);
			if (a_p.rotatedMonth == month || a_p.stage != kOff || a_p.who.size() < 2) return;
			const bool first = a_p.rotatedMonth < 0;
			a_p.rotatedMonth = month;
			if (first || !Chance(g_rotatePercent)) return;
			const auto i = std::uniform_int_distribution<std::size_t>(1, a_p.who.size() - 1)(g_rng);
			if (a_p.who[i].madeTick == g_tick) return;
			if (auto* a = ActorOf(a_p.who[i]); a && !a->Is3DLoaded()) {
				SKSE::log::info("NamedParties: {} leaves {}", a_p.who[i].name, a_p.board);
				LetGo(a);
				a_p.who[i].ref = 0;
				Draw(a_p, i);
			}
		}

		int  Week() { return Today() / 7; }
		int  g_forcedVisit = -1;   // DevBench: this party's visit due now, whatever the day
		// the week's hall visits: one party always, a second and a third by chance (extraVisits, scaled by Random Adventurers;
		// none at all at 0%), each on a day of its own, the parties taken in turn from week to week. Drawn from the week's
		// number, so the same plan holds across loads
		std::vector<std::pair<Party*, int>> WeekVisits()
		{
			std::vector<std::pair<Party*, int>> out;
			const int pct = Visitors::Percent();
			if (g_parties.empty() || pct <= 0) return out;
			const int    w = Week();
			std::mt19937 rng(static_cast<std::uint32_t>(w) * 2654435761u + 0xA6u);
			int          count = 1;
			for (const int extra : g_extraVisits)
				if (std::uniform_int_distribution<int>(0, 99)(rng) < extra * pct / 100) ++count;
			std::vector<int> days{ (w * 3) % 7 };
			for (int d = 0; d < 7; ++d)
				if (d != days[0]) days.push_back(d);
			std::shuffle(days.begin() + 1, days.end(), rng);
			for (std::size_t k = 0; k < g_parties.size() && static_cast<int>(out.size()) < count; ++k) {
				auto& p = g_parties[(static_cast<std::size_t>(w) + k) % g_parties.size()];
				if (!Disbanded(p)) out.emplace_back(&p, w * 7 + days[out.size()]);
			}
			return out;
		}
		// the visit due today, if any (DevBench's forced one first)
		Party* VisitParty()
		{
			if (g_parties.empty()) return nullptr;
			if (g_forcedVisit >= 0 && g_forcedVisit < static_cast<int>(g_parties.size())) return &g_parties[static_cast<std::size_t>(g_forcedVisit)];
			for (auto& [p, day] : WeekVisits())
				if (day == Today()) return p;
			return nullptr;
		}
		// through the visit's hours, once that week, while the party is not elsewhere on the stage
		bool VisitNow(const Party& a_p)
		{
			const int w = Week();
			if (g_forcedVisit >= 0) return a_p.stage == kOff && a_p.visitedWeek != w;
			const float h = Hour();
			return h >= static_cast<float>(g_hallFrom) && h < static_cast<float>(g_hallTo) && a_p.visitedWeek != w && a_p.stage == kOff;
		}

		// where the player is, and what that puts on the stage: inside tonight's inn of an evening, the party there; on their
		// hold's roads by day, once a day, the party ahead of them walking to tonight's inn (MeetOnRoad)
		void Play(Party& a_p, RE::PlayerCharacter* a_pc)
		{
			auto* cell = a_pc->GetParentCell();
			if (!cell) return;
			auto* inn = InnTonight(a_p);
			auto* center = CenterOf(inn);
			// on the stage in the save, but every one of them disabled since (a load elsewhere took them away): off it
			if (a_p.stage != kOff && std::ranges::all_of(Living(a_p), [](RE::Actor* a) { return a->IsDisabled(); })) {
				a_p.stage = kOff;
				a_p.offWait = 0;
				return;
			}
			switch (a_p.stage) {
			case kRoad:
				{
					const auto who = Living(a_p);
					auto*      dest = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_p.dest);
					if (!who.empty() && dest && who.front()->GetPosition().GetDistance(dest->GetPosition()) < kArrive && Visitors::StepOf(who.front()) == kWalk)
						for (auto* a : who) Visitors::SetStepOf(a, kStay);
					// (a watch: the leader loaded, walking and making no headway for two minutes; said once a walk)
					if (!who.empty() && dest && Visitors::StepOf(who.front()) == kWalk) {
						struct Headway { RE::NiPoint3 from; std::chrono::steady_clock::time_point at; RE::FormID dest = 0; bool said = false; };
						static std::unordered_map<std::string, Headway> walks;
						auto&      hw = walks[a_p.board];
						auto*      lead = who.front();
						const auto now = std::chrono::steady_clock::now();
						if (hw.dest != a_p.dest || !lead->Is3DLoaded() || lead->GetPosition().GetDistance(hw.from) >= 256.0f) {
							if (hw.dest != a_p.dest) hw.said = false;
							hw = { lead->GetPosition(), now, a_p.dest, hw.said };
						} else if (!hw.said && now - hw.at >= std::chrono::minutes(2)) {
							hw.said = true;
							const auto* pkg = lead->GetCurrentPackage();
							SKSE::log::warn("NamedParties: {} have made no headway for 2 minutes: {:08X} at ({:.0f}, {:.0f}, {:.0f}), {:.0f} from {:08X}, package {:08X}{}", a_p.board,
								lead->GetFormID(), lead->GetPositionX(), lead->GetPositionY(), lead->GetPositionZ(), lead->GetPosition().GetDistance(dest->GetPosition()), a_p.dest,
								pkg ? pkg->GetFormID() : 0u, lead->IsInCombat() ? " (in combat)" : "");
						}
					}
					// the day's stop (a town or village of their hold): from the afternoon on, on to tonight's inn
					if (dest && center && dest != center && Hour() >= kStopLeave) {
						Stage(a_p, kRoad, center);
						for (std::size_t i = 0; i < who.size(); ++i) Visitors::SetStepOf(who[i], i == 0 ? kWalk : kFollow);
						SKSE::log::info("NamedParties: {} leave {} for {}", a_p.board, dest->GetName(), inn ? inn->GetName() : "their inn");
					}
					const bool seen = std::ranges::any_of(who, [&](RE::Actor* a) { return Seen(a_pc, a); });
					const bool close = std::ranges::any_of(who, [&](RE::Actor* a) {
						return a->GetWorldspace() == a_pc->GetWorldspace() && a->GetPosition().GetDistance(a_pc->GetPosition()) < kGone;
					});
					if (who.empty() || (!seen && !close)) Off(a_p);
					return;
				}
			case kInn:
				{
					const auto who = Living(a_p);
					const bool here = cell->IsInteriorCell() && inn && Within(cell->GetLocation(), inn);
					const bool seen = std::ranges::any_of(who, [&](RE::Actor* a) { return Seen(a_pc, a); });
					if (who.empty() || ((!here || !Night()) && !seen)) Off(a_p);
					return;
				}
			case kHall:
				return;   // Visitors.cpp runs the visit; OffStage ends it
			default:
				break;
			}
			if (Disbanded(a_p)) return;
			// the inn, of an evening, on the nights they stay there (innPercent): there when the player is in (made at the inn's
			// center, out of sight if it is in view)
			if (Night() && AtInnTonight(a_p) && cell->IsInteriorCell() && inn && center && Within(cell->GetLocation(), inn) && center->GetParentCell() == cell) {
				const float d = center->GetPosition().GetDistance(a_pc->GetPosition());
				bool        los = false;
				if (d > 1500.0f || !a_pc->HasLineOfSight(center, los)) {
					On(a_p, center, center, kInn, false);
					SKSE::log::info("NamedParties: {} at {} for the night", a_p.board, inn->GetName());
				}
				return;
			}
			// (the road is MeetOnRoad's: an outcome of the road encounters' roll)
		}

		// by day, once a day, while the player travels their hold: may they be the road's encounter now?
		bool OnRoadToday(const Party& a_p, RE::PlayerCharacter* a_pc, RE::BGSLocation* a_hold)
		{
			auto* cell = a_pc->GetParentCell();
			if (!cell || cell->IsInteriorCell() || !a_hold || a_hold->GetFormID() != a_p.hold) return false;
			if (Disbanded(a_p) || a_p.stage != kOff || Night() || a_p.metDay == Today() || !CenterOf(InnTonight(a_p))) return false;
			return !(VisitParty() == &a_p && VisitNow(a_p));   // the hall's day
		}

		// the day's stop: one of their hold's towns and villages (named_parties.json "stops"), in turn from day to day; its
		// center marker, out on Skyrim's own map (a walled city's is in a world of its own: none that day)
		RE::TESObjectREFR* StopToday(const Party& a_p)
		{
			if (a_p.stops.empty()) return nullptr;
			const auto i = (static_cast<std::size_t>(Today()) + static_cast<std::size_t>(&a_p - g_parties.data())) % a_p.stops.size();
			auto*      c = CenterOf(RE::TESForm::LookupByID<RE::BGSLocation>(a_p.stops[i]));
			auto*      cell = c ? c->GetParentCell() : nullptr;
			auto*      ws = cell && cell->IsExteriorCell() ? cell->GetRuntimeData().worldSpace : nullptr;
			return ws && ws->GetFormID() == 0x00003C ? c : nullptr;
		}

		// the road encounters' roll came up in their hold: they come up the road ahead, walking to the day's stop (met before
		// kStopBy) or to tonight's inn
		bool MeetOnRoad(Party& a_p)
		{
			auto* inn = InnTonight(a_p);
			auto* center = CenterOf(inn);
			auto* marker = Roads::MarkerOnRoad();
			if (!marker || !center) return false;
			auto* stop = Hour() < kStopBy ? StopToday(a_p) : nullptr;
			a_p.metDay = Today();
			On(a_p, marker, stop ? stop : center, kRoad, true);
			Visitors::Unmake(marker);
			SKSE::log::info("NamedParties: {} on the road in their hold, walking to {}", a_p.board,
				stop ? stop->GetName() : inn ? inn->GetName() : "their inn");
			return true;
		}

		Party* PartyOf(RE::Actor* a_actor, std::size_t* a_slot = nullptr)
		{
			if (!a_actor) return nullptr;
			const auto id = a_actor->GetFormID();
			for (auto& p : g_parties)
				for (std::size_t i = 0; i < p.who.size(); ++i)
					if (p.who[i].ref == id) {
						if (a_slot) *a_slot = i;
						return &p;
					}
			return nullptr;
		}
	}

	void LoadConfig()
	{
		std::lock_guard l(g_lock);
		g_parties.clear();
		try {
			std::ifstream f(kTablePath);
			if (!f) {
				SKSE::log::warn("NamedParties: no {}: the named parties stay off the world", kTablePath);
				return;
			}
			const auto j = nlohmann::json::parse(f, nullptr, true, true);
			g_monthDays = j.value("rotation", nlohmann::json::object()).value("monthDays", 30);
			g_rotatePercent = j.value("rotation", nlohmann::json::object()).value("percent", 10);
			g_replaceDeadPercent = j.value("replaceDeadPercent", 50);
			g_roadPercent = j.value("roadPercent", 25);
			g_hallFrom = j.value("hallVisit", nlohmann::json::object()).value("fromHour", 8);
			g_hallTo = j.value("hallVisit", nlohmann::json::object()).value("toHour", 20);
			g_extraVisits = j.value("hallVisit", nlohmann::json::object()).value("extraVisits", std::vector<int>{ 40, 15 });
			g_nightFrom = j.value("night", nlohmann::json::object()).value("fromHour", 18);
			g_nightTo = j.value("night", nlohmann::json::object()).value("toHour", 8);
			g_innPercent = j.value("night", nlohmann::json::object()).value("innPercent", 33);
			for (auto& v : j.value("parties", nlohmann::json::array())) {
				Party p;
				p.id = v.value("id", std::string());
				p.board = v.value("board", std::string());
				p.leaderName = v.value("leaderName", std::string());
				p.leader = Hex(v.value("leader", std::string()));
				p.temper = v.value("temper", 0);
				p.rank = v.value("rank", 0);
				p.alias = v.value("alias", 0u);
				p.hold = Hex(v.value("hold", std::string()));
				for (auto& s : v.value("inns", std::vector<std::string>{})) p.inns.push_back(Hex(s));
				for (auto& s : v.value("stops", std::vector<std::string>{})) p.stops.push_back(Hex(s));
				for (auto& slot : v.value("crew", nlohmann::json::array())) {
					std::vector<RE::FormID> ids;
					for (auto& s : slot) ids.push_back(Hex(s.get<std::string>()));
					p.crew.push_back(std::move(ids));
				}
				g_parties.push_back(std::move(p));
			}
			SKSE::log::info("NamedParties: {} parties", g_parties.size());
		} catch (const std::exception& e) {
			SKSE::log::error("NamedParties: {}: {}", kTablePath, e.what());
			g_parties.clear();
		}
	}

	void Tick()
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (g_parties.empty() || !pc || !pc->Is3DLoaded() || !Hall<RE::TESFaction>(kNamedFaction) || Guild::Dormant()) return;
		// nothing made, moved or taken away while a loading screen is up or in the seconds after one closes (Visitors' rule
		// for taking away, which never covered making)
		if (!Visitors::IsSettled()) return;
		++g_tick;
		for (auto& p : g_parties) {
			Ensure(p);
			Deaths(p);
			if (p.disbanded) {
				// the crew leave the world, once out of sight
				for (std::size_t i = 1; i < p.who.size(); ++i)
					if (auto* a = ActorOf(p.who[i]); a && !a->IsDead() && !Seen(pc, a)) {
						LetGo(a);
						p.who[i].ref = 0;
						p.who[i].record = 0;
					}
				if (p.stage == kRoad || p.stage == kInn) p.stage = kOff;
				continue;
			}
			Rotate(p);
			Play(p, pc);
		}
		// a road encounter is due (Roads::Tick, earlier on this beat): in a named party's hold, not met today, one time in
		// four (roadPercent) it is them; otherwise it is left to a group
		if (Roads::NamedAsked()) {
			auto* hold = Roads::HoldOfPlayer();
			bool  met = false;
			for (auto& p : g_parties)
				if (OnRoadToday(p, pc, hold)) {
					met = Chance(g_roadPercent) && MeetOnRoad(p);
					break;
				}
			Roads::NamedAnswer(met);
		}
	}

	void OnGameLoaded()
	{
		std::lock_guard l(g_lock);
		for (auto& p : g_parties)
			for (auto& m : p.who) Apply(m);
		// references the save holds of named actors no party keeps alive (rotated out or a disbanded party's crew before
		// LetGo, a dead one's body taken away): off the stage, so the named faction kept them from Visitors' deletion at this
		// load. Let go now: deleted at the next
		auto* f = Hall<RE::TESFaction>(kNamedFaction);
		if (!f) return;
		const auto kept = [](RE::FormID a_id) {
			return std::ranges::any_of(g_parties, [&](const Party& p) { return std::ranges::any_of(p.who, [&](const Member& m) { return m.ref == a_id && !m.dead; }); });
		};
		std::vector<RE::Actor*> stale;
		{
			const auto& [map, lock] = RE::TESForm::GetAllForms();
			const RE::BSReadLockGuard rl{ lock.get() };
			if (map)
				for (auto& [id, form] : *map)
					if (id >= 0xFF000000)
						if (auto* a = form ? form->As<RE::Actor>() : nullptr; a && !a->IsDeleted() && a->IsDisabled() && !a->Is3DLoaded() && a->IsInFaction(f) && !kept(id))
							stale.push_back(a);
		}
		for (auto* a : stale) LetGo(a);
		if (!stale.empty()) SKSE::log::info("NamedParties: {} named actor(s) no party keeps let go (deleted at the next load)", stale.size());
	}

	bool IsNamed(RE::Actor* a_actor)
	{
		auto* f = Hall<RE::TESFaction>(kNamedFaction);
		return a_actor && f && a_actor->IsInFaction(f);
	}

	bool IsLeader(RE::Actor* a_actor) { return !LeaderOf(a_actor).empty(); }

	std::string LeaderOf(RE::Actor* a_actor)
	{
		// (no lock: the leaders' records are fixed once the table is read; Recruit asks from under its own lock)
		auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
		if (!base) return {};
		const auto it = std::ranges::find_if(g_parties, [&](const Party& p) { auto* npc = Hall<RE::TESNPC>(p.leader); return npc && npc == base; });
		return it != g_parties.end() ? it->id : std::string();
	}

	void Leave(RE::Actor* a_actor)
	{
		// out of the named faction now (so Visitors takes the reference away as any adventurer's); the party's slot emptied
		// on the next task, outside the recruiting's lock: as a dead member's, filled at a later meeting by chance
		if (!a_actor) return;
		if (auto* f = Hall<RE::TESFaction>(kNamedFaction)) a_actor->RemoveFromFaction(f);
		SKSE::GetTaskInterface()->AddTask([id = a_actor->GetFormID()] {
			std::lock_guard l(g_lock);
			for (auto& p : g_parties)
				for (std::size_t i = 1; i < p.who.size(); ++i)
					if (p.who[i].ref == id) {
						SKSE::log::info("NamedParties: {} leaves {} to follow the player", p.who[i].name, p.board);
						p.who[i].ref = 0;
						p.who[i].dead = true;
					}
		});
	}

	std::string NameOf(RE::Actor* a_actor)
	{
		std::lock_guard l(g_lock);
		auto* p = PartyOf(a_actor);
		return p ? p->board : std::string();
	}

	void OffStage(RE::Actor* a_actor)
	{
		std::lock_guard l(g_lock);
		if (!a_actor) return;
		if (Visitors::WithPlayer(a_actor) != Visitors::With::kNo) return;   // (Visitors lets go of them instead)
		Visitors::SetStepOf(a_actor, 0);
		Visitors::NoGuildCrimes(a_actor);
		a_actor->Disable();
		auto* p = PartyOf(a_actor);
		if (!p) return;
		if (std::ranges::all_of(Living(*p), [](RE::Actor* a) { return a->IsDisabled(); })) {
			if (p->stage != kOff) SKSE::log::info("NamedParties: {} off the stage", p->board);
			p->stage = kOff;
		}
	}

	bool HallVisitDue()
	{
		std::lock_guard l(g_lock);
		{   // (once a week: the week's visits, or why none; asked on every hall beat)
			static int saidWeek = -1;
			if (const int w = Week(); w != saidWeek) {
				saidWeek = w;
				std::string visits;
				for (auto& [q, day] : WeekVisits()) visits += fmt::format("{}{} on day {}", visits.empty() ? "" : ", ", q->board, day);
				SKSE::log::info("NamedParties: week {}'s hall visits: {}", w,
					!visits.empty() ? visits : g_parties.empty() ? std::string("none (no named parties)") : Visitors::Percent() <= 0 ? std::string("none (Random Adventurers 0%)")
					                                                                                                     : std::string("none (every party disbanded)"));
			}
		}
		auto* p = VisitParty();
		if (p && VisitNow(*p) && Living(*p).empty()) {   // (the day's party has nobody living: said once)
			static const Party* said = nullptr;
			if (std::exchange(said, p) != p) SKSE::log::info("NamedParties: {}'s hall visit is due, but none of them is living", p->board);
		}
		return p && VisitNow(*p) && !Living(*p).empty();
	}

	std::vector<RE::Actor*> HallVisitStart()
	{
		std::lock_guard l(g_lock);
		auto* p = VisitParty();
		if (!p || !VisitNow(*p)) return {};
		auto who = Living(*p);
		if (who.empty()) return {};
		p->visitedWeek = Week();
		p->stage = kHall;
		g_forcedVisit = -1;
		SKSE::log::info("NamedParties: {} visit the Guild Hall ({} of them)", p->board, who.size());
		return who;
	}

	void LeaderCardHandedIn(RE::Actor* a_leader)
	{
		std::lock_guard l(g_lock);
		std::size_t slot = 99;
		auto*       p = PartyOf(a_leader, &slot);
		if (!p || slot != 0) return;
		LeaderBoard::Disband(p->board, true);
		SKSE::log::info("NamedParties: {}'s leader's card handed in: the board reads them killed in action", p->board);
	}

	nlohmann::json Save()
	{
		std::lock_guard l(g_lock);
		auto out = nlohmann::json::object();
		for (auto& p : g_parties) {
			auto who = nlohmann::json::array();
			for (auto& m : p.who)
				who.push_back({ { "record", m.record }, { "ref", m.ref }, { "name", m.name }, { "level", m.level }, { "dead", m.dead } });
			out[p.id] = { { "who", who }, { "disbanded", p.disbanded }, { "stage", p.stage }, { "met", p.metDay }, { "visited", p.visitedWeek },
				{ "rotated", p.rotatedMonth }, { "dest", p.dest } };
		}
		return out;
	}

	void Load(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_lock);
		for (auto& p : g_parties) {
			p.who.clear();
			p.disbanded = false;
			p.stage = kOff;
			p.metDay = p.visitedWeek = p.rotatedMonth = -1;
			p.dest = 0;
			if (!a_j.is_object() || !a_j.contains(p.id)) continue;
			const auto& v = a_j.at(p.id);
			for (auto& m : v.value("who", nlohmann::json::array())) {
				Member x;
				x.record = m.value("record", 0u);
				x.ref = m.value("ref", 0u);
				x.name = m.value("name", std::string());
				x.level = m.value("level", 1);
				x.dead = m.value("dead", false);
				p.who.push_back(std::move(x));
			}
			if (!p.who.empty() && p.who.size() != 1 + p.crew.size()) p.who.resize(1 + p.crew.size());
			p.disbanded = v.value("disbanded", false);
			p.stage = v.value("stage", 0);
			p.metDay = v.value("met", -1);
			p.visitedWeek = v.value("visited", -1);
			p.rotatedMonth = v.value("rotated", -1);
			p.dest = v.value("dest", 0u);
		}
	}

	void Revert()
	{
		std::lock_guard l(g_lock);
		for (auto& p : g_parties) {
			p.who.clear();
			p.disbanded = false;
			p.stage = kOff;
			p.metDay = p.visitedWeek = p.rotatedMonth = -1;
			p.dest = 0;
		}
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		static constexpr const char* kStage[] = { "off", "on the road", "at the inn", "at the Guild Hall" };
		std::string visits;
		for (auto& [p, day] : WeekVisits()) visits += fmt::format("{}{} on day {}", visits.empty() ? "" : ", ", p->board, day);
		std::string out = fmt::format("day {} (week {}), hour {:.1f}; this week's hall visits: {}; today's: {}", Today(), Week(), Hour(), visits.empty() ? "none" : visits,
			VisitParty() ? VisitParty()->board : "none");
		for (auto& p : g_parties) {
			out += fmt::format("\n{}: {}{}, tonight {} (there tonight: {})", p.board, Disbanded(p) ? "disbanded, " : "", kStage[std::clamp(p.stage, 0, 3)],
				InnTonight(p) ? InnTonight(p)->GetName() : "?", AtInnTonight(p) ? "yes" : "no");
			for (std::size_t i = 0; i < p.who.size(); ++i) {
				auto* a = ActorOf(p.who[i]);
				out += fmt::format("\n   {} {} {:08X} level {}{}{}", i == 0 ? "leader" : "crew", i == 0 ? p.leaderName : p.who[i].name, p.who[i].ref, p.who[i].level,
					p.who[i].dead || (a && a->IsDead()) ? " DEAD" : "", a && !a->IsDisabled() ? " (on the stage)" : "");
			}
		}
		return out;
	}

	std::string DebugMeet(int a_party, int a_where)
	{
		std::lock_guard l(g_lock);
		if (a_party < 0 || a_party >= static_cast<int>(g_parties.size())) return "no such party";
		auto& p = g_parties[static_cast<std::size_t>(a_party)];
		Ensure(p);
		if (Disbanded(p)) return p.board + " is disbanded";
		if (a_where == 1) {
			// the visit due now: this party's, at the hall's next arrival (the player in the main hall)
			Off(p);
			p.visitedWeek = -1;
			g_forcedVisit = a_party;
			return p.board + "'s hall visit due now";
		}
		Off(p);
		auto* marker = Roads::MarkerOnRoad();
		if (!marker) return "no place on a road out of sight";
		auto* center = CenterOf(InnTonight(p));
		p.metDay = Today();
		On(p, marker, center ? center : marker, kRoad, center != nullptr);
		Visitors::Unmake(marker);
		return p.board + " on the road ahead";
	}
}
