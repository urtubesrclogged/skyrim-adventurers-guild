// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Visitors.h"

#include "GuildHall.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <random>
#include <vector>

namespace AG::Visitors
{
	namespace
	{
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		// npcgen's "visiting adventurers" block (0x9E00-0x9E7F, the hall session's grant, 2026-11-20), in its order: the
		// visitor faction, the step faction, the eight steps' packages, the base
		constexpr RE::FormID kVisitorFaction = 0x9E00, kStepFaction = 0x9E01, kBase = 0x9E0A;
		// the hall's own refs (its ledger keeps their IDs): the main cell, the front door's two halves, the Guild Board's
		// three reading spots, the clerks and their lean markers behind the counter
		constexpr RE::FormID kMainCell = 0x000908, kFrontDoorIn = 0x001835, kFrontDoorOut = 0x0019C2;
		constexpr std::array<RE::FormID, 3> kBoardSpots{ 0x000E20, 0x000E21, 0x000E22 };
		constexpr RE::FormID kClerkDay = 0x008001, kClerkEve = 0x00800F, kClerkDayLean = 0x000CA5, kClerkEveLean = 0x000CA6;
		// where each step is done: the customer's lean spots facing the clerks (the hall session's 93ef9b6) and the tavern
		constexpr RE::FormID kCounterDaySpot = 0x002334, kCounterEveSpot = 0x002335, kTavernSpot = 0x000C8A;

		// the steps (the step faction's rank picks the package): 1-3 a board spot, 4 and 5 the counter facing the day and
		// the evening clerk, 6 a meal, 7 the tavern, 8 the way out
		enum Step : std::int8_t { kBoard1 = 1, kCounterDay = 4, kCounterEve = 5, kEat = 6, kTavern = 7, kLeave = 8 };

		constexpr int   kMax = 4;              // never more than four visitors in the hall 
		constexpr float kFirstHour = 7.0f, kLastHour = 22.0f;   // they come in by day and evening, not at night

		// the hall's day: a few in the morning for the board and the counter, one or two at a time
		// through the day, and three or four in the evening, mostly in the tavern; the evening's all gone by about midnight
		enum Part : std::int8_t { kNone = 0, kMorning = 1, kDay = 2, kEvening = 3 };
		constexpr float kDayFrom = 12.0f, kEveningFrom = 18.0f;
		Part PartOf(float a_hour)
		{
			if (a_hour < kFirstHour || a_hour >= kLastHour) return kNone;
			return a_hour < kDayFrom ? kMorning : a_hour < kEveningFrom ? kDay : kEvening;
		}
		constexpr float kSeen = 2500.0f;       // nearer than this and in the player's line of sight: not taken away now
		// visitors make way for the player (the hall should feel alive without getting in the way):
		// nobody goes to the board or the counter while the player is within this of it, and one already there moves on;
		// nobody comes in at the front door while the player is within kDoorClear of where they would appear
		constexpr float kYield = 300.0f, kDoorClear = 500.0f;

		struct Visitor
		{
			RE::ActorHandle actor;
			std::int8_t     step = 0;
			float           until = 0.0f;  // game hours: when this step ends (or, before they get there, when they give up the walk)
			float           stay = 0.0f;   // how long the step lasts once they are there
			bool            there = true;  // at the step's spot: its time runs from arriving, not from setting off
			int             party = 0;     // the visit it came with (a party shares one), 0 for none yet
			bool            leader = true;
			Part            part = kDay;   // the part of the day they came in: what they come for
		};

		std::mutex           g_lock;
		std::vector<Visitor> g_visitors;
		std::atomic<bool>    g_on = true;
		float                g_nextArrival = -1.0f;   // game hours: when the next one may come in (unset while the player is out)
		int                  g_target = 0;            // how many the hall holds in this part of the day
		int                  g_targetOf = -1;         // the day and part that number was picked for
		float                g_lastTick = -1.0f;
		int                  g_nextParty = 1;
		std::mt19937         g_rng{ std::random_device{}() };

		float Hours()
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? cal->GetHoursPassed() : 0.0f;
		}
		float Between(float a_lo, float a_hi) { return std::uniform_real_distribution<float>(a_lo, a_hi)(g_rng); }

