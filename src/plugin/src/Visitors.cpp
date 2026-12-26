// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Visitors.h"
#include "Recruit.h"
#include "NamedParties.h"

#include "Challenge.h"
#include "Fallen.h"
#include "GuildHall.h"
#include "Loc.h"
#include "PartyName.h"
#include "RankCore.h"
#include "SoundPosition.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <random>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace AG::Visitors
{
	namespace
	{
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		// npcgen's "visiting adventurers" block (0x9E00-0x9E7F, the hall session's grant, 2026-11-20), in its order: the
		// visitor faction, the step faction, the eight steps' packages, the base
		constexpr RE::FormID kVisitorFaction = 0x9E00, kStepFaction = 0x9E01, kBase = 0x9E0A;
		// Recruit.cpp's recruits faction: on every one of AG's recruit records (never "with the player through another mod")
		constexpr RE::FormID kRecruitsFaction = 0xA302;
		// npcgen's interactions' switches (0x9F50-0x9F5F): AGAdvTradeOn, 1 while trade is on (the menu's question reads it;
		// it comes back with a save)
		constexpr RE::FormID kTradeOnGlobal = 0x9F52;
		std::atomic<bool>    g_tradeOn{ true };   // MCM > NPC Adventurers > Trade
		// the step of one with the player through another mod (LetGo): a rank no package has (the visit's are 1-8, the road's
		// 9-11, the tag-along's 12), past the way out, so Adopt and the load's clean-up leave them be
		constexpr int kWithPlayerStep = 20;
		// SeverActions' busy bits (its NATIVE_API.md): led by its follow package, parked to wait, on a journey, on its
		// companion roster
		constexpr std::uint32_t kSeverLed = 1, kSeverWaiting = 2, kSeverTravelling = 4, kSeverCompanion = 1024;
		// the Guild's own faction (AGHall2GuildFaction): the hall's people have it as their crime faction
		constexpr RE::FormID kGuildFaction = 0x000995;
		// the hall's own refs (its ledger keeps their IDs): the main cell, the front door's two halves, the Guild Board's
		// three reading spots, the clerks and their lean markers behind the counter
		constexpr RE::FormID kMainCell = 0x000908, kFrontDoorIn = 0x001835, kFrontDoorOut = 0x0019C2;
		constexpr std::array<RE::FormID, 3> kBoardSpots{ 0x000E20, 0x000E21, 0x000E22 };
		constexpr RE::FormID kClerkDay = 0x008001, kClerkEve = 0x00800F, kClerkDayLean = 0x000CA5, kClerkEveLean = 0x000CA6;
		// where each step is done: the customer's lean spots facing the clerks (the hall session's 93ef9b6) and the tavern
		constexpr RE::FormID kCounterDaySpot = 0x002334, kCounterEveSpot = 0x002335, kTavernSpot = 0x000C8A;
		// where visitors already in are made (interior_gen.py, AGHallVisitorSpawnA1-C4, at fixed IDs): three clusters of four
		// markers, one visit's each, every person on a marker of their own (actors made on overlapping points are pushed
		// apart, often up onto furniture). A the great hall's floor, B the services room's upper end, C by the front door
		constexpr std::array<std::array<RE::FormID, 4>, 3> kSpawnClusters{ { { 0x007F34, 0x007F35, 0x007F36, 0x007F37 },
			{ 0x007F38, 0x007F39, 0x007F3A, 0x007F3B }, { 0x007F3C, 0x007F3D, 0x007F3E, 0x007F3F } } };
		// a marker to make someone on is no nearer the player than this (not on top of them)
		constexpr float kSpawnNear = 120.0f;
		// where visitors coming in at the front door are made, one each in party order, the leader first (interior_gen.py,
		// AGHallVisitorDoor1-6, at fixed IDs): the entry between the door and the great hall, facing in. Six, the largest
		// party's number
		constexpr std::array<RE::FormID, 6> kDoorPoints{ 0x007F40, 0x007F41, 0x007F42, 0x007F43, 0x007F44, 0x007F45 };

		// the steps (the step faction's rank picks the package): 1-3 a board spot, 4 and 5 the counter facing the day and
		// the evening clerk, 6 a meal, 7 the tavern, 8 the way out
		enum Step : std::int8_t { kBoard1 = 1, kCounterDay = 4, kCounterEve = 5, kEat = 6, kTavern = 7, kLeave = 8 };

		// at 100% Random Adventurers and the default Random Adventuring Parties: never more people than kMax in the hall
		// (two parties of four and four alone), never more than kMaxParties parties at once; the two MCM settings scale
		// these with the counts (PeopleCap, PartyCap)
		constexpr int   kMax = 12;
		constexpr int   kMaxParties = 2;
		constexpr int   kPartyPercent = 25;    // of the visits and the road's groups, the share that are a party of two to four
		constexpr float kFirstHour = 7.0f, kLastHour = 22.0f;   // they come in by day and evening, not at night

		// the hall's day, counted in visits (one alone or one party, each counts one): two to four in the morning for the
		// board and the counter, two to four through the day, and four to six in the evening, mostly in the tavern; the
		// evening's all gone by about midnight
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
			RE::FormID      id = 0;        // the actor's FormID: named in the log if the handle goes dead
			std::int8_t     step = 0;
			float           until = 0.0f;  // game hours: when this step ends (or, before they get there, when they give up the walk)
			float           stay = 0.0f;   // how long the step lasts once they are there
			bool            there = true;  // at the step's spot: its time runs from arriving, not from setting off
			int             party = 0;     // the visit it came with (a party shares one), 0 for none yet
			bool            leader = true;
			Part            part = kDay;   // the part of the day they came in: what they come for
			RE::FormID      madeOn = 0;    // the marker they were made on (a door point or a spawn marker), 0 for none
			float           madeZ = 0.0f;  // its height
			float           madeAt = -1.0f;   // game hours: when, until the check a few minutes later (-1: checked)
		};

		std::mutex           g_lock;
		std::vector<Visitor> g_visitors;
		std::vector<RE::ActorHandle> g_held;          // visitors a challenge has taken outside (Hold): not this beat's to adopt or take away
		std::atomic<int>     g_percent = 100;         // MCM Random Adventurers: how many come and how often (0 none, 100 the hall's day as written)
		std::atomic<int>     g_partyPercent = kPartyPercent;   // MCM Random Adventuring Parties: the share of groups that are a party
		float                g_nextArrival = -1.0f;   // game hours: when the next one may come in (unset while the player is out)
		int                  g_target = 0;            // how many visits the hall holds in this part of the day
		int                  g_targetOf = -1;         // the day and part that number was picked for
		float                g_lastTick = -1.0f;
		float                g_outSince = -1.0f;   // the game hour the player last left the hall (-1: in it, or no visit to keep)
		constexpr float      kAwayHours = 0.25f;   // out of the hall this long, its visitors are taken away
		int                  g_nextParty = 1;

		int PeopleCap() { return std::max(1, static_cast<int>(std::lround(kMax * g_percent.load() / 100.0))); }
		int PartyCap() { return static_cast<int>(std::lround(kMaxParties * g_partyPercent.load() / static_cast<double>(kPartyPercent))); }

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

		// ---- random parties' names (Visitors.h, NameParty)
		struct Member
		{
			RE::FormID      id = 0;   // (looked up by this first: the name hook asks for every name it shows)
			RE::ActorHandle actor;
			bool            away = false;   // the leader taken away (gone out, unloaded): still the party's leader, not here
		};
		struct Band
		{
			std::string         name;
			int                 slot = -1;   // SkyrimNet's, -1 when every slot was taken
			std::vector<Member> who;         // [0] the leader
		};
		std::mutex        g_bandLock;        // (its own: the name hook asks from any thread)
		std::vector<Band> g_bands;
		std::atomic<int>  g_bandCount = 0;   // nothing to look through: no lock taken
		nlohmann::json    g_savedBands;      // the co-save's parties, read before OnGameLoaded rebuilds them (g_bandLock)
		int               g_nextSlot = 0;

		// g_bandLock held. The party a_actor is in, and their place in it ([0] the leader). A FormID made at run time is
		// handed to someone new once its actor is deleted, so the handle has to name this very actor
		std::pair<Band*, std::size_t> BandOf(const RE::Actor* a_actor)
		{
			const auto id = a_actor->GetFormID();
			for (auto& b : g_bands)
				for (std::size_t i = 0; i < b.who.size(); ++i)
					if (b.who[i].id == id && b.who[i].actor.get().get() == a_actor) return { &b, i };
			return { nullptr, 0 };
		}

		// g_bandLock held. A party's leader died or left it themselves (and is out of it): the one of the rest with the highest
		// level leads it (the Guild rank follows the level: the crew was drawn at or below the leader's rank, so the next leader
		// is the next in rank). Only those hand the lead on: a leader taken away stays the leader, away (Member::away)
		void LeadByRank(Band& a_b, std::string_view a_why)
		{
			std::size_t   best = a_b.who.size();
			std::uint16_t top = 0;
			for (std::size_t i = 0; i < a_b.who.size(); ++i)
				if (auto a = a_b.who[i].actor.get(); a && !a_b.who[i].away && !a->IsDead() && (best == a_b.who.size() || a->GetLevel() > top)) {
					top = a->GetLevel();
					best = i;
				}
			if (best == a_b.who.size()) return;
			std::swap(a_b.who[0], a_b.who[best]);
			SKSE::log::info("Visitors: {:08X} leads {} now ({})", a_b.who[0].id, a_b.name, a_why);
		}

		// g_bandLock held. A party none of whose members is left here is gone
		void EndEmptyBands()
		{
			std::erase_if(g_bands, [](const Band& b) {
				if (std::ranges::any_of(b.who, [](const Member& m) { return !m.away; })) return false;
				SKSE::log::info("Visitors: the party {} is gone", b.name);
				return true;
			});
			g_bandCount = static_cast<int>(g_bands.size());
		}

		// g_bandLock held. One taken away (not dead) leaves their party; its leader stays its leader, away
		void TakeAway(Band& a_b, std::size_t a_i)
		{
			if (a_i == 0) {
				a_b.who[0].away = true;
				a_b.who[0].actor = {};
			} else
				a_b.who.erase(a_b.who.begin() + static_cast<std::ptrdiff_t>(a_i));
		}

		void LeaveBand(RE::TESObjectREFR* a_ref)
		{
			if (!a_ref || g_bandCount.load() == 0) return;
			const auto      id = a_ref->GetFormID();
			std::lock_guard l(g_bandLock);
			for (auto& b : g_bands)
				for (std::size_t i = b.who.size(); i-- > 0;)
					if (b.who[i].id == id && !b.who[i].away) TakeAway(b, i);
			EndEmptyBands();
		}

		// on the beat: a leader dead hands the lead to the highest in rank of the rest; a member whose actor is no more
		// (deleted without Unmake) is taken away
		void PruneBands()
		{
			if (g_bandCount.load() == 0) return;
			std::lock_guard l(g_bandLock);
			for (auto& b : g_bands) {
				if (!b.who.empty() && !b.who[0].away)
					if (auto a = b.who[0].actor.get(); a && a->GetFormID() == b.who[0].id && a->IsDead()) {
						b.who.erase(b.who.begin());
						LeadByRank(b, "its leader died");
					}
				for (std::size_t i = b.who.size(); i-- > 0;) {
					if (b.who[i].away) continue;
					auto a = b.who[i].actor.get();
					if (!a || a->IsDeleted() || a->GetFormID() != b.who[i].id) TakeAway(b, i);
				}
			}
			EndEmptyBands();
		}

		// The band words of the random parties' names (none repeats a word of the Guild Board's own parties: Lanterns,
		// Tankards, Mercenaries, Mudcrabs). Translated once
		const std::vector<std::string>& BandWords()
		{
			static const std::vector<std::string> s{ Loc::T("$AG_Band_Company", "Company"), Loc::T("$AG_Band_Band", "Band"), Loc::T("$AG_Band_Crew", "Crew"),
				Loc::T("$AG_Band_Fellowship", "Fellowship"), Loc::T("$AG_Band_Gang", "Gang"), Loc::T("$AG_Band_Kin", "Kin"), Loc::T("$AG_Band_Vanguard", "Vanguard"),
				Loc::T("$AG_Band_Blades", "Blades"), Loc::T("$AG_Band_Shields", "Shields"), Loc::T("$AG_Band_Spears", "Spears"), Loc::T("$AG_Band_Axes", "Axes"),
				Loc::T("$AG_Band_Hammers", "Hammers"), Loc::T("$AG_Band_Torches", "Torches"), Loc::T("$AG_Band_Hounds", "Hounds"), Loc::T("$AG_Band_Wolves", "Wolves"),
				Loc::T("$AG_Band_Bears", "Bears"), Loc::T("$AG_Band_Ravens", "Ravens"), Loc::T("$AG_Band_Hawks", "Hawks"), Loc::T("$AG_Band_Crows", "Crows"),
				Loc::T("$AG_Band_Wardens", "Wardens"), Loc::T("$AG_Band_Delvers", "Delvers"), Loc::T("$AG_Band_Seekers", "Seekers"), Loc::T("$AG_Band_Swords", "Swords"),
				Loc::T("$AG_Band_Wayfarers", "Wayfarers"), Loc::T("$AG_Band_Maniacs", "Maniacs"), Loc::T("$AG_Band_Pathfinders", "Pathfinders"),
				Loc::T("$AG_Band_Outriders", "Outriders"), Loc::T("$AG_Band_Rovers", "Rovers"), Loc::T("$AG_Band_Wanderers", "Wanderers"), Loc::T("$AG_Band_Watch", "Watch"),
				Loc::T("$AG_Band_Sellswords", "Sellswords") };
			return s;
		}

		// how the two words are put together (PartyName.h): the translation file may reorder them
		const PartyName::Forms& NameForms()
		{
			static const PartyName::Forms s{ Loc::T("$AG_BandName_Place", "the {0} {1}"), Loc::T("$AG_BandName_PlaceOwn", "{0} {1}"),
				Loc::T("$AG_BandName_Leader", "{0}'s {1}"), Loc::T("$AG_BandName_LeaderS", "{0}' {1}") };
			return s;
		}

		// The places a party may be named for: the holds, and the towns and villages with one-word names. Skyrim.esm's
		// location records, read by their name in the game's language. ownArticle: the record's name carries its article
		// ("the Reach", "the Pale", "the Rift" in English), so the name is put together without another
		struct Place
		{
			RE::FormID id;
			bool       ownArticle;
		};
		constexpr Place kPlaces[] = {
			{ 0x018A56, false },   // WhiterunLocation
			{ 0x018A5A, false },   // SolitudeLocation
			{ 0x018A57, false },   // WindhelmLocation
			{ 0x018A58, false },   // RiftenLocation
			{ 0x018A59, false },   // MarkarthLocation
			{ 0x018A49, false },   // FalkreathLocation
			{ 0x018A53, false },   // MorthalLocation
			{ 0x018A50, false },   // DawnstarLocation
			{ 0x018A51, false },   // WinterholdLocation
			{ 0x013163, false },   // RiverwoodLocation
			{ 0x018A47, false },   // RoriksteadLocation
			{ 0x018A4B, false },   // IvarsteadLocation
			{ 0x018A54, false },   // KarthwastenLocation
			{ 0x018A4E, false },   // KynesgroveLocation
			{ 0x018A52, false },   // StonehillsLocation
			{ 0x016770, false },   // HaafingarHoldLocation
			{ 0x01676E, false },   // HjaalmarchHoldLocation
			{ 0x01676A, false },   // EastmarchHoldLocation
			{ 0x018A4A, false },   // HelgenLocation
			{ 0x016769, true },    // ReachHoldLocation
			{ 0x01676D, true },    // PaleHoldLocation
			{ 0x01676C, true },    // RiftHoldLocation
		};

		// An adventurer's own name, as shown now (a names mod's): "" when it is only their record's ("Adventurer"). Read
		// through the game's function from here, which the name hook does not touch (it patches the game's own calls), so
		// without the rank label; PartyName::Shown takes off any such label all the same
		std::string OwnName(RE::Actor* a_actor)
		{
			const char* shown = a_actor ? a_actor->GetDisplayFullName() : nullptr;
			const auto  s = PartyName::Shown(shown ? shown : "");
			const auto  same = [&](const char* a_name) { return a_name && *a_name && _stricmp(s.c_str(), PartyName::Shown(a_name).c_str()) == 0; };
			auto*       visitor = Hall<RE::TESNPC>(kBase);
			auto*       base = a_actor ? a_actor->GetActorBase() : nullptr;
			if (s.empty() || same(visitor ? visitor->GetFullName() : nullptr) || same(base ? base->GetFullName() : nullptr)) return {};
			return s;
		}

		// The name drawn: a coin between the place and the leader's name (a leader with no name of their own: the place);
		// for a leader of two names or more, another coin for which (PartyName::LeaderWord)
		std::string DrawPartyName(const std::string& a_leader, std::mt19937& a_rng)
		{
			const auto& words = BandWords();
			const auto& band = words[std::uniform_int_distribution<std::size_t>(0, words.size() - 1)(a_rng)];
			const auto  coin = [&] { return std::uniform_int_distribution<int>(0, 1)(a_rng) == 1; };
			if (!a_leader.empty() && coin())
				if (const auto word = PartyName::LeaderWord(a_leader, coin()); !word.empty()) return PartyName::OfLeader(NameForms(), word, band);
			std::vector<std::pair<std::string, bool>> places;
			for (const auto& p : kPlaces)
				if (auto* loc = RE::TESForm::LookupByID<RE::BGSLocation>(p.id))
					if (const char* n = loc->GetFullName(); n && *n) places.emplace_back(PartyName::Trim(n), p.ownArticle);
			if (places.empty()) {
				SKSE::log::warn("Visitors: none of the places for a party's name is in this game");
				return band;
			}
			const auto& [place, own] = places[std::uniform_int_distribution<std::size_t>(0, places.size() - 1)(a_rng)];
			return PartyName::OfPlace(NameForms(), place, own, band);
		}

		// Text for SkyrimNet's file (a nlohmann dump stops at a byte that is no UTF-8): the game's own strings are
		// Windows-1252, which is read as such when it is not UTF-8 already
		std::string Utf8(const std::string& a_s)
		{
			if (a_s.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a_s.data(), static_cast<int>(a_s.size()), nullptr, 0) > 0) return a_s;
			const int    n = MultiByteToWideChar(1252, 0, a_s.data(), static_cast<int>(a_s.size()), nullptr, 0);
			std::wstring w(static_cast<std::size_t>(n), L'\0');
			MultiByteToWideChar(1252, 0, a_s.data(), static_cast<int>(a_s.size()), w.data(), n);
			const int   m = WideCharToMultiByte(CP_UTF8, 0, w.data(), n, nullptr, 0, nullptr, nullptr);
			std::string out(static_cast<std::size_t>(m), '\0');
			WideCharToMultiByte(CP_UTF8, 0, w.data(), n, out.data(), m, nullptr, nullptr);
			return out;
		}

		// who is in a party, for SkyrimNet and CHIM: its living members' own names ("Elphiron, Hjalti and one other
		// adventurer"; those with none counted), and its leader's own name ("" when they have none, or are dead)
		std::pair<std::string, std::string> MembersText(const std::vector<RE::ActorHandle>& a_who)
		{
			std::vector<std::string> named;
			int                      unnamed = 0;
			std::string              leader;
			for (std::size_t i = 0; i < a_who.size(); ++i) {
				auto a = a_who[i].get();
				if (!a || a->IsDead() || a->IsDeleted()) continue;
				const auto own = OwnName(a.get());
				if (i == 0) leader = own;
				if (own.empty()) ++unnamed;
				else named.push_back(own);
			}
			if (unnamed > 0) {
				constexpr const char* kCount[] = { "one", "two", "three", "four" };
				const auto            count = unnamed <= 4 ? std::string(kCount[unnamed - 1]) : std::to_string(unnamed);
				named.push_back(fmt::format("{} {}adventurer{}", count, named.empty() ? "" : "other ", unnamed == 1 ? "" : "s"));
			}
			std::string text;
			for (std::size_t i = 0; i < named.size(); ++i) text += (i == 0 ? "" : i + 1 == named.size() ? " and " : ", ") + named[i];
			return { Utf8(text), Utf8(leader) };
		}

		// (2026-11-25, a crash in the hall: a visitor's movement update ran on an actor already freed, FormID 0) taken away
		// in two parts, as vanilla's Disable() and Delete() are: disabled first, deleted later. Deleted at once, inside the
		// task pass this beat runs in, a created actor that nothing persists is freed while the engine still holds work
		// queued for it (the movement messages from being placed, or from a package re-evaluated).
		// (2026-12-01, the same crash in a test: a rescue's attacker disabled on the first beat after a coc, while the engine
		// was still taking the cell it lay in out of the loaded area; the disable's queued work then ran on the freed actor)
		// (2026-12-04 and 12-05, the game hung as a tag-along party was taken away in a fight) an actor's Disable has the
		// engine walk every actor with an AI process while it holds the player's data locked to read: a package aimed at the
		// actor going is ended there, and one in a conversation is ended through a path that locks the player's data to
		// write, so the game waits on itself for good. An actor is disabled only when nothing holds it (WaitsOnNow), and is
		// never deleted in play: what was disabled is deleted at the next load (OnGameLoaded), before anything runs on it,
		// from this list kept in the co-save. An object (the Guild Board, a hall piece, a marker) has no such walk: disabled
		// once settled, deleted kDoomBeats later, its 3D gone.
		struct Doomed
		{
			RE::ObjectRefHandle ref;
			int                 beat = 0;        // the beat it was disabled on
			int                 since = 0;       // the beat it was put on the list (or found enabled again)
			bool                off = false;     // disabled by us (not yet: the disable waits until nothing holds it)
			bool                stage = false;   // a named party's: only taken off the stage (NamedParties::OffStage), never deleted
			bool                warned = false;  // its long wait logged
			RE::FormID          id = 0;          // its FormID: named in the log if the handle goes dead
			bool                actor = false;   // an actor (deleted only at a load: a dead handle is one freed before that)
			bool                force = false;   // taken away even if with the player through another mod (UnmakeReplaced)
		};
		std::mutex                         g_doomLock;    // (its own: Remove runs with g_lock held and without it, from Roads)
		std::vector<Doomed>                g_doomed;
		nlohmann::json                     g_savedDoomed;   // the co-save's list (FormIDs), read before OnGameLoaded
		int                                g_beat = 0;
		constexpr int                      kDoomBeats = 2;   // beats between an object's disable and its delete (about ten seconds)
		constexpr int                      kLongWait = 24;   // beats (about two minutes) a removal waits before its wait is logged, once
		constexpr auto                     kSettle = std::chrono::seconds(10);
		std::atomic<std::int64_t>          g_loadDone{ 0 };   // steady_clock ticks when a loading screen last closed (0: none yet)

		bool Settled()
		{
			if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) return false;
			const auto done = g_loadDone.load();
			return done == 0 || std::chrono::steady_clock::now() - std::chrono::steady_clock::time_point(std::chrono::steady_clock::duration(done)) >= kSettle;
		}
		// one fighting where it is drawn is never taken away mid-fight: it waits on the list until its fight is over, or it is
		// out of the loaded area (2026-12-04: a tag-along party disabled in a fight behind the player, and the game hung on
		// the player's data that second)
		bool Fighting(RE::TESObjectREFR* a_ref)
		{
			auto* a = a_ref->As<RE::Actor>();
			return a && a->Is3DLoaded() && !a->IsDead() && a->IsInCombat();
		}
		// a conversation's package: the player's dialogue, or one NPC talking with another (SkyrimNet's among them)
		bool Talking(const RE::TESPackage* a_p)
		{
			return a_p && (a_p->packData.packType == RE::PACKAGE_TYPE::kDialogue || a_p->packData.packType == RE::PACKAGE_TYPE::kInGameDialogue);
		}
		// a package aimed at the reference a_h, as the engine's walk compares it: its target, or its record's own specific reference
		bool AimedAt(const RE::ActorPackage& a_pkg, RE::ObjectRefHandle a_h)
		{
			if (a_pkg.target == a_h) return true;
			const auto* t = a_pkg.package ? a_pkg.package->packTarg : nullptr;
			return t && t->targType == 0 && t->target.handle == a_h;
		}

		// what a reference being taken away waits on before it is disabled; "" when it may go now. Settled, in a cell, and
		// for an actor: not fighting where it is drawn, in no conversation (with the player, or its own package), and no
		// other actor's package (current or run-once) aimed at it. An object, or an actor already disabled, waits on nothing more.
		// a_held: its caller keeps it in memory, so in no cell and not drawn is only its cell unloaded (the hold is for one
		// the engine frees with its cell, 11f56f3). A persistent reference (the adventurers MakeAt makes) is kept in memory
		// by the engine itself: held the same way
		std::string WaitsOnNow(RE::TESObjectREFR* a_ref, bool a_held = false)
		{
			if (!Settled()) return "a loading screen";
			if (!a_ref->GetParentCell() && (!(a_held || a_ref->IsPersistent()) || a_ref->Is3DLoaded())) return "in no cell";
			auto* x = a_ref->As<RE::Actor>();
			if (!x || x->IsDisabled()) return "";
			if (Fighting(x)) return "fighting";
			const auto h = a_ref->GetHandle();
			if (auto* mtm = RE::MenuTopicManager::GetSingleton(); mtm && mtm->IsCurrentSpeaker(h)) return "talking with the player";
			if (auto* p = x->GetActorRuntimeData().currentProcess; p && (Talking(p->currentPackage.package) || (p->middleHigh && Talking(p->middleHigh->runOncePackage.package))))
				return "in a conversation";
			auto* pl = RE::ProcessLists::GetSingleton();
			if (!pl) return "";
			for (auto* list : { &pl->highActorHandles, &pl->middleHighActorHandles, &pl->middleLowActorHandles, &pl->lowActorHandles })
				for (auto& ah : *list) {
					auto  a = ah.get();
					auto* p = a && a.get() != x ? a->GetActorRuntimeData().currentProcess : nullptr;
					if (p && (AimedAt(p->currentPackage, h) || (p->middleHigh && AimedAt(p->middleHigh->runOncePackage, h))))
						return fmt::format("{:08X}'s package aimed at it", a->GetFormID());
				}
			return "";
		}

		// SeverActions' native API (its NATIVE_API.md), looked up once: SAAPI_GetBusyReasons, or none (no
		// SeverActionsNative.dll, or one from before the API)
		using SeverBusyFn = std::uint32_t (*)(std::uint32_t);
		// the game's main thread (the beat's): SeverActions answers only there, so elsewhere (a Papyrus native's thread) it is
		// not asked, and what it holds reads as nothing until the game thread asks again
		std::atomic<std::thread::id> g_gameThread{};
		SeverBusyFn SeverBusyReasons()
		{
			static const SeverBusyFn fn = [] {
				HMODULE dll = GetModuleHandleW(L"SeverActionsNative.dll");
				if (!dll) return SeverBusyFn{};
				using VersionFn = std::int32_t (*)();
				auto*     version = reinterpret_cast<VersionFn>(GetProcAddress(dll, "SAAPI_GetVersion"));
				const int v = version ? version() : 0;
				auto*     busy = v >= 1 ? reinterpret_cast<SeverBusyFn>(GetProcAddress(dll, "SAAPI_GetBusyReasons")) : nullptr;
				SKSE::log::info("Visitors: SeverActions' native API v{}: its followers {}", v, busy ? "are read" : "cannot be read");
				return busy;
			}();
			return fn;
		}

		// a package of AG's own (the hall's, the road's, the tag-along's): never another mod's following
		bool Ours(const RE::TESPackage* a_p)
		{
			const auto* f = a_p ? a_p->GetFile(0) : nullptr;
			return f && f->GetFilename().starts_with("AdventurersGuild");
		}

		// another mod's package (no conversation) aimed at the player: following, escorting or accompanying them
		bool FollowsPlayer(RE::Actor* a_actor)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* p = a_actor->GetActorRuntimeData().currentProcess;
			if (!pc || !p) return false;
			const auto& pkg = p->currentPackage;
			return pkg.package && !Talking(pkg.package) && !Ours(pkg.package) && AimedAt(pkg, pc->GetHandle());
		}

		// a_force: taken away even if with the player through another mod (the random adventurer a recruit replaced)
		void Doom(RE::TESObjectREFR* a_ref, bool a_stage, bool a_force = false)
		{
			// one with the player through another mod is never taken away: let go of instead (LetGo)
			if (auto* a = a_ref->As<RE::Actor>(); a && !a_force)
				if (const auto w = WithPlayer(a); w != With::kNo) return LetGo(a, w);
			const auto h = a_ref->GetHandle();
			const bool now = WaitsOnNow(a_ref).empty();
			{
				std::lock_guard l(g_doomLock);
				if (auto it = std::ranges::find_if(g_doomed, [&](const Doomed& x) { return x.ref == h; }); it != g_doomed.end()) {
					if (!a_stage) it->stage = false;   // (a Discard after a Remove still waiting: deleted, not only taken off the stage)
					return;
				}
				if (!(now && a_stage)) g_doomed.push_back({ h, g_beat, g_beat, now, a_stage, false, a_ref->GetFormID(), a_ref->As<RE::Actor>() != nullptr, a_force });
			}
			if (!now) return;
			if (a_stage) NamedParties::OffStage(a_ref->As<RE::Actor>());   // (outside g_doomLock: OffStage takes NamedParties' lock)
			else if (!a_ref->IsDisabled()) a_ref->Disable();
		}

		void Remove(RE::TESObjectREFR* a_ref, bool a_force = false)
		{
			if (!a_ref) return;
			LeaveBand(a_ref);
			// a named party's (NamedParties.cpp) is never deleted: taken off the stage, kept for the next meeting
			auto* na = a_ref->As<RE::Actor>();
			Doom(a_ref, na && NamedParties::IsNamed(na), a_force);
		}

		// each beat: one waiting is disabled (or taken off the stage) once nothing holds it, its wait logged once if it is
		// long; an object disabled kDoomBeats ago or more, settled and its 3D gone, is deleted; a disabled actor stays on the
		// list for the next load. One enabled again since is disabled again, through the same gate
		void DeleteDoomed()
		{
			std::vector<RE::NiPointer<RE::TESObjectREFR>> offStage;
			{
				std::lock_guard l(g_doomLock);
				++g_beat;
				std::erase_if(g_doomed, [&](Doomed& d) {
					auto r = d.ref.get();
					if (!r || r->IsDeleted()) {
						if (!r && d.actor) SKSE::log::warn("Visitors: {:08X} was freed with its cell before it was deleted: left in the save", d.id);
						return true;
					}
					if (d.off && !r->IsDisabled()) {
						d.off = false;
						d.since = g_beat;
						d.warned = false;
					}
					if (!d.off) {
						if (const auto on = WaitsOnNow(r.get()); !on.empty()) {
							if (!d.warned && g_beat - d.since >= kLongWait) {
								d.warned = true;
								SKSE::log::warn("Visitors: {:08X} ({}) has waited {} beats to be taken away: {}", r->GetFormID(), r->GetName(), g_beat - d.since, on);
							}
							return false;
						}
						// one with the player through another mod since it was put on the list: let go of instead
						if (auto* a = r->As<RE::Actor>(); a && !d.force)
							if (const auto w = WithPlayer(a); w != With::kNo) {
								LetGo(a, w);
								return true;
							}
						if (d.stage) {
							offStage.push_back(r);
							return true;
						}
						if (!r->IsDisabled()) r->Disable();
						d.off = true;
						d.beat = g_beat;
						return false;
					}
					if (r->As<RE::Actor>()) return false;
					if (!Settled() || g_beat - d.beat < kDoomBeats || r->Is3DLoaded()) return false;
					r->SetDelete(true);
					return true;
				});
			}
			for (auto& r : offStage)
				if (auto* a = r->As<RE::Actor>()) NamedParties::OffStage(a);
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
		// a visit's leader goes, and the rest of their party (one visit, a_v.party) with them, wherever each is
		void LeaveWithParty(Visitor& a_v)
		{
			if (a_v.party)
				for (auto& o : g_visitors)
					if (o.party == a_v.party && &o != &a_v && o.step < kLeave) SetStep(o, kLeave, 0.75f, 0.75f);
			SetStep(a_v, kLeave, 0.75f, 0.75f);
		}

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
				// a morning's visitor came for the board and the counter only (a party leaves with its leader)
				if (a_v.part == kMorning) return LeaveWithParty(a_v);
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
				if (!a_v.leader) {
					// a party whose leader is no longer in the visit's care (dead, taken away, held by another mod): the
					// first of the others done in the tavern leads it out
					if (!a_v.party || std::ranges::none_of(g_visitors, [&](const Visitor& o) { return o.party == a_v.party && o.leader; })) {
						a_v.leader = true;
						SKSE::log::info("Visitors: {:08X} leads visit {} out (its leader is gone from the visit)", a_v.id, a_v.party);
						return LeaveWithParty(a_v);
					}
					a_v.until = Hours() + 0.25f;
					return;
				}
				return LeaveWithParty(a_v);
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

		// The rank band. A place among the ranks runs E 0-1, D 1-2, C 2-3, B 3-4, A 4-5, linear within each rank's levels
		// (RankCore's bands, which follow the S level), and 5 at S. The player's place comes from their level.
		float PlayerPlace()
		{
			auto*     pc = RE::PlayerCharacter::GetSingleton();
			const int lvl = pc ? pc->GetLevel() : 1;
			const int r = FromLevel(lvl);
			if (r >= kRankCount - 1) return 5.0f;
			const int lo = MinLevel(r), hi = MinLevel(r + 1);
			return static_cast<float>(r) + std::clamp(static_cast<float>(lvl - lo) / static_cast<float>(std::max(1, hi - lo)), 0.0f, 0.999f);
		}

		// An adventurer's place: the player's, moved by a bell curve whose centre is kBandCentre ranks above a new player and
		// shrinks to nothing at S (spread kBandSpread). Below E counts as E; a draw at S, or above a_maxRank (a party's crew is
		// at or below its leader), or below a_minRank (DevBench's rank for a party in trouble), is drawn again. If the draws
		// keep missing (a low leader against a high player), a place in the highest rank allowed.
		constexpr float kBandCentre = 1.2f, kBandSpread = 1.2f;
		float DrawPlace(int a_maxRank, int a_minRank = 0)
		{
			const float                     pc = PlayerPlace();
			const float                     top = static_cast<float>(std::clamp(a_maxRank, 0, kRankCount - 2) + 1);
			const float                     bottom = static_cast<float>(std::clamp(a_minRank, 0, static_cast<int>(top) - 1));
			std::normal_distribution<float> off(kBandCentre * (1.0f - pc / 5.0f), kBandSpread);
			for (int i = 0; i < 200; ++i) {
				const float p = std::max(0.0f, pc + off(g_rng));
				if (p < top && p >= bottom) return p;
			}
			return top - 1.0f + Between(0.0f, 0.999f);
		}

		// The level for a place: inside its rank's levels, as far in as the place is (A runs up to the S level).
		int LevelAt(float a_place)
		{
			const int   r = std::clamp(static_cast<int>(a_place), 0, kRankCount - 2);
			const float frac = std::clamp(a_place - static_cast<float>(r), 0.0f, 0.999f);
			const int   lo = MinLevel(r), hi = MinLevel(r + 1);
			return std::clamp(lo + static_cast<int>(frac * static_cast<float>(hi - lo)), lo, std::max(lo, hi - 1));
		}

		// Each adventurer is made with a temporary base of his own (an FF form, copied from the record the leveled list
		// picked; vanilla's are levelled with the player at 1.1 x). His level is set there from the rank band, as a fixed
		// level: the player-level multiplier is cleared, so his rank stays the one drawn. Then the change marked for the save
		// and the values worked out again from the new level (InitValues: health, magicka, stamina and skills by his class),
		// as the engine's setlevel ends. His gear is not rolled again: ResetInventory before his 3D has loaded deletes his
		// outfit and skips putting it back on (the engine re-dresses only an actor that has 3D), and one was left wearing
		// nothing; Enemies Respect Encounter Zones does not re-roll either. Only the temporary base is changed, never
		// AGHallVisitor or vanilla's records.
		void Relevel(RE::Actor* a_actor, RE::TESNPC* a_record, int a_maxRank, int a_minRank = 0)
		{
			auto* npc = a_actor->GetActorBase();
			if (!npc || npc == a_record || !npc->IsDynamicForm() || !npc->HasPCLevelMult()) {
				SKSE::log::warn("Visitors: {:08X} not re-levelled ({})", a_actor->GetFormID(),
					!npc ? "no base" : npc == a_record ? "no base of his own" : !npc->IsDynamicForm() ? "his base is a record" : "not levelled with the player");
				return;
			}
			const float place = DrawPlace(a_maxRank, a_minRank);
			const int   level = LevelAt(place);
			npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kPCLevelMult);
			npc->actorData.level = static_cast<std::uint16_t>(level);
			npc->AddChange(RE::TESNPC::ChangeFlags::kBaseData);
			a_actor->InitValues();
			SKSE::log::debug("Visitors: {:08X} at place {:.2f} (the player's {:.2f}, at most rank {}): level {}", a_actor->GetFormID(), place, PlayerPlace(),
				std::clamp(a_maxRank, 0, kRankCount - 2), a_actor->GetLevel());
		}

		// The temperament (npcgen's adventurers block: kTemperFaction, rank 0 Friendly, 1 Coin-minded, 2 Arrogant, 3 Brute),
		// rolled by voice type: the weights Friendly 60, Coin-minded 25, Arrogant 10, Brute 5, shared out over the
		// temperaments that voice has (the 14 voices the lines are recorded in). A voice outside the table gets none, so no
		// line of ours plays from it. Everyone with a temperament but a Brute trades, from the wares of their Guild rank: the
		// vendor faction of that rank (kVendorFactions, E to A, each with a chest of its own, as vanilla's merchants of
		// different shops; E's the first one, 0xA001, then npcgen's 0xA482-0xA485)
		constexpr RE::FormID kTemperFaction = 0xA000;
		constexpr std::array<RE::FormID, 5> kVendorFactions{ 0xA001, 0xA482, 0xA483, 0xA484, 0xA485 };
		struct VoiceTempers
		{
			RE::FormID         voice;   // Skyrim.esm voice type
			std::array<int, 4> weight;  // Friendly, Coin-minded, Arrogant, Brute
		};
		constexpr VoiceTempers kVoiceTempers[] = {
			{ 0x013AD2, { 60, 25, 0, 0 } },   // MaleEvenToned
			{ 0x013ADD, { 60, 25, 0, 0 } },   // FemaleEvenToned
			{ 0x013AEC, { 60, 25, 0, 0 } },   // MaleKhajiit
			{ 0x013AEE, { 60, 25, 0, 0 } },   // MaleArgonian
			{ 0x013AF3, { 60, 25, 0, 0 } },   // FemaleDarkElf
			{ 0x013ADE, { 60, 0, 0, 0 } },    // FemaleCommoner
			{ 0x013AD3, { 60, 0, 0, 0 } },    // MaleCommoner
			{ 0x013AE6, { 60, 0, 0, 0 } },    // MaleNord
			{ 0x013AE7, { 60, 0, 10, 5 } },   // FemaleNord
			{ 0x013AEB, { 60, 0, 10, 5 } },   // FemaleOrc
			{ 0x013AF2, { 0, 25, 0, 0 } },    // MaleDarkElf
			{ 0x013AD9, { 0, 0, 10, 0 } },    // MaleCondescending
			{ 0x013AEA, { 0, 0, 10, 5 } },    // MaleOrc
			{ 0x01B55F, { 0, 0, 10, 5 } },    // MaleSoldier
		};
		std::atomic<int> g_forceTemper = -1;   // DevBench: the next adventurers made take this temperament (-1: rolled)

		// The High Elf adventurer kinds speak as vanilla pairs High Elves (FemaleElfHaughty, MaleElfHaughty) in place of the
		// EvenToned and MaleCondescending voices their vanilla records carry; set on the kinds themselves at load, so every
		// copy (the road's, the hall's, AG's recruit records templated on them, vanilla's own encounters) speaks it. Each keeps
		// the temperaments of the voice it had (g_origVoice)
		constexpr RE::FormID kFemaleElfHaughty = 0x013AF1, kMaleElfHaughty = 0x013AF0;
		constexpr std::pair<RE::FormID, RE::FormID> kElfVoices[] = {
			{ 0x106130, kFemaleElfHaughty }, { 0x106131, kFemaleElfHaughty }, { 0x106132, kFemaleElfHaughty },   // MageShieldStaffHighElfF
			{ 0x106133, kMaleElfHaughty }, { 0x106134, kMaleElfHaughty }, { 0x106135, kMaleElfHaughty },         // MageShieldStaffHighElfM
			{ 0x106122, kMaleElfHaughty }, { 0x106123, kMaleElfHaughty }, { 0x106124, kMaleElfHaughty },         // BattlemageHighElfM
		};
		std::unordered_map<RE::FormID, RE::FormID> g_origVoice;   // kind -> the voice type it had

		// the vanilla kind an actor was made from: a leveled copy's template, else its base's template chain, else its base
		RE::FormID KindIdOf(RE::Actor* a_actor)
		{
			if (const auto* lc = a_actor->extraList.GetByType<RE::ExtraLeveledCreature>(); lc && lc->templateBase) return lc->templateBase->GetFormID();
			auto* npc = a_actor->GetActorBase();
			for (int i = 0; npc && i < 8; ++i) {
				if (g_origVoice.contains(npc->GetFormID())) return npc->GetFormID();
				npc = npc->baseTemplateForm ? npc->baseTemplateForm->As<RE::TESNPC>() : nullptr;
			}
			return a_actor->GetActorBase() ? a_actor->GetActorBase()->GetFormID() : 0;
		}

		const VoiceTempers* TempersOf(RE::Actor* a_actor)
		{
			auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
			auto* vt = npc ? npc->GetVoiceType() : nullptr;
			if (!vt) return nullptr;
			auto id = vt->GetFormID();
			if (const auto it = g_origVoice.find(KindIdOf(a_actor)); it != g_origVoice.end()) id = it->second;
			for (const auto& t : kVoiceTempers)
				if (t.voice == id) return &t;
			return nullptr;
		}

		// the adventurer's Guild rank, 0 E .. 4 A (as AG ranks a wanderer: by level, RankCore)
		int RankOf(RE::Actor* a_actor) { return std::clamp(FromLevel(a_actor->GetLevel()), 0, static_cast<int>(kVendorFactions.size()) - 1); }

		// the temperament set, and the vendor faction of their rank with it (a Brute never trades); -1 takes both away
		void SetTemper(RE::Actor* a_actor, int a_temper)
		{
			auto* temper = Hall<RE::TESFaction>(kTemperFaction);
			if (!a_actor || !temper) return;
			a_actor->AddToFaction(temper, static_cast<std::int8_t>(a_temper));
			const int rank = a_temper >= 0 && a_temper != 3 ? RankOf(a_actor) : -1;
			for (int r = 0; r < static_cast<int>(kVendorFactions.size()); ++r)
				if (auto* vendor = Hall<RE::TESFaction>(kVendorFactions[r])) {
					if (r == rank) a_actor->AddToFaction(vendor, 0);
					else if (a_actor->IsInFaction(vendor)) a_actor->AddToFaction(vendor, -1);
				}
		}

		int RollTemper(RE::Actor* a_actor)
		{
			// DevBench's forced temperament, where the voice has lines for it (the others roll as any adventurer)
			if (const int forced = std::min(g_forceTemper.load(), 3); forced >= 0) {
				if (const auto* f = TempersOf(a_actor); f && f->weight[forced] > 0) return forced;
				SKSE::log::info("Visitors: {:08X}'s voice has no lines for temperament {}: rolled instead", a_actor->GetFormID(), forced);
			}
			const auto* t = TempersOf(a_actor);
			if (!t) return -1;
			int total = 0;
			for (const int w : t->weight) total += w;
			if (total <= 0) return -1;
			int roll = std::uniform_int_distribution<int>(0, total - 1)(g_rng);
			for (int i = 0; i < 4; ++i) {
				if (roll < t->weight[i]) return i;
				roll -= t->weight[i];
			}
			return -1;
		}

		// (the hall's visitors and the road's adventurers, Roads.cpp) the adventurer made at a marker: in the visitor faction,
		// with a temperament, area spells gone; nullptr if the hall's plugin has no AGHallVisitor.
		// Made persistent (PlaceAtMe's abForcePersist, as a recruit is), so the engine keeps him in memory until he is taken
		// away. One made temporary is freed when his cell leaves the loaded area and made again from the save when it loads,
		// under the same FormID but a new handle: every handle kept to him goes dead while he still stands in the world, and
		// nothing takes him away any more (in a test: seven of the hall's visitors walked out of the front door while the
		// player was inside, the outside not loaded; the beat found their handles dead and dropped them with no "gone out",
		// and they stood at the door for good). Persistent, he is still in memory out there: the beat sees him out of the
		// hall and takes him away, and the take-away list keeps him until the next load deletes him
		RE::Actor* MakeAt(RE::TESObjectREFR* a_at, int a_maxRank, int a_minRank = 0)
		{
			auto* base = Hall<RE::TESNPC>(kBase);
			auto* faction = Hall<RE::TESFaction>(kVisitorFaction);
			if (!a_at || !base || !faction) return nullptr;
			// no brawlers: vanilla's list has a kind that fights bare-handed in a tunic (WEBrawlerOutfit) and always looks
			// unarmed; one the list hands out is taken away at once and the list asked again
			constexpr RE::FormID kBrawlerOutfit = 0x0010555F;
			RE::Actor*           a = nullptr;
			// DevBench's forced temperament: a kind whose voice has lines for it, asked again as for a brawler
			const int forced = std::min(g_forceTemper.load(), 3);
			const int maxTries = forced >= 0 ? 40 : 12;
			RE::FormID mute = 0;   // the voice of the last kind passed over for having none of our lines
			for (int tries = 0; tries < maxTries && !a; ++tries) {
				auto  made = a_at->PlaceObjectAtMe(base, true);
				auto* m = made ? made->As<RE::Actor>() : nullptr;
				if (!m) {
					SKSE::log::warn("Visitors: nobody made at {:08X}: the game's PlaceAtMe gave {}", a_at->GetFormID(), made ? "something not an actor" : "nothing");
					return nullptr;
				}
				// the outfit as his own base copied it, or as the record the list picked has it
				auto brawler = [&](const RE::TESNPC* a_npc) { return a_npc && a_npc->defaultOutfit && a_npc->defaultOutfit->GetFormID() == kBrawlerOutfit; };
				const auto* lc = m->extraList.GetByType<RE::ExtraLeveledCreature>();
				if ((brawler(m->GetActorBase()) || (lc && lc->templateBase && brawler(lc->templateBase->As<RE::TESNPC>()))) && tries < maxTries - 1) {
					Remove(m);
					continue;
				}
				// a kind whose voice has none of our lines (another mod's kinds in vanilla's lists: Relationship Dialogue
				// Overhaul's FemaleCommander, FemaleSultry) would stand mute, no temperament and nothing to say: never kept
				const auto* t = TempersOf(m);
				if (!t) {
					const auto* vt = m->GetActorBase() ? m->GetActorBase()->GetVoiceType() : nullptr;
					mute = vt ? vt->GetFormID() : 0;
					Remove(m);
					continue;
				}
				if (forced >= 0 && tries < maxTries - 1 && t->weight[forced] <= 0) {
					Remove(m);
					continue;
				}
				a = m;
			}
			if (!a) {
				SKSE::log::info("Visitors: nobody made: no kind in {} asked had a voice with our lines (the last voice {:08X})", maxTries, mute);
				return nullptr;
			}
			Relevel(a, base, a_maxRank, a_minRank);
			a->AddToFaction(faction, 0);
			const int temper = RollTemper(a);
			SetTemper(a, temper);
			Disarm(a);
			return a;
		}

		// a crime against a visitor, a Guild member, is reported to the Guild, as one against the hall's own people (whose
		// records name it their crime faction): the visitor's own crime faction set on the reference, as Actor.SetCrimeFaction
		// does (the faction changes AddToFaction made: a visitor is always in the visitor faction first)
		void GuildCrimes(RE::Actor* a_actor)
		{
			auto* guild = Hall<RE::TESFaction>(kGuildFaction);
			if (!a_actor || !guild || a_actor->GetCrimeFaction() == guild) return;
			auto* xf = a_actor->extraList.GetByType<RE::ExtraFactionChanges>();
			// a named party's member: a unique record (npcgen's Named), whose faction changes the engine keeps on the record,
			// not the reference (GetCrimeFaction reads the record's when the reference has none); the record's set for the
			// visit (NoGuildCrimes takes it off again when they are placed or leave the stage)
			auto* npc = a_actor->GetActorBase();
			if (!xf && npc && npc->IsUnique()) {
				npc->crimeFaction = guild;
				return;
			}
			if (!xf) {
				static std::unordered_set<RE::FormID> said;   // (once each: a named party's member comes back visit after visit)
				if (said.insert(a_actor->GetFormID()).second)
					SKSE::log::warn("Visitors: {:08X} has no faction changes: no crime faction given ({} the visitor faction)", a_actor->GetFormID(),
						IsVisitor(a_actor) ? "in" : "not in");
				return;
			}
			xf->crimeFaction = guild;
			xf->removeCrimeFaction = false;
		}

		// one in at the front door, on a_door (a door point of their own) or, with none, where the door's own way in puts
		// anyone who comes through it (the outside half's teleport point), with the door's sound: what an NPC coming through
		// a load door looks like. a_inside: already in the hall, made on that marker (their own) out of the player's sight
		// (the hall filled as the player comes in), no door sound. Either marker: facing as it faces
		RE::Actor* Arrive(int a_party, bool a_leader, Part a_part, int a_maxRank, RE::TESObjectREFR* a_inside = nullptr, RE::Actor* a_made = nullptr,
			RE::TESObjectREFR* a_door = nullptr)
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
			auto* own = a_inside ? a_inside : a_door;
			auto  at = own ? own->GetPosition() : tp->teleportData->position;
			if (!own) at.y += Between(-40.0f, 40.0f);   // (no point of their own: a party does not stand in one spot)
			const auto turn = own ? own->GetAngle() : tp->teleportData->rotation;
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(0x3B);   // XMarker
			auto  spot = dh && xmarker ? dh->CreateReferenceAtLocation(xmarker, at, turn, doorIn->GetParentCell(), nullptr, nullptr, nullptr,
				RE::ObjectRefHandle(), true, true).get() : nullptr;
			if (!spot) {
				SKSE::log::warn("Visitors: not made: no marker at the way in");
				return nullptr;
			}
			// (a named party's member: the one they are, brought to the spot; anyone else made there)
			RE::Actor* a = nullptr;
			if (a_made) {
				a_made->MoveTo(spot.get());
				a_made->Enable(false);
				a = a_made;
			} else
				a = MakeAt(spot.get(), a_maxRank);
			Remove(spot.get());
			if (!a) return nullptr;
			GuildCrimes(a);
			if (auto* door = !a_inside && doorIn->GetBaseObject() ? doorIn->GetBaseObject()->As<RE::TESObjectDOOR>() : nullptr; door && door->openSound)
				if (auto* m = RE::BSAudioManager::GetSingleton()) {
					RE::BSSoundHandle h;
					if (m->GetSoundHandle(h, door->openSound)) { SetSoundPosition(h, doorIn->GetPosition()); h.Play(); }
				}
			Visitor v;
			v.actor = a->GetHandle();
			v.id = a->GetFormID();
			v.party = a_party;
			v.leader = a_leader;
			v.part = a_part;
			if (own) {
				v.madeOn = own->GetFormID();
				v.madeZ = own->GetPositionZ();
				v.madeAt = Hours();
			}
			g_visitors.push_back(v);
			// already in: a visit's leader made on a board spot goes on reading it, unless another visit has that spot; one
			// made on a cluster's marker, and the rest of a party, go on as anyone who came in (Advance: the board and the
			// counter, or the tavern). Advance alone would find the board spot taken by the one standing on it and skip it
			auto& nv = g_visitors.back();
			std::int8_t from = -1;
			if (a_inside && a_leader) {
				for (std::size_t i = 0; i < kBoardSpots.size(); ++i)
					if (Hall<RE::TESObjectREFR>(kBoardSpots[i]) == a_inside) from = static_cast<std::int8_t>(kBoard1 + i);
				if (from >= 0 && std::ranges::any_of(g_visitors, [&](const Visitor& o) { return &o != &nv && o.step == from; })) from = -1;
			}
			if (from >= 0) SetStep(nv, from, 0.2f, 0.4f);
			else Advance(nv);
			SKSE::log::info("Visitors: {} {:08X} {} ({}{}): {}", a->GetDisplayFullName(), a->GetFormID(),
				a_inside ? fmt::format("already in, made at {:08X}", a_inside->GetFormID()) : std::string("came in"), a_leader ? "leading" : "with", a_party ? fmt::format(" visit {}", a_party) : "",
				Brief(a));
			return a;
		}

		// the part of the day now (a console or DevBench visit at night counts as the day's)
		Part PartNow()
		{
			auto* cal = RE::Calendar::GetSingleton();
			const Part p = cal ? PartOf(cal->GetHour()) : kNone;
			return p == kNone ? kDay : p;
		}

		// the place inside the main hall to make one visit of a_size at (the fill, as the player comes in, loads or waits):
		// a cluster of spawn markers (a visit of up to four) or, for one alone, a Guild Board reading spot. Each marker it
		// would use has nobody on it and is no nearer the player than kSpawnNear; never a place a_used holds (one visit a
		// place in a fill); of those, the farthest from the player. a_at: its markers, the leader's first; false when none
		// is left (that visit comes in at the door, as usual)
		bool InsideSpot(int a_size, std::vector<RE::TESObjectREFR*>& a_used, std::vector<RE::TESObjectREFR*>& a_at)
		{
			a_at.clear();
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (!pc || a_size < 1) return false;
			const auto p = pc->GetPosition();
			auto usable = [&](RE::TESObjectREFR* a_s, float& a_nearest) {
				if (!a_s || a_s->GetParentCell() != pc->GetParentCell()) return false;
				const auto  d = a_s->GetPosition() - p;
				const float dist = std::sqrt(d.x * d.x + d.y * d.y);
				if (dist < kSpawnNear) return false;
				if (auto* pl = RE::ProcessLists::GetSingleton())
					for (auto& ah : pl->highActorHandles)
						if (auto a = ah.get(); a && a->GetParentCell() == a_s->GetParentCell() && a->GetPosition().GetDistance(a_s->GetPosition()) < 60.0f) return false;
				a_nearest = std::min(a_nearest, dist);
				return true;
			};
			std::vector<std::vector<RE::TESObjectREFR*>> places;
			if (a_size <= 4)
				for (const auto& c : kSpawnClusters) {
					auto& m = places.emplace_back();
					for (const auto id : c) m.push_back(Hall<RE::TESObjectREFR>(id));
				}
			if (a_size == 1)
				for (const auto id : kBoardSpots) places.push_back({ Hall<RE::TESObjectREFR>(id) });
			float best = -1.0f;
			for (const auto& m : places) {
				if (!m.front() || std::ranges::find(a_used, m.front()) != a_used.end()) continue;
				float nearest = 1.0e9f;
				bool  ok = true;
				for (int i = 0; i < a_size && ok; ++i) ok = usable(m[i], nearest);
				if (ok && nearest > best) {
					best = nearest;
					a_at.assign(m.begin(), m.begin() + a_size);
				}
			}
			if (a_at.empty()) return false;
			a_used.push_back(a_at.front());
			return true;
		}

		// the door points free for a visit coming in now, in order: nobody on one, the player not beside it
		std::vector<RE::TESObjectREFR*> DoorPoints()
		{
			std::vector<RE::TESObjectREFR*> out;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* pl = RE::ProcessLists::GetSingleton();
			for (const auto id : kDoorPoints) {
				auto* d = Hall<RE::TESObjectREFR>(id);
				if (!d || (pc && pc->GetParentCell() == d->GetParentCell() && pc->GetPosition().GetDistance(d->GetPosition()) < 120.0f)) continue;
				bool taken = false;
				if (pl)
					for (auto& ah : pl->highActorHandles)
						if (auto a = ah.get(); a && a->GetParentCell() == d->GetParentCell() && a->GetPosition().GetDistance(d->GetPosition()) < 60.0f) taken = true;
				if (!taken) out.push_back(d);
			}
			return out;
		}

		// the player clear of the front door: kDoorClear from its way in (a door point the player stands on is skipped by
		// DoorPoints)
		bool DoorClear(RE::PlayerCharacter* a_pc)
		{
			if (!a_pc) return false;
			auto* doorOut = Hall<RE::TESObjectREFR>(kFrontDoorOut);
			const auto* tp = doorOut ? doorOut->extraList.GetByType<RE::ExtraTeleport>() : nullptr;
			return !tp || !tp->teleportData || a_pc->GetPosition().GetDistance(tp->teleportData->position) >= kDoorClear;
		}

		// one member's place: the i-th of a_at (already in), else the next free door point
		struct Places
		{
			const std::vector<RE::TESObjectREFR*>* at = nullptr;
			std::vector<RE::TESObjectREFR*>        door = DoorPoints();
			std::size_t                            nextDoor = 0;
			RE::TESObjectREFR* Inside(std::size_t a_i) const { return at && a_i < at->size() ? (*at)[a_i] : nullptr; }
			RE::TESObjectREFR* Door(std::size_t a_i) { return Inside(a_i) || nextDoor >= door.size() ? nullptr : door[nextDoor++]; }
		};

		// a due visit held back, and why: said once for each reason in each part of each day (the beat tries again every five seconds)
		std::set<std::pair<int, std::string>> g_heldSaid;
		void HeldBack(int a_partKey, std::string_view a_why)
		{
			if (g_heldSaid.insert({ a_partKey, std::string(a_why) }).second) SKSE::log::info("Visitors: a visit due, not made yet: {}", a_why);
		}

		// a visit of a_count (as many as the hall has room for) at the door, each on a door point of their own, or, a_at
		// given, already in: each on their own marker of a_at, in order
		int ArriveLocked(int a_count, const std::vector<RE::TESObjectREFR*>* a_at = nullptr)
		{
			const int n = std::clamp(a_count, 1, PeopleCap() - static_cast<int>(g_visitors.size()));
			if (n <= 0) return 0;
			const int party = g_nextParty++;
			int       cap = kRankCount - 2;   // the leader from the whole band; the crew at or below the leader's rank
			std::vector<RE::Actor*> made;     // (the first made leads: one not made is not the leader)
			Places    pl{ a_at };
			for (int i = 0; i < n; ++i)
				if (auto* a = Arrive(party, made.empty(), PartNow(), cap, pl.Inside(i), nullptr, pl.Door(i))) {
					if (made.empty()) cap = FromLevel(a->GetLevel());
					made.push_back(a);
				}
			NameParty(made);
			return static_cast<int>(made.size());
		}

		// a named party's visit (NamedParties.cpp: one party a week): its members, leader first, as one visit, each on a
		// door point of their own; a_at given, already in, each on their own marker of a_at in order, a party larger than
		// it taking a second place from a_used (InsideSpot) for the rest (one with none left comes in at the door)
		int ArriveNamedLocked(std::vector<RE::TESObjectREFR*>* a_at = nullptr, std::vector<RE::TESObjectREFR*>* a_used = nullptr)
		{
			const auto who = NamedParties::HallVisitStart();
			if (who.empty()) return 0;
			if (a_at && a_used && who.size() > a_at->size()) {
				std::vector<RE::TESObjectREFR*> more;
				if (InsideSpot(static_cast<int>(std::min<std::size_t>(4, who.size() - a_at->size())), *a_used, more)) a_at->insert(a_at->end(), more.begin(), more.end());
			}
			const int party = g_nextParty++;
			std::vector<RE::Actor*> made;
			Places pl{ a_at };
			for (std::size_t i = 0; i < who.size(); ++i)
				if (auto* a = Arrive(party, made.empty(), PartNow(), 0, pl.Inside(i), who[i], pl.Door(i))) made.push_back(a);
			if (!made.empty()) NamePartyAs(made, NamedParties::NameOf(made.front()));
			return static_cast<int>(made.size());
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
				if (a->IsDisabled()) {   // taken away (a named party's off the stage): kept on the list, deleted at the next load
					Remove(a);
					return RE::BSContainer::ForEachResult::kContinue;
				}
				if (a->IsDead()) {   // a body: lootable until it is far and unseen (Fallen.cpp)
					Fallen::Keep(a);
					return RE::BSContainer::ForEachResult::kContinue;
				}
				GuildCrimes(a);   // (one made before visitors had it, or a save that did not keep it)
				const auto h = a->GetHandle();
				if (std::ranges::any_of(g_visitors, [&](const Visitor& v) { return v.actor == h; })) return RE::BSContainer::ForEachResult::kContinue;
				if (std::ranges::find(g_held, h) != g_held.end()) return RE::BSContainer::ForEachResult::kContinue;
				// a step past the way out is another's: a tag-along's party (TagAlong.cpp's kTagStep), handed over (Forget) and
				// never a visit again
				if (a->GetFactionRank(step, false) > kLeave) return RE::BSContainer::ForEachResult::kContinue;
				Visitor v;
				v.actor = h;
				v.id = a->GetFormID();
				v.step = static_cast<std::int8_t>(std::clamp(a->GetFactionRank(step, false), 0, static_cast<int>(kLeave)));
				v.until = Hours() + 0.25f;
				v.party = g_nextParty++;
				v.part = PartNow();
				g_visitors.push_back(v);
				SKSE::log::info("Visitors: {:08X} taken up again at step {}", a->GetFormID(), v.step);
				return RE::BSContainer::ForEachResult::kContinue;
			});
		}

		// how many come: one, or (PartyPercent of visits) a party of two to four, as many as the hall has room for and
		// this part of the day wants
		// how many come in one visit: one, or (PartyPercent of visits) a party of two to four, while fewer than PartyCap
		// parties are in and the hall has room for the people
		int Size()
		{
			const int room = PeopleCap() - static_cast<int>(g_visitors.size());
			std::vector<int> parties;
			for (const auto& v : g_visitors)
				if (v.step != kLeave && !v.leader && std::ranges::find(parties, v.party) == parties.end()) parties.push_back(v.party);
			if (room <= 1 || static_cast<int>(parties.size()) >= PartyCap() || std::uniform_int_distribution<int>(0, 99)(g_rng) >= PartyPercent()) return 1;
			return std::uniform_int_distribution<int>(2, std::min(4, room))(g_rng);
		}
	}

	void SetEnabled(bool a_on) { g_percent = a_on ? 100 : 0; }
	void SetPercent(int a_percent) { g_percent = std::clamp(a_percent, 0, 200); }
	void SetPartyPercent(int a_percent) { g_partyPercent = std::clamp(a_percent, 0, 100); }
	int  Percent() { return g_percent; }
	int  PartyPercent() { return g_partyPercent; }

	RE::Actor* Make(RE::TESObjectREFR* a_at, int a_maxRank, int a_minRank) { return MakeAt(a_at, a_maxRank, a_minRank); }
	int        DrawLevel(int a_maxRank, int a_minRank) { return LevelAt(DrawPlace(a_maxRank, a_minRank)); }
	int        RollTemperFor(RE::Actor* a_actor) { return RollTemper(a_actor); }
	void       Unmake(RE::TESObjectREFR* a_ref) { Remove(a_ref); }
	void ApplyElfVoices()
	{
		int set = 0;
		for (const auto& [kind, voice] : kElfVoices) {
			auto* npc = RE::TESForm::LookupByID<RE::TESNPC>(kind);
			auto* vt = RE::TESForm::LookupByID<RE::BGSVoiceType>(voice);
			if (!npc || !vt) continue;
			if (!g_origVoice.contains(kind)) g_origVoice[kind] = npc->voiceType ? npc->voiceType->GetFormID() : 0;
			npc->voiceType = vt;
			++set;
		}
		SKSE::log::info("Visitors: {} High Elf adventurer kind(s) speak FemaleElfHaughty / MaleElfHaughty", set);
	}
	void       Discard(RE::TESObjectREFR* a_ref)
	{
		if (a_ref) Doom(a_ref, false);
	}
	std::string WaitsOn(RE::TESObjectREFR* a_ref) { return a_ref ? WaitsOnNow(a_ref) : std::string("gone"); }
	std::string WaitsOnHeld(RE::TESObjectREFR* a_ref) { return a_ref ? WaitsOnNow(a_ref, true) : std::string("gone"); }
	void       LoadingDone() { g_loadDone = std::chrono::steady_clock::now().time_since_epoch().count(); }
	bool       IsSettled() { return Settled(); }
	std::string OwnNameOf(RE::Actor* a_actor) { return OwnName(a_actor); }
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

	std::vector<RE::Actor*> GroupOf(RE::Actor* a_actor)
	{
		std::vector<RE::Actor*> out;
		if (!a_actor) return out;
		std::lock_guard l(g_lock);
		const auto h = a_actor->GetHandle();
		const auto it = std::ranges::find_if(g_visitors, [&](const Visitor& v) { return v.actor == h; });
		if (it == g_visitors.end()) return out;
		const int party = it->party;
		for (const bool lead : { true, false })
			for (auto& v : g_visitors)
				if ((v.actor == h || (party != 0 && v.party == party)) && v.leader == lead)
					if (auto a = v.actor.get(); a && !a->IsDeleted()) out.push_back(a.get());
		return out;
	}

	void Hold(RE::Actor* a_actor)
	{
		if (!a_actor) return;
		std::lock_guard l(g_lock);
		const auto h = a_actor->GetHandle();
		std::erase_if(g_visitors, [&](const Visitor& v) { return v.actor == h; });
		if (std::ranges::find(g_held, h) == g_held.end()) g_held.push_back(h);
	}

	void Unhold(RE::Actor* a_actor)
	{
		if (!a_actor) return;
		std::lock_guard l(g_lock);
		std::erase(g_held, a_actor->GetHandle());
	}

	bool Held(RE::Actor* a_actor)
	{
		if (!a_actor) return false;
		std::lock_guard l(g_lock);
		return std::ranges::find(g_held, a_actor->GetHandle()) != g_held.end();
	}

	void Forget(RE::Actor* a_actor)
	{
		if (!a_actor) return;
		std::lock_guard l(g_lock);
		const auto h = a_actor->GetHandle();
		std::erase_if(g_visitors, [&](const Visitor& v) { return v.actor == h; });
		std::erase(g_held, h);
	}

	void LeaveParty(RE::Actor* a_actor) { LeaveBand(a_actor); }

	void NoGuildCrimes(RE::Actor* a_actor)
	{
		auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
		auto* guild = Hall<RE::TESFaction>(kGuildFaction);
		if (npc && guild && npc->IsUnique() && npc->crimeFaction == guild) npc->crimeFaction = nullptr;   // (npcgen's Named records have none)
	}

	void QuitParty(RE::Actor* a_actor)
	{
		if (!a_actor || g_bandCount.load() == 0) return;
		std::lock_guard l(g_bandLock);
		const auto [b, i] = BandOf(a_actor);
		if (!b) return;
		b->who.erase(b->who.begin() + static_cast<std::ptrdiff_t>(i));
		if (i == 0) LeadByRank(*b, "its leader left it");
		EndEmptyBands();
	}

	std::uint32_t SeverBusy(RE::Actor* a_actor)
	{
		if (!a_actor || std::this_thread::get_id() != g_gameThread.load()) return 0;
		auto* fn = SeverBusyReasons();
		return fn ? fn(a_actor->GetFormID()) : 0;
	}

	With WithPlayer(RE::Actor* a_actor, bool a_packages)
	{
		if (!a_actor || a_actor->IsDead() || a_actor->IsDisabled() || a_actor->IsDeleted() || (a_actor->GetFormID() >> 24) != 0xFF) return With::kNo;
		if (auto* recruits = Hall<RE::TESFaction>(kRecruitsFaction); recruits && a_actor->IsInFaction(recruits)) return With::kNo;
		if (a_actor->IsPlayerTeammate()) return With::kCompanion;
		const auto busy = SeverBusy(a_actor);
		if (busy & kSeverCompanion) return With::kCompanion;
		if (busy & (kSeverLed | kSeverWaiting | kSeverTravelling)) return With::kAlong;
		return a_packages && FollowsPlayer(a_actor) ? With::kAlong : With::kNo;
	}

	void LetGo(RE::Actor* a_actor, With a_with)
	{
		if (!a_actor || a_with == With::kNo) return;
		// (no EvaluatePackage: the other mod's package leads them now, and is left to)
		if (auto* f = Hall<RE::TESFaction>(kStepFaction); f && a_actor->GetFactionRank(f, false) != kWithPlayerStep) a_actor->AddToFaction(f, kWithPlayerStep);
		Recruit::TakeOver(a_actor, a_with == With::kCompanion);
	}

	void UnmakeReplaced(RE::TESObjectREFR* a_ref) { Remove(a_ref, true); }

	void NameParty(const std::vector<RE::Actor*>& a_party) { NamePartyAs(a_party, {}); }

	nlohmann::json SaveBands()
	{
		auto            out = nlohmann::json::array();
		std::lock_guard l(g_bandLock);
		for (auto& b : g_bands) {
			auto who = nlohmann::json::array();
			for (auto& m : b.who) who.push_back({ { "id", m.id }, { "away", m.away } });
			out.push_back({ { "name", b.name }, { "slot", b.slot }, { "who", who } });
		}
		return out;
	}

	void LoadBands(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_bandLock);
		g_savedBands = a_j.is_array() ? a_j : nlohmann::json();
	}

	void RevertBands()
	{
		std::lock_guard l(g_bandLock);
		g_savedBands = nullptr;
	}

	nlohmann::json SaveDoomed()
	{
		auto            out = nlohmann::json::array();
		std::lock_guard l(g_doomLock);
		for (auto& d : g_doomed)
			if (auto r = d.ref.get(); r && !r->IsDeleted()) out.push_back(r->GetFormID());
		return out;
	}

	void LoadDoomed(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_doomLock);
		g_savedDoomed = a_j.is_array() ? a_j : nlohmann::json();
	}

	void RevertDoomed()
	{
		std::lock_guard l(g_doomLock);
		g_savedDoomed = nullptr;
	}

	std::string DebugDoomed()
	{
		std::lock_guard l(g_doomLock);
		std::string     out = fmt::format("{} on the list (beat {})", g_doomed.size(), g_beat);
		for (auto& d : g_doomed) {
			auto r = d.ref.get();
			if (!r) {
				out += "\n   (gone)";
				continue;
			}
			const auto on = d.off ? std::string() : WaitsOnNow(r.get());
			out += fmt::format("\n   {:08X} {}: {}{}", r->GetFormID(), r->GetName(),
				d.off ? (r->As<RE::Actor>() ? "disabled, deleted at the next load" : "disabled, deleted on a later beat")
				      : fmt::format("waiting {} beats{}", g_beat - d.since, d.stage ? " to go off the stage" : ""),
				d.off ? "" : on.empty() ? ", free to go" : ": " + on);
		}
		return out;
	}

	void NamePartyAs(const std::vector<RE::Actor*>& a_party, const std::string& a_name)
	{
		std::vector<RE::Actor*> who;
		for (auto* a : a_party)
			if (a && std::ranges::find(who, a) == who.end()) who.push_back(a);
		if (who.size() < 2) return;
		const auto leader = OwnName(who.front());
		Band       b;
		{
			std::lock_guard l(g_bandLock);
			// (two parties about under one name: drawn again, a few times; a named party's is its own)
			if (!a_name.empty()) b.name = a_name;
			for (int tries = 0; tries < 8 && a_name.empty(); ++tries) {
				b.name = DrawPartyName(leader, g_rng);
				if (std::ranges::none_of(g_bands, [&](const Band& o) { return o.name == b.name; })) break;
			}
			for (int k = 0; k < kPartySlots && b.slot < 0; ++k)
				if (const int s = (g_nextSlot + k) % kPartySlots; std::ranges::none_of(g_bands, [&](const Band& o) { return o.slot == s; })) {
					b.slot = s;
					g_nextSlot = (s + 1) % kPartySlots;
				}
			for (auto* a : who) {
				for (auto& o : g_bands) std::erase_if(o.who, [&](const Member& m) { return !m.away && m.id == a->GetFormID(); });
				b.who.push_back({ a->GetFormID(), a->GetHandle() });
			}
			EndEmptyBands();
			g_bands.push_back(b);
			g_bandCount = static_cast<int>(g_bands.size());
		}
		SKSE::log::info("Visitors: a party of {} is {} (led by {:08X}{}{}), slot {}", who.size(), b.name, who.front()->GetFormID(), leader.empty() ? "" : " ", leader, b.slot);
	}

	void LeadParty(RE::Actor* a_actor)
	{
		if (!a_actor || g_bandCount.load() == 0) return;
		std::string name;
		{
			std::lock_guard l(g_bandLock);
			auto [b, i] = BandOf(a_actor);
			// (a leader taken away, gone out of the hall or from sight, stays its leader: only a death or their own leaving,
			// QuitParty, hands the lead on)
			if (!b || i == 0 || b->who[0].away) return;
			std::swap(b->who[0], b->who[i]);
			name = b->name;
		}
		SKSE::log::info("Visitors: {:08X} leads {} now", a_actor->GetFormID(), name);
	}

	PartyInfo PartyOf(RE::Actor* a_actor)
	{
		if (!a_actor || g_bandCount.load(std::memory_order_relaxed) == 0) return {};
		std::lock_guard l(g_bandLock);
		const auto [b, i] = BandOf(a_actor);
		return b ? PartyInfo{ b->name, i == 0 } : PartyInfo{};
	}

	bool LeadsParty(RE::Actor* a_actor)
	{
		if (!a_actor || g_bandCount.load(std::memory_order_relaxed) == 0) return false;
		std::lock_guard l(g_bandLock);
		const auto [b, i] = BandOf(a_actor);
		return b && i == 0;
	}

	int PartyTie(RE::Actor* a_actor)
	{
		if (!a_actor || g_bandCount.load() == 0) return -1;
		std::lock_guard l(g_bandLock);
		const auto [b, i] = BandOf(a_actor);
		if (!b || b->slot < 0) return -1;
		return (i == 0 ? kPartyTieLeads : kPartyTieMember) + b->slot;
	}

	nlohmann::json PartiesJson()
	{
		std::vector<std::pair<std::string, std::vector<RE::ActorHandle>>> slots(kPartySlots);
		{
			std::lock_guard l(g_bandLock);
			for (auto& b : g_bands)
				if (b.slot >= 0 && b.slot < kPartySlots) {
					slots[b.slot].first = b.name;
					for (auto& m : b.who) slots[b.slot].second.push_back(m.actor);
				}
		}
		auto out = nlohmann::json::array();
		for (auto& [name, who] : slots) {
			const auto [members, leader] = name.empty() ? std::pair<std::string, std::string>{} : MembersText(who);
			out.push_back({ { "name", Utf8(name) }, { "leader", leader }, { "members", members } });
		}
		return out;
	}

	nlohmann::json PartyJson(RE::Actor* a_actor)
	{
		if (!a_actor || g_bandCount.load() == 0) return nullptr;
		std::string                  name;
		bool                         leads = false;
		std::vector<RE::ActorHandle> who;
		{
			std::lock_guard l(g_bandLock);
			const auto [b, i] = BandOf(a_actor);
			if (!b) return nullptr;
			name = b->name;
			leads = i == 0;
			for (auto& m : b->who) who.push_back(m.actor);
		}
		const auto [members, leader] = MembersText(who);
		return { { "name", Utf8(name) }, { "leads", leads }, { "leader", leader }, { "members", members } };
	}

	// a save made with visitors in the hall holds them as created references: loaded anywhere else, they are taken away
	// (in the hall, the first beat takes them up again, Adopt); the road's own are Roads.cpp's. What the save holds taken
	// away (the co-save's list, and any adventurer disabled): an actor of ours disabled is deleted now, at the load, before
	// anything runs on it (a named party's is only kept off the stage); the rest goes on through the list
	void OnGameLoaded()
	{
		// trade as this save left it (the menu's own setting reaches the DLL later, from Papyrus)
		if (auto* on = Hall<RE::TESGlobal>(kTradeOnGlobal)) g_tradeOn = on->value != 0.0f;
		std::lock_guard l(g_lock);
		g_visitors.clear();
		g_held.clear();
		g_outSince = -1.0f;
		std::vector<RE::TESObjectREFR*> saved;
		{
			std::lock_guard d(g_doomLock);
			g_doomed.clear();   // (handles from the game before)
			if (g_savedDoomed.is_array())
				for (auto& id : g_savedDoomed)
					if (auto* r = id.is_number_unsigned() ? RE::TESForm::LookupByID<RE::TESObjectREFR>(id.get<RE::FormID>()) : nullptr; r && !r->IsDeleted())
						saved.push_back(r);
			g_savedDoomed = nullptr;
		}
		int        deleted = 0;
		const auto gone = [&](RE::TESObjectREFR* a_ref) {
			auto* a = a_ref->As<RE::Actor>();
			if (a && a->IsDisabled() && !a->Is3DLoaded() && (a->GetFormID() >> 24) == 0xFF && !NamedParties::IsNamed(a)) {
				a->SetDelete(true);
				++deleted;
			} else
				Remove(a_ref);
		};
		{
			std::lock_guard b(g_bandLock);
			g_bands.clear();
			g_bandCount = 0;
			// the co-save's parties: each member still in the world (a FormID made at run time is the save's own), the leader
			// away kept as away; a leader gone from the world hands the lead on as a death does; a party with nobody left is gone
			int kept = 0, members = 0;
			if (g_savedBands.is_array())
				for (auto& s : g_savedBands) {
					Band nb;
					nb.name = s.value("name", std::string{});
					nb.slot = s.value("slot", -1);
					bool leaderLost = false;
					std::size_t i = 0;
					for (auto& m : s.value("who", nlohmann::json::array())) {
						const auto id = m.value("id", 0u);
						if (m.value("away", false)) nb.who.push_back({ id, {}, true });
						else if (auto* a = RE::TESForm::LookupByID<RE::Actor>(id); a && !a->IsDeleted() && !a->IsDisabled() && !a->IsDead())
							nb.who.push_back({ id, a->GetHandle() });
						else if (i == 0)
							leaderLost = true;
						++i;
					}
					if (nb.name.empty() || std::ranges::none_of(nb.who, [](const Member& m) { return !m.away; })) continue;
					if (leaderLost) LeadByRank(nb, "its leader gone from the world");
					g_bands.push_back(std::move(nb));
					++kept;
					members += static_cast<int>(g_bands.back().who.size());
				}
			g_savedBands = nullptr;
			g_bandCount = static_cast<int>(g_bands.size());
			for (auto& o : g_bands)
				if (o.slot >= 0) g_nextSlot = (o.slot + 1) % kPartySlots;
			if (kept) SKSE::log::info("Visitors: {} part{} taken up again from the save ({} member(s))", kept, kept == 1 ? "y" : "ies", members);
		}
		for (auto* r : saved) gone(r);   // (after the parties are rebuilt: one still enabled leaves its party as it goes)
		auto* visitor = Hall<RE::TESFaction>(kVisitorFaction);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!visitor || !pc) {
			if (deleted) SKSE::log::info("Visitors: {} taken away before the save deleted at the load", deleted);
			return;
		}
		const bool inHall = InMainHall(pc);
		std::vector<RE::Actor*> left, disabled;
		{
			const auto& [map, lock] = RE::TESForm::GetAllForms();
			const RE::BSReadLockGuard g{ lock.get() };
			if (map)
				for (auto& [id, form] : *map)
					if (id >= 0xFF000000)
						if (auto* a = form ? form->As<RE::Actor>() : nullptr; a && !a->IsDeleted() && a->GetFactionRank(visitor, false) >= 0) {
							// one taken away before the save (a visitor or the road's), disabled and not yet deleted: deleted now
							if (a->IsDisabled()) {
								disabled.push_back(a);
								continue;
							}
							const int step = StepOf(a);
							// (a hall challenger the co-save's challenge held outside: Challenge.cpp takes it up again)
							if (!inHall && step >= 0 && step <= kLeave && !Challenge::HeldBySave(a)) left.push_back(a);
						}
		}
		for (auto* a : disabled) gone(a);
		if (deleted) SKSE::log::info("Visitors: {} taken away before the save deleted at the load", deleted);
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

	int  Temper(RE::Actor* a_actor)
	{
		auto* f = Hall<RE::TESFaction>(kTemperFaction);
		return a_actor && f ? a_actor->GetFactionRank(f, false) : -1;
	}
	void SetTradeOn(bool a_on)
	{
		g_tradeOn = a_on;
		if (auto* g = Hall<RE::TESGlobal>(kTradeOnGlobal)) g->value = a_on ? 1.0f : 0.0f;   // (the log: Papyrus.cpp's one line for the switches)
	}
	bool TradeOn() { return g_tradeOn; }

	bool Trades(RE::Actor* a_actor)
	{
		if (!a_actor || !g_tradeOn) return false;
		for (const auto id : kVendorFactions)
			if (auto* vendor = Hall<RE::TESFaction>(id); vendor && a_actor->GetFactionRank(vendor, false) >= 0) return true;
		return false;
	}
	std::string Brief(RE::Actor* a_actor)
	{
		if (!a_actor) return "gone";
		constexpr const char* kTempers[] = { "Friendly", "Coin-minded", "Arrogant", "Brute" };
		const int t = Temper(a_actor);
		int       wares = -1;
		for (int r = 0; r < static_cast<int>(kVendorFactions.size()); ++r)
			if (auto* vendor = Hall<RE::TESFaction>(kVendorFactions[r]); vendor && a_actor->GetFactionRank(vendor, false) >= 0) wares = r;
		return fmt::format("level {} rank {}, {}, {}", a_actor->GetLevel(), Letter(RankOf(a_actor)), t >= 0 && t <= 3 ? kTempers[t] : "no temperament",
			wares >= 0 ? fmt::format("trades {}'s wares", Letter(wares)) : "does not trade");
	}
	void DebugForceTemper(int a_temper) { g_forceTemper = std::clamp(a_temper, -1, 3); }
	void DebugSetTemper(RE::Actor* a_actor, int a_temper) { SetTemper(a_actor, std::clamp(a_temper, -1, 3)); }
	bool VoiceFits(RE::Actor* a_actor, int a_temper)
	{
		const auto* t = a_actor && a_temper >= 0 && a_temper <= 3 ? TempersOf(a_actor) : nullptr;
		return t && t->weight[a_temper] > 0;
	}

	std::string DebugDescribe()
	{
		auto* visitor = Hall<RE::TESFaction>(kVisitorFaction);
		auto* dh = RE::TESDataHandler::GetSingleton();
		auto* wanderer = dh ? dh->LookupForm<RE::TESFaction>(0xC80, "AdventurersGuild.esp") : nullptr;
		auto* pl = RE::ProcessLists::GetSingleton();
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!visitor || !pl || !pc) return "no hall records or no game";
		constexpr const char* kNames[] = { "Friendly", "Coin-minded", "Arrogant", "Brute" };
		std::string out = fmt::format("forced temperament {}; Random Adventurers {}%, parties {}%; the player's place {:.2f}", g_forceTemper.load(), g_percent.load(), g_partyPercent.load(), PlayerPlace());
		for (auto& h : pl->highActorHandles) {
			auto a = h.get();
			if (!a || a->IsDead() || !a->IsInFaction(visitor)) continue;
			const int  t = Temper(a.get());
			auto*      vt = a->GetActorBase() ? a->GetActorBase()->GetVoiceType() : nullptr;
			const int  rank = wanderer ? a->GetFactionRank(wanderer, false) : -1;
			std::string trades = "no";
			for (std::size_t r = 0; r < kVendorFactions.size(); ++r)
				if (auto* vendor = Hall<RE::TESFaction>(kVendorFactions[r]); vendor && a->IsInFaction(vendor)) trades = fmt::format("{}'s wares", "EDCBA"[r]);
			const auto party = PartyOf(a.get());
			out += fmt::format("\n{:08X} {} lvl {} rank {} voice {:06X} {} trades {} {:.0f} away, {}", a->GetFormID(), a->GetDisplayFullName(), a->GetLevel(), rank,
				vt ? vt->GetFormID() & 0xFFFFFF : 0u, t >= 0 && t <= 3 ? kNames[t] : "no temperament", trades, a->GetPosition().GetDistance(pc->GetPosition()),
				party.name.empty() ? std::string("in no party") : fmt::format("{} {} (tie {})", party.leads ? "leads" : "in", party.name, PartyTie(a.get())));
		}
		{
			std::lock_guard l(g_bandLock);
			out += fmt::format("\n{} part{} named:", g_bands.size(), g_bands.size() == 1 ? "y" : "ies");
			for (auto& b : g_bands) {
				out += fmt::format("\n  {} (slot {}):", b.name, b.slot);
				for (std::size_t i = 0; i < b.who.size(); ++i) out += fmt::format(" {:08X}{}", b.who[i].id, i == 0 ? (b.who[i].away ? " (leads, away)" : " (leads)") : "");
			}
		}
		return out;
	}

	int Active()
	{
		std::lock_guard l(g_lock);
		return static_cast<int>(g_visitors.size());
	}

	std::vector<std::pair<RE::Actor*, int>> InHall()
	{
		std::vector<std::pair<RE::Actor*, int>> out;
		std::lock_guard l(g_lock);
		for (auto& v : g_visitors)
			if (auto a = v.actor.get(); a && !a->IsDeleted() && !a->IsDead())
				out.emplace_back(a.get(), v.step);
		return out;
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
		g_gameThread = std::this_thread::get_id();
		DeleteDoomed();   // (first, and with or without the hall: what was taken away is deleted on its beat)
		PruneBands();
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* cal = RE::Calendar::GetSingleton();
		if (!pc || !cal || !GuildHall::Loaded()) return;
		const float now = Hours();
		const bool  skipped = g_lastTick >= 0.0f && now - g_lastTick > 2.0f;   // a wait or a sleep: those who were here have gone
		g_lastTick = now;
		const bool inHall = GuildHall::PlayerInHall();
		static bool wasIn = false;
		static bool fill = false;   // the player came into the hall, or waited or slept: the hall filled to its number at once
		if ((inHall && !wasIn) || skipped) fill = true;
		if (!inHall) fill = false;
		if (inHall && InMainHall(pc) && (!wasIn || g_visitors.empty())) Adopt();
		wasIn = inHall;
		if (inHall) g_outSince = -1.0f;
		else if (g_outSince < 0.0f) g_outSince = now;
		// out for a while (or a wait, a sleep, a fast travel): by then its cell is out and nobody sees one go. Taken away at once
		// on leaving, they waited out the loading screens (WaitsOnNow) and went after a quick return, in front of the player
		const bool away = !inHall && now - g_outSince >= kAwayHours;

		// the one the player is talking to, and their party: kept where they are until the talk ends, none of them sent on or
		// out (a job asked of a party's leader found the party gone out of the door by the answer)
		RE::ActorHandle talkTo;
		int             talkParty = 0;
		if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))
			if (auto* mtm = RE::MenuTopicManager::GetSingleton())
				if (auto s = mtm->speaker.get(); s && s->As<RE::Actor>()) {
					talkTo = s->As<RE::Actor>()->GetHandle();
					if (const auto it = std::ranges::find_if(g_visitors, [&](const Visitor& v) { return v.actor == talkTo; }); it != g_visitors.end()) talkParty = it->party;
				}
		auto inTalk = [&](const Visitor& v) { return talkTo && (v.actor == talkTo || (talkParty != 0 && v.party == talkParty)); };

		// the ones here: gone once the player has been out of the hall for a while (away); out of the door, or done, once
		// unseen. A body is left lootable where they fell (Fallen.cpp: taken away only once far and unseen)
		std::erase_if(g_visitors, [&](Visitor& v) {
			auto a = v.actor.get();
			if (!a) {   // (only one made temporary, as a save from an older version can hold: the engine freed him with his cell)
				SKSE::log::warn("Visitors: {:08X} was freed with its cell before it was taken away: left in the world", v.id);
				return true;
			}
			if (a->IsDead()) {
				Fallen::Keep(a.get());
				return true;
			}
			if (away || (skipped && !Seen(a.get()))) { Remove(a.get()); return true; }
			if (v.step == kLeave && !inTalk(v) && (!InMainHall(a.get()) || now > v.until) && !Seen(a.get())) {
				SKSE::log::info("Visitors: {:08X} gone out", a->GetFormID());
				Remove(a.get());
				return true;
			}
			return false;
		});
		if (!inHall) { g_nextArrival = -1.0f; return; }

		for (auto& v : g_visitors) {
			auto a = v.actor.get();
			// a few game minutes after being made on a marker, far above it: pushed up out of the floor (onto furniture, or
			// the floor above), which a marker of their own should never let happen
			if (a && v.madeAt >= 0.0f && now - v.madeAt > 0.05f) {
				v.madeAt = -1.0f;
				if (const float up = a->GetPositionZ() - v.madeZ; up > 100.0f)
					SKSE::log::warn("Visitors: {:08X} made on {:08X} is {:.0f} above it at ({:.0f}, {:.0f}, {:.0f})", a->GetFormID(), v.madeOn, up, a->GetPositionX(),
						a->GetPositionY(), a->GetPositionZ());
			}
			if (!a || a->IsDead() || a->IsInCombat() || inTalk(v)) continue;   // a fight, or a talk with the player, holds the visit where it is
			if (!v.there) {
				auto [spot, within] = SpotOf(v.step);
				if (!spot || (a->GetParentCell() == spot->GetParentCell() && a->GetPosition().GetDistance(spot->GetPosition()) < within)) {
					v.there = true;
					v.until = now + v.stay;
				}
			}
			const bool inTheWay = (v.step >= kBoard1 && v.step < kCounterDay && PlayerAtBoard()) || ((v.step == kCounterDay || v.step == kCounterEve) && PlayerAtCounter(v.step));
			if (now >= v.until && !v.there && !inTheWay) {   // (a watch: the walk's time ran out before they got there)
				auto* spot = SpotOf(v.step).first;
				SKSE::log::info("Visitors: {:08X} gave up the walk to step {}: at ({:.0f}, {:.0f}, {:.0f}){}", v.id, v.step, a->GetPositionX(), a->GetPositionY(),
					a->GetPositionZ(), spot ? fmt::format(", {:.0f} from its spot {:08X}{}", a->GetPosition().GetDistance(spot->GetPosition()), spot->GetFormID(),
					                                     a->GetParentCell() != spot->GetParentCell() ? " in another cell" : "")
					                        : std::string());
			}
			if (now >= v.until || inTheWay) Advance(v);
		}

		// a new visit, while the player is in the main hall: the hall holds two to four visits in the morning and through the
		// day and four to six of an evening (picked once for each part of each day; one alone or one party counts one), and
		// when fewer are in than that, the next comes in after a while: in the morning 20 to 40 minutes, through the day
		// 10 to 30, of an evening 14 to 42 (shorter waits for the larger numbers, so the hall fills in about an hour or two
		// of game time). Random Adventurers scales both: the number held (a fraction rounded up or down by chance) and the
		// wait.
		const Part part = PartOf(cal->GetHour());
		const int  pct = g_percent;
		if (pct <= 0 || !InMainHall(pc) || part == kNone) { g_nextArrival = -1.0f; return; }
		if (const int key = static_cast<int>(now / 24.0f) * 4 + part; key != g_targetOf) {
			g_targetOf = key;
			g_heldSaid.clear();
			const int   base = part == kEvening ? std::uniform_int_distribution<int>(4, 6)(g_rng) : std::uniform_int_distribution<int>(2, 4)(g_rng);
			const float want = static_cast<float>(base * pct) / 100.0f;
			g_target = std::min(PeopleCap(), static_cast<int>(want) + (Between(0.0f, 1.0f) < want - std::floor(want) ? 1 : 0));
		}
		// the visits in (a party counts once, by its leader; one taken up again from a save counts alone)
		int here = static_cast<int>(std::ranges::count_if(g_visitors, [](const Visitor& v) { return v.step != kLeave && v.leader; }));
		// the player just came in (or waited or slept): the hall already holds its number, made inside, each on a marker of
		// their own; a visit with no free place left comes in at the door as usual
		if (fill) {
			fill = false;
			std::vector<RE::TESObjectREFR*> used, at;
			while (here < g_target && static_cast<int>(g_visitors.size()) < PeopleCap()) {
				// (a named party: a whole cluster, its size known only once its visit starts)
				if (NamedParties::HallVisitDue()) {
					if (!InsideSpot(4, used, at)) break;
					if (ArriveNamedLocked(&at, &used) > 0) {
						++here;
						continue;
					}
				}
				const int n = Size();
				if (!InsideSpot(n, used, at)) break;   // (no free place inside: the rest come in at the door)
				if (ArriveLocked(n, &at) == 0) {
					HeldBack(g_targetOf, "nobody made inside as the player came in (the lines above say why)");
					break;
				}
				++here;
			}
		}
		// a named party's visit day: they come whatever the number held (one party a week), once the door is clear
		if (NamedParties::HallVisitDue()) {
			if (!DoorClear(pc)) HeldBack(g_targetOf, "a named party's visit: the player is at the front door");
			else if (ArriveNamedLocked() > 0) ++here;
			else HeldBack(g_targetOf, "a named party's visit: none of them made (the lines above say why)");
		}
		if (here >= g_target || static_cast<int>(g_visitors.size()) >= PeopleCap()) { g_nextArrival = -1.0f; return; }
		if (g_nextArrival < 0.0f) {
			g_nextArrival = now + (part == kMorning ? Between(0.33f, 0.67f) : part == kDay ? Between(0.17f, 0.5f) : Between(0.23f, 0.7f)) * 100.0f / static_cast<float>(pct);
			return;
		}
		if (now < g_nextArrival) return;
		// nobody steps in on top of the player: the next one waits until the player is clear of the door
		if (!DoorClear(pc)) {
			HeldBack(g_targetOf, "the player is at the front door");
			return;
		}
		if ((!NamedParties::HallVisitDue() || ArriveNamedLocked() == 0) && ArriveLocked(Size()) == 0)
			HeldBack(g_targetOf, "nobody made at the door (the lines above say why)");
		g_nextArrival = -1.0f;
	}
}