		template <class T>
		T* Hall(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kPlugin) ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
		}

		RE::TESObjectCELL* MainCell() { return Hall<RE::TESObjectCELL>(kMainCell); }

		bool InMainHall(RE::TESObjectREFR* a_ref)
		{
			auto* cell = MainCell();
			return cell && a_ref && a_ref->GetParentCell() == cell;
		}

		// in the player's sight now: near and in line of sight (Crowded Streets' rule: nobody appears or vanishes in view)
		bool Seen(RE::Actor* a_actor)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (!pc || !a_actor || !a_actor->Is3DLoaded() || a_actor->GetParentCell() != pc->GetParentCell()) return false;
			if (pc->GetPosition().GetDistance(a_actor->GetPosition()) > kSeen) return false;
			bool unused = false;
			return pc->HasLineOfSight(a_actor, unused);
		}

		// (2026-11-25, a crash in the hall: a visitor's movement update ran on an actor already freed, FormID 0) taken away
		// in two parts, as vanilla's Disable() and Delete() are: disabled now, deleted on a later beat. Deleted at once, inside
		// the task pass this beat runs in, a created actor that nothing persists is freed while the engine still holds work
		// queued for it (the movement messages from being placed, or from a package re-evaluated).
		struct Doomed
		{
			RE::ObjectRefHandle ref;
			int                 beat = 0;   // the beat it was disabled on
		};
		std::mutex          g_doomLock;    // (its own: Remove runs with g_lock held and without it, from Roads)
		std::vector<Doomed> g_doomed;
		int                 g_beat = 0;
		constexpr int       kDoomBeats = 2;   // beats between the disable and the delete (about ten seconds)

		void Remove(RE::TESObjectREFR* a_ref)
		{
			if (!a_ref) return;
			a_ref->Disable();
			const auto h = a_ref->GetHandle();
			std::lock_guard l(g_doomLock);
			if (std::ranges::none_of(g_doomed, [&](const Doomed& d) { return d.ref == h; })) g_doomed.push_back({ h, g_beat });
		}

		// each beat: a reference disabled two beats ago or more, its 3D gone, is deleted; one still drawn waits for the next
		void DeleteDoomed()
		{
			std::lock_guard l(g_doomLock);
			++g_beat;
			std::erase_if(g_doomed, [](Doomed& d) {
				auto r = d.ref.get();
				if (!r || r->IsDeleted()) return true;
				if (g_beat - d.beat < kDoomBeats) return false;
				if (!r->IsDisabled()) {   // (enabled again since: disabled again, and its wait starts over)
					r->Disable();
					d.beat = g_beat;
					return false;
				}
				if (r->Is3DLoaded()) return false;
				r->SetDelete(true);
				return true;
			});
		}

		// a step's time counts from arriving at its spot (in a test: a five-minute stop at the counter ended on
		// the walk there, so the first visitor never reached it); a walk that takes longer than this is given up
		constexpr float kWalkLimit = 0.5f;

		void SetStep(Visitor& a_v, std::int8_t a_step, float a_lo, float a_hi)
		{
			a_v.step = a_step;
			a_v.stay = Between(a_lo, a_hi);
			a_v.there = a_step == kLeave;
			a_v.until = Hours() + (a_v.there ? a_v.stay : kWalkLimit);
			auto  a = a_v.actor.get();
			auto* f = Hall<RE::TESFaction>(kStepFaction);
			if (!a || !f) return;
			a->AddToFaction(f, a_step);
			a->EvaluatePackage(true, false);
		}

		// anyone (a resident, the player, another visitor) standing at a spot now, or a visitor on their way to it
		bool Taken(RE::TESObjectREFR* a_spot, std::int8_t a_step)
		{
			if (!a_spot) return true;
			for (auto& v : g_visitors)
				if (v.step == a_step) return true;
			if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc && pc->GetPosition().GetDistance(a_spot->GetPosition()) < 60.0f) return true;
			if (auto* pl = RE::ProcessLists::GetSingleton())
				for (auto& h : pl->highActorHandles)
					if (auto a = h.get(); a && a->GetParentCell() == a_spot->GetParentCell() && a->GetPosition().GetDistance(a_spot->GetPosition()) < 60.0f) return true;
			return false;
		}

		// the spot a step is done at, and how near counts as there
		std::pair<RE::TESObjectREFR*, float> SpotOf(std::int8_t a_step)
		{
			if (a_step >= kBoard1 && a_step < kCounterDay) return { Hall<RE::TESObjectREFR>(kBoardSpots[a_step - kBoard1]), 120.0f };
			if (a_step == kCounterDay) return { Hall<RE::TESObjectREFR>(kCounterDaySpot), 120.0f };
			if (a_step == kCounterEve) return { Hall<RE::TESObjectREFR>(kCounterEveSpot), 120.0f };
			if (a_step == kEat || a_step == kTavern) return { Hall<RE::TESObjectREFR>(kTavernSpot), 450.0f };
			return { nullptr, 0.0f };
		}

		bool PlayerNear(RE::TESObjectREFR* a_spot, float a_within)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			return pc && a_spot && pc->GetParentCell() == a_spot->GetParentCell() && pc->GetPosition().GetDistance(a_spot->GetPosition()) < a_within;
		}
		// the Guild Board, by its middle reading spot (in front of the board), and the counter by the clerk's lean marker
		bool PlayerAtBoard() { return PlayerNear(Hall<RE::TESObjectREFR>(kBoardSpots[1]), kYield); }
		bool PlayerAtCounter(std::int8_t a_step) { return PlayerNear(Hall<RE::TESObjectREFR>(a_step == kCounterDay ? kClerkDayLean : kClerkEveLean), kYield); }

		// the clerk on shift: at her lean marker behind the counter (her shift's lean package holds her there)
		std::int8_t CounterStep()
		{
			auto on = [](RE::FormID a_clerk, RE::FormID a_lean) {
				auto* a = Hall<RE::Actor>(a_clerk);   // a placed NPC is an ACHR: LookupForm<TESObjectREFR> never returns it
				auto* m = Hall<RE::TESObjectREFR>(a_lean);
				return a && m && !a->IsDead() && a->GetParentCell() == m->GetParentCell() && a->GetPosition().GetDistance(m->GetPosition()) < 80.0f;
			};
			if (on(kClerkDay, kClerkDayLean)) return kCounterDay;
			if (on(kClerkEve, kClerkEveLean)) return kCounterEve;
			return 0;
		}

		// the next step after a_v's current one, with how long it lasts (game hours)
		void Advance(Visitor& a_v)
		{
			switch (a_v.step) {
			case 0:
				// a party's others go straight to the tavern while the leader sees to the board and the counter; of an
				// evening, most come for the tavern only (one in four reads the board first)
				if (!a_v.leader || (a_v.part == kEvening && std::uniform_int_distribution<int>(1, 4)(g_rng) != 1)) return SetStep(a_v, kEat, 0.75f, 1.25f);
				// the side spots first, so the middle one, square in front of the board, stays the player's
				if (!PlayerAtBoard())
					for (const std::size_t i : { 0u, 2u, 1u })
						if (!Taken(Hall<RE::TESObjectREFR>(kBoardSpots[i]), static_cast<std::int8_t>(kBoard1 + i))) return SetStep(a_v, static_cast<std::int8_t>(kBoard1 + i), 0.2f, 0.4f);
				[[fallthrough]];
			case 1:
			case 2:
			case 3:
				// a short stop (5-9 game minutes, under half a minute at the usual timescale): the counter is the player's
				if (auto c = CounterStep(); c && !PlayerAtCounter(c) && std::ranges::none_of(g_visitors, [&](const Visitor& o) { return o.step == c; })) return SetStep(a_v, c, 0.08f, 0.15f);
				[[fallthrough]];
			case kCounterDay:
			case kCounterEve:
				// a morning's visitor came for the board and the counter only
				if (a_v.part == kMorning) return SetStep(a_v, kLeave, 0.75f, 0.75f);
				return SetStep(a_v, kEat, 0.75f, 1.25f);
			case kEat:
				// of an evening they sit on (two to three hours in the tavern with the meal), and are gone by about midnight
				if (a_v.part == kEvening) {
					SetStep(a_v, kTavern, 1.25f, 2.0f);
					if (auto* cal = RE::Calendar::GetSingleton()) {
						const float hour = cal->GetHour();
						a_v.stay = std::min(a_v.stay, hour >= kDayFrom ? std::max(0.25f, 24.0f - hour) : 0.25f);   // (past midnight: soon)
					}
					return;
				}
				return SetStep(a_v, kTavern, 1.0f, 2.5f);
			case kTavern:
				// a party leaves together, when its leader does
				if (!a_v.leader) { a_v.until = Hours() + 0.25f; return; }
				for (auto& o : g_visitors)
					if (o.party == a_v.party && &o != &a_v && o.step < kLeave) SetStep(o, kLeave, 0.75f, 0.75f);
				return SetStep(a_v, kLeave, 0.75f, 0.75f);
			default:
				a_v.until = Hours() + 0.25f;  // on the way out: the leaving check below takes them
			}
		}

		// no spell with an area (a fireball in the tavern), as Adventurers and Travelers' visitors killed townsfolk with
		void Disarm(RE::Actor* a_actor)
		{
			auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
			auto* list = npc ? npc->actorEffects : nullptr;
			if (!list || !list->spells) return;
			std::vector<RE::SpellItem*> wide;
			for (std::uint32_t i = 0; i < list->numSpells; ++i)
				if (auto* s = list->spells[i])
					if (std::ranges::any_of(s->effects, [](const RE::Effect* e) { return e && e->effectItem.area > 0; })) wide.push_back(s);
			for (auto* s : wide) a_actor->RemoveSpell(s);
		}

		// Most adventurers met are below the player, still levelled with the player. Vanilla's adventurers are 1.1 x the
		// player's level (their records' PC Level Mult); each is made with a temporary base of his own (an FF form, copied from
		// the record the leveled list picked), so his multiplier is set there: 0.35, 0.55, 0.7 or 0.9 x the player's level, 30,
		// 30, 25 and 15 in a hundred. Then the change marked for the save and the values worked out again from the new level
		// (InitValues: health, magicka, stamina and skills by his class), as the engine's setlevel ends. His gear is not rolled
		// again: ResetInventory before his 3D has loaded deletes his outfit and skips putting it back on (the engine re-dresses
		// only an actor that has 3D), and one was left wearing nothing; Enemies Respect Encounter Zones does not re-roll either.
		// The level is read from the multiplier each time, so the rank follows at once. Only the temporary base is changed,
		// never AGHallVisitor or vanilla's records.
		void Relevel(RE::Actor* a_actor, RE::TESNPC* a_record)
		{
			auto* npc = a_actor->GetActorBase();
			if (!npc || npc == a_record || !npc->IsDynamicForm() || !npc->HasPCLevelMult()) {
				SKSE::log::warn("Visitors: {:08X} not re-levelled ({})", a_actor->GetFormID(),
					!npc ? "no base" : npc == a_record ? "no base of his own" : !npc->IsDynamicForm() ? "his base is a record" : "not levelled with the player");
				return;
			}
			constexpr std::array<std::pair<float, int>, 4> kTiers{ { { 0.35f, 30 }, { 0.55f, 30 }, { 0.7f, 25 }, { 0.9f, 15 } } };
			int   roll = std::uniform_int_distribution<int>(0, 99)(g_rng);
			float mult = kTiers.back().first;
			for (const auto& [m, w] : kTiers) {
				if (roll < w) {
					mult = m;
					break;
				}
				roll -= w;
			}
			const auto was = npc->actorData.level;
			npc->actorData.level = static_cast<std::uint16_t>(mult * 1000.0f);
			npc->AddChange(RE::TESNPC::ChangeFlags::kBaseData);
			a_actor->InitValues();
			SKSE::log::info("Visitors: {:08X} at {:.2f} x the player's level (was {:.2f}): level {}", a_actor->GetFormID(), mult, was / 1000.0f, a_actor->GetLevel());
		}

		// (the hall's visitors and the road's adventurers, Roads.cpp) the adventurer made at a marker: in the visitor faction,
		// area spells gone; nullptr if the hall's plugin has no AGHallVisitor
		RE::Actor* MakeAt(RE::TESObjectREFR* a_at)
		{
			auto* base = Hall<RE::TESNPC>(kBase);
			auto* faction = Hall<RE::TESFaction>(kVisitorFaction);
			if (!a_at || !base || !faction) return nullptr;
			// no brawlers: vanilla's list has a kind that fights bare-handed in a tunic (WEBrawlerOutfit) and always looks
			// unarmed; one the list hands out is taken away at once and the list asked again
			constexpr RE::FormID kBrawlerOutfit = 0x0010555F;
			RE::Actor*           a = nullptr;
			for (int tries = 0; tries < 6 && !a; ++tries) {
				auto  made = a_at->PlaceObjectAtMe(base, false);
				auto* m = made ? made->As<RE::Actor>() : nullptr;
				if (!m) return nullptr;
				// the outfit as his own base copied it, or as the record the list picked has it
				auto brawler = [&](const RE::TESNPC* a_npc) { return a_npc && a_npc->defaultOutfit && a_npc->defaultOutfit->GetFormID() == kBrawlerOutfit; };
				const auto* lc = m->extraList.GetByType<RE::ExtraLeveledCreature>();
				if ((brawler(m->GetActorBase()) || (lc && lc->templateBase && brawler(lc->templateBase->As<RE::TESNPC>()))) && tries < 5) {
					Remove(m);
					continue;
				}
				a = m;
			}
			if (!a) return nullptr;
			Relevel(a, base);
			a->AddToFaction(faction, 0);
			Disarm(a);
			return a;
		}

		// one in at the front door, where the door's own way in puts anyone who comes through it (the outside half's
		// teleport point), with the door's sound: what an NPC coming through a load door looks like
		RE::Actor* Arrive(int a_party, bool a_leader, Part a_part)
		{
			auto* base = Hall<RE::TESNPC>(kBase);
			auto* doorIn = Hall<RE::TESObjectREFR>(kFrontDoorIn);
			auto* doorOut = Hall<RE::TESObjectREFR>(kFrontDoorOut);
			auto* faction = Hall<RE::TESFaction>(kVisitorFaction);
			const auto* tp = doorOut ? doorOut->extraList.GetByType<RE::ExtraTeleport>() : nullptr;
			if (!base || !doorIn || !faction || !tp || !tp->teleportData) {
				SKSE::log::warn("Visitors: not made: {}", !base ? "no AGHallVisitor (a hall built before the visitors)" : "the front door or its way in not found");
				return nullptr;
			}
			// placed from a marker standing at the way-in point, as vanilla's scripts PlaceAtMe from a marker: an actor's
			// position set right after it is made does not hold (in a test: SetPosition before its 3D loaded left the
			// first visitor at the door itself, off the navmesh, unable to walk)
			auto at = tp->teleportData->position;
			at.y += Between(-40.0f, 40.0f);   // a party does not stand in one spot
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(0x3B);   // XMarker
			auto  spot = dh && xmarker ? dh->CreateReferenceAtLocation(xmarker, at, tp->teleportData->rotation, doorIn->GetParentCell(), nullptr, nullptr, nullptr,
				RE::ObjectRefHandle(), true, true).get() : nullptr;
			if (!spot) {
				SKSE::log::warn("Visitors: not made: no marker at the way in");
				return nullptr;
			}
			auto* a = MakeAt(spot.get());
			Remove(spot.get());
			if (!a) return nullptr;
			if (auto* door = doorIn->GetBaseObject() ? doorIn->GetBaseObject()->As<RE::TESObjectDOOR>() : nullptr; door && door->openSound)
				if (auto* m = RE::BSAudioManager::GetSingleton()) {
					RE::BSSoundHandle h;
					if (m->GetSoundHandle(h, door->openSound)) { h.SetPosition(doorIn->GetPosition()); h.Play(); }
				}
			Visitor v;
			v.actor = a->GetHandle();
			v.party = a_party;
			v.leader = a_leader;
			v.part = a_part;
			g_visitors.push_back(v);
			Advance(g_visitors.back());
			SKSE::log::info("Visitors: {} {:08X} came in ({}{})", a->GetDisplayFullName(), a->GetFormID(), a_leader ? "leading" : "with", a_party ? fmt::format(" visit {}", a_party) : "");
			return a;
		}

		// the part of the day now (a console or DevBench visit at night counts as the day's)
		Part PartNow()
		{
			auto* cal = RE::Calendar::GetSingleton();
			const Part p = cal ? PartOf(cal->GetHour()) : kNone;
			return p == kNone ? kDay : p;
		}

		int ArriveLocked(int a_count)
		{
			const int n = std::clamp(a_count, 1, kMax - static_cast<int>(g_visitors.size()));
			if (n <= 0) return 0;
			const int party = g_nextParty++;
			int       made = 0;
			for (int i = 0; i < n; ++i)
				if (Arrive(party, i == 0, PartNow())) ++made;
			return made;
		}

		// visitors a save holds (saved mid-visit: created refs live on in the save, this list does not): taken up again on
		// the first beat in the hall, at their step, so they finish their visit and go, or are taken away with the rest
		void Adopt()
		{
			auto* cell = MainCell();
			auto* visitor = Hall<RE::TESFaction>(kVisitorFaction);
			auto* step = Hall<RE::TESFaction>(kStepFaction);
			if (!cell || !visitor || !step) return;
			cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				auto* a = a_ref ? a_ref->As<RE::Actor>() : nullptr;
				if (!a || a->IsDeleted() || a->GetFactionRank(visitor, false) < 0) return RE::BSContainer::ForEachResult::kContinue;
				if (a->IsDisabled()) {   // taken away before a save, not yet deleted: deleted now, on the beats to come
					Remove(a);
					return RE::BSContainer::ForEachResult::kContinue;
				}
				const auto h = a->GetHandle();
				if (std::ranges::any_of(g_visitors, [&](const Visitor& v) { return v.actor == h; })) return RE::BSContainer::ForEachResult::kContinue;
				Visitor v;
				v.actor = h;
				v.step = static_cast<std::int8_t>(std::clamp(a->GetFactionRank(step, false), 0, static_cast<int>(kLeave)));
				v.until = Hours() + 0.25f;
				v.party = g_nextParty++;
				v.part = PartNow();
				g_visitors.push_back(v);
				SKSE::log::info("Visitors: {:08X} taken up again at step {}", a->GetFormID(), v.step);
				return RE::BSContainer::ForEachResult::kContinue;
			});
		}

		// how many come: one, or rarely (one visit in eight) a party of two to four, as many as the hall has room for and
		// this part of the day wants
		int Size(int a_wanted)
		{
			const int room = std::min(a_wanted, kMax - static_cast<int>(g_visitors.size()));
			if (room <= 1 || std::uniform_int_distribution<int>(1, 8)(g_rng) != 1) return 1;
			return std::uniform_int_distribution<int>(2, std::min(4, room))(g_rng);
		}
	}

	void SetEnabled(bool a_on) { g_on = a_on; }

	RE::Actor* Make(RE::TESObjectREFR* a_at) { return MakeAt(a_at); }
	void       Unmake(RE::TESObjectREFR* a_ref) { Remove(a_ref); }
	void       SetStepOf(RE::Actor* a_actor, int a_step)
	{
		auto* f = Hall<RE::TESFaction>(kStepFaction);
		if (!a_actor || !f) return;
		a_actor->AddToFaction(f, static_cast<std::int8_t>(a_step));
		a_actor->EvaluatePackage(true, false);
	}
	int StepOf(RE::Actor* a_actor)
	{
		auto* f = Hall<RE::TESFaction>(kStepFaction);
		return a_actor && f ? a_actor->GetFactionRank(f, false) : -1;
	}

	// a save made with visitors in the hall holds them as created references: loaded anywhere else, they are taken away
	// (in the hall, the first beat takes them up again, Adopt); the road's own are Roads.cpp's
	void OnGameLoaded()
	{
		std::lock_guard l(g_lock);
		g_visitors.clear();
		{
			std::lock_guard d(g_doomLock);
			g_doomed.clear();   // (handles from the game before; what a save holds disabled is found again below)
		}
		auto* visitor = Hall<RE::TESFaction>(kVisitorFaction);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!visitor || !pc) return;
		const bool inHall = InMainHall(pc);
		std::vector<RE::Actor*> left, disabled;
		{
			const auto& [map, lock] = RE::TESForm::GetAllForms();
			const RE::BSReadLockGuard g{ lock.get() };
			if (map)
				for (auto& [id, form] : *map)
					if (id >= 0xFF000000)
						if (auto* a = form ? form->As<RE::Actor>() : nullptr; a && !a->IsDeleted() && a->GetFactionRank(visitor, false) >= 0) {
							// one taken away before the save (a visitor or the road's), disabled and not yet deleted: deleted on the beats to come
							if (a->IsDisabled()) {
								disabled.push_back(a);
								continue;
							}
							const int step = StepOf(a);
							if (!inHall && step >= 0 && step <= kLeave) left.push_back(a);
						}
		}
		for (auto* a : disabled) Remove(a);
		for (auto* a : left) {
			SKSE::log::info("Visitors: {:08X} left in a save outside the hall, taken away", a->GetFormID());
			Remove(a);
		}
	}

	bool IsVisitor(RE::Actor* a_actor)
	{
		auto* f = Hall<RE::TESFaction>(kVisitorFaction);
		return a_actor && f && a_actor->IsInFaction(f);
	}

	int Active()
	{
		std::lock_guard l(g_lock);
		return static_cast<int>(g_visitors.size());
	}

	int Visit(int a_count)
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!InMainHall(pc)) return 0;
		return ArriveLocked(a_count);
	}

	void SendAllOut()
	{
		std::lock_guard l(g_lock);
		for (auto& v : g_visitors)
			if (v.step != kLeave) SetStep(v, kLeave, 0.75f, 0.75f);
	}

	void Tick()
	{
		DeleteDoomed();   // (first, and with or without the hall: what was taken away is deleted on its beat)
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* cal = RE::Calendar::GetSingleton();
		if (!pc || !cal || !GuildHall::Loaded()) return;
		const float now = Hours();
		const bool  skipped = g_lastTick >= 0.0f && now - g_lastTick > 2.0f;   // a wait or a sleep: those who were here have gone
		g_lastTick = now;
		const bool inHall = GuildHall::PlayerInHall();
		static bool wasIn = false;
		if (inHall && InMainHall(pc) && (!wasIn || g_visitors.empty())) Adopt();
		wasIn = inHall;

		// the ones here: gone (dead bodies included) once the player has left the hall; out of the door, or done, once unseen
		std::erase_if(g_visitors, [&](Visitor& v) {
			auto a = v.actor.get();
			if (!a) return true;
			if (!inHall || (skipped && !Seen(a.get()))) { Remove(a.get()); return true; }
			if (a->IsDead()) return false;   // a body stays while the player is in the hall
			if (v.step == kLeave && (!InMainHall(a.get()) || now > v.until) && !Seen(a.get())) {
				SKSE::log::info("Visitors: {:08X} gone out", a->GetFormID());
				Remove(a.get());
				return true;
			}
			return false;
		});
		if (!inHall) { g_nextArrival = -1.0f; return; }

		for (auto& v : g_visitors) {
			auto a = v.actor.get();
			if (!a || a->IsDead() || a->IsInCombat()) continue;   // a fight holds the visit where it is
			if (!v.there) {
				auto [spot, within] = SpotOf(v.step);
				if (!spot || (a->GetParentCell() == spot->GetParentCell() && a->GetPosition().GetDistance(spot->GetPosition()) < within)) {
					v.there = true;
					v.until = now + v.stay;
				}
			}
			const bool inTheWay = (v.step >= kBoard1 && v.step < kCounterDay && PlayerAtBoard()) || ((v.step == kCounterDay || v.step == kCounterEve) && PlayerAtCounter(v.step));
			if (now >= v.until || inTheWay) Advance(v);
		}

		// someone new, while the player is in the main hall: the hall holds one in the morning, one or two through the day
		// and three or four of an evening (picked once for each part of each day), and when fewer are in than that, the
		// next comes in after a while: an hour or two in the morning, 20 minutes to an hour later on
		const Part part = PartOf(cal->GetHour());
		if (!g_on || !InMainHall(pc) || part == kNone) { g_nextArrival = -1.0f; return; }
		if (const int key = static_cast<int>(now / 24.0f) * 4 + part; key != g_targetOf) {
			g_targetOf = key;
			g_target = part == kMorning ? 1 : part == kDay ? std::uniform_int_distribution<int>(1, 2)(g_rng) : std::uniform_int_distribution<int>(3, 4)(g_rng);
		}
		const int here = static_cast<int>(std::ranges::count_if(g_visitors, [](const Visitor& v) { return v.step != kLeave; }));
		if (here >= g_target || static_cast<int>(g_visitors.size()) >= kMax) { g_nextArrival = -1.0f; return; }
		if (g_nextArrival < 0.0f) { g_nextArrival = now + (part == kMorning ? Between(1.0f, 2.0f) : Between(0.33f, 1.0f)); return; }
		if (now < g_nextArrival) return;
		// nobody steps in on top of the player: the next one waits until the player is clear of the door
		if (auto* doorOut = Hall<RE::TESObjectREFR>(kFrontDoorOut))
			if (const auto* tp = doorOut->extraList.GetByType<RE::ExtraTeleport>(); tp && tp->teleportData && pc->GetPosition().GetDistance(tp->teleportData->position) < kDoorClear) return;
		ArriveLocked(Size(g_target - here));
		g_nextArrival = -1.0f;
	}
}
