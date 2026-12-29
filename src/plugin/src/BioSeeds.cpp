// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#include "BioSeeds.h"
#include "NamedParties.h"
#include "Recruit.h"
#include "Visitors.h"

#include "../external/skyrimnet/PublicAPI.h"

#include <algorithm>
#include <fstream>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace AG::BioSeeds
{
	namespace
	{
		// as far as SkyrimNet and CHIM list the people near the player (AdvActions' snapshot)
		constexpr float         kReach = 4096.0f;
		// the draw's own salt: not the lost card's roll (Adventurers.cpp), nor the stay-home one, for the same FormID
		constexpr std::uint64_t kSalt = 0xB105EED5C0FFEE11ull;

		struct Seed
		{
			std::string             id, text;
			std::vector<RE::FormID> races;   // empty: any
		};

		struct Flavour
		{
			std::string                     id, text;
			std::unordered_set<std::string> notWith;   // seeds and flavours, both ways (LoadConfig adds the other way)
			std::vector<int>                tempers;   // empty: any
		};

		struct Deck
		{
			int                  percent = 50;
			std::vector<Seed>    seeds;
			std::vector<Flavour> flavours;
			std::unordered_map<std::string, std::vector<std::string>> leaders;   // by the party's id: the bio's lines
		};

		// a pick by its ids: what is kept, and what the snapshot is made from
		struct Pick
		{
			std::string              seed;
			std::vector<std::string> flavours;
		};

		struct Kept
		{
			RE::FormID base = 0;   // the actor's base then: another actor later given the same FormID is not them
			Pick       pick;
		};

		std::mutex                             g_lock;   // the deck, the kept and the snapshot
		Deck                                   g_deck;
		std::unordered_map<RE::FormID, Kept>   g_kept;   // recruits and crew members
		std::unordered_map<RE::FormID, Text>   g_snap;   // written on the beat, read on SkyrimNet's threads

		// splitmix64, stepped: one well-mixed stream per FormID
		struct Rng
		{
			std::uint64_t s;
			std::uint64_t Next()
			{
				std::uint64_t z = (s += 0x9E3779B97F4A7C15ull);
				z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
				z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
				return z ^ (z >> 31);
			}
			std::uint32_t Below(std::uint32_t a_n) { return a_n ? static_cast<std::uint32_t>(Next() % a_n) : 0; }
		};

		const Seed* SeedById(const std::string& a_id)
		{
			for (auto& s : g_deck.seeds)
				if (s.id == a_id) return &s;
			return nullptr;
		}

		const Flavour* FlavourById(const std::string& a_id)
		{
			for (auto& f : g_deck.flavours)
				if (f.id == a_id) return &f;
			return nullptr;
		}

		// g_lock held. The draw for a_id (the actor's FormID) of a_race and a_temper (-1: none); an empty pick with no deck
		Pick Draw(RE::FormID a_id, RE::FormID a_race, int a_temper)
		{
			Pick pick;
			Rng  rng{ a_id ^ kSalt };
			std::vector<const Seed*> seeds;
			for (auto& s : g_deck.seeds)
				if (s.races.empty() || std::ranges::find(s.races, a_race) != s.races.end()) seeds.push_back(&s);
			if (seeds.empty()) return pick;
			pick.seed = seeds[rng.Below(static_cast<std::uint32_t>(seeds.size()))]->id;
			while (rng.Below(100) < static_cast<std::uint32_t>(std::clamp(g_deck.percent, 0, 100))) {
				std::vector<const Flavour*> open;
				for (auto& f : g_deck.flavours) {
					if (std::ranges::find(pick.flavours, f.id) != pick.flavours.end() || f.notWith.contains(pick.seed)) continue;
					if (!f.tempers.empty() && std::ranges::find(f.tempers, a_temper) == f.tempers.end()) continue;
					if (std::ranges::any_of(pick.flavours, [&](const std::string& p) { return f.notWith.contains(p); })) continue;
					open.push_back(&f);
				}
				if (open.empty()) break;
				pick.flavours.push_back(open[rng.Below(static_cast<std::uint32_t>(open.size()))]->id);
			}
			return pick;
		}

		// g_lock held. The texts of a pick: ids the deck no longer has are left out
		Text TextOf(const Pick& a_pick)
		{
			Text t;
			if (const auto* s = SeedById(a_pick.seed)) t.seed = s->text;
			for (auto& id : a_pick.flavours)
				if (const auto* f = FlavourById(id)) t.flavour += (t.flavour.empty() ? "" : " ") + f->text;
			return t;
		}

		std::string Ids(const std::vector<std::string>& a_ids)
		{
			std::string out;
			for (auto& id : a_ids) out += (out.empty() ? "" : " ") + id;
			return out;
		}

		RE::FormID BaseOf(RE::Actor* a_actor)
		{
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base ? base->GetFormID() : 0;
		}

		RE::FormID RaceOf(RE::Actor* a_actor)
		{
			auto* race = a_actor ? a_actor->GetRace() : nullptr;
			return race ? race->GetFormID() : 0;
		}

		// game thread. Who has a seed: none, one drawn afresh (a visitor), or one kept (a recruit, a crew member)
		enum class Who { kNone, kDrawn, kKept };
		Who WhoIs(RE::Actor* a_actor)
		{
			if (!a_actor || a_actor->IsPlayerRef() || NamedParties::IsLeader(a_actor)) return Who::kNone;
			if (NamedParties::IsNamed(a_actor) || Recruit::IsRecruit(a_actor)) return Who::kKept;
			return Visitors::IsVisitor(a_actor) ? Who::kDrawn : Who::kNone;
		}

		// g_lock held. a_actor's pick: their kept one where it is still theirs and its seed still in the deck, else drawn
		// (and kept, a_keep)
		Pick PickOf(RE::Actor* a_actor, bool a_keep, RE::FormID a_race, int a_temper)
		{
			const RE::FormID id = a_actor->GetFormID(), base = BaseOf(a_actor);
			if (const auto it = g_kept.find(id); it != g_kept.end()) {
				if (it->second.base == base && SeedById(it->second.pick.seed)) return it->second.pick;
				g_kept.erase(it);
			}
			auto pick = Draw(id, a_race, a_temper);
			if (a_keep && !pick.seed.empty()) {
				g_kept[id] = { base, pick };
				SKSE::log::info("BioSeeds: {:08X} {} keeps seed {}{}{}", id, a_actor->GetDisplayFullName(), pick.seed, pick.flavours.empty() ? "" : ", flavours ",
					Ids(pick.flavours));
			}
			return pick;
		}

		// a leader's bio by line: what it is, then the text (named_parties.json's leaders are fixed people)
		std::vector<std::string> ParseBio(const nlohmann::json& a_j)
		{
			std::vector<std::string> out;
			const auto line = [&](const char* a_key, const char* a_head, const char* a_tail) {
				if (const auto t = a_j.value(a_key, std::string()); !t.empty()) out.push_back(fmt::format("{}: {}{}", a_head, t, a_tail));
			};
			line("past", "Their past", " (background; mention only when it is relevant)");
			line("secret", "What they keep to themselves", " (they know this and do not volunteer it; others do not know it)");
			line("manner", "Manner", "");
			line("wants", "Wants", " (background; mention only when it is relevant)");
			line("ties", "Ties", " (background; mention only when it is relevant)");
			line("speech", "How they speak", "");
			return out;
		}

		std::vector<RE::FormID> ParseRaces(const nlohmann::json& a_j)
		{
			std::vector<RE::FormID> out;
			for (auto& v : a_j) out.push_back(static_cast<RE::FormID>(std::stoul(v.get<std::string>(), nullptr, 16)));
			return out;
		}
	}

	void LoadConfig()
	{
		Deck deck;
		try {
			std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/bio_seeds.json");
			if (!f) {
				SKSE::log::warn("BioSeeds: no bio_seeds.json: no adventurer is given a seed");
			} else {
				const auto j = nlohmann::json::parse(f, nullptr, true, true);
				deck.percent = j.value("flavourPercent", 50);
				for (auto& v : j.value("seeds", nlohmann::json::array()))
					deck.seeds.push_back({ v.at("id").get<std::string>(), v.at("text").get<std::string>(), ParseRaces(v.value("races", nlohmann::json::array())) });
				for (auto& v : j.value("flavours", nlohmann::json::array())) {
					Flavour fl{ v.at("id").get<std::string>(), v.at("text").get<std::string>(), {}, v.value("tempers", std::vector<int>{}) };
					for (auto& n : v.value("notWith", std::vector<std::string>{})) fl.notWith.insert(n);
					deck.flavours.push_back(std::move(fl));
				}
				for (auto& v : j.value("leaders", nlohmann::json::array())) deck.leaders[v.at("party").get<std::string>()] = ParseBio(v);
				// "notWith" both ways: a flavour another flavour excludes excludes it too
				for (auto& a : deck.flavours)
					for (auto& b : deck.flavours)
						if (a.notWith.contains(b.id)) b.notWith.insert(a.id);
			}
		} catch (const std::exception& e) {
			SKSE::log::error("BioSeeds: bio_seeds.json: {}: no adventurer is given a seed", e.what());
			deck = {};
		}
		std::lock_guard l(g_lock);
		g_deck = std::move(deck);
		SKSE::log::info("BioSeeds: {} seeds, {} flavours ({}% each), {} leaders' bios", g_deck.seeds.size(), g_deck.flavours.size(), g_deck.percent, g_deck.leaders.size());
	}

	void Register()
	{
		if (!PublicRegisterDecorator) return;
		const bool ok =
			PublicRegisterDecorator("ag_bio_seed", "Adventurers Guild: a random adventurer's past and drive, for their character (\"\" for anyone without one)",
				[](RE::Actor* a) { return Of(a).seed; }) &&
			PublicRegisterDecorator("ag_bio_flavour", "Adventurers Guild: a random adventurer's traits, likes or dislikes (\"\" for none)",
				[](RE::Actor* a) { return Of(a).flavour; }) &&
			PublicRegisterDecorator("ag_leader_bio", "Adventurers Guild: the bio of a named adventuring party's leader, a line for each part (\"\" for anyone else)",
				[](RE::Actor* a) {
					std::string out;
					for (auto& l : Of(a).bio) out += (out.empty() ? "- " : "\n- ") + l;
					return out;
				});
		SKSE::log::info("BioSeeds: the decorators {}", ok ? "registered" : "NOT all registered (a name taken?)");
	}

	void Beat()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* pl = RE::ProcessLists::GetSingleton();
		if (!pc || !pl) return;
		// who they are first, outside the lock (Recruit asks under its own)
		struct Seen
		{
			RE::Actor* actor;
			bool       keep;
			RE::FormID race;
			int        temper;
		};
		std::vector<Seen>                               seen;
		std::vector<std::pair<RE::FormID, std::string>> leaders;   // a named party's leader, the party's id
		for (auto& h : pl->highActorHandles) {
			auto a = h.get();
			if (!a || a->IsDead() || a->GetPosition().GetDistance(pc->GetPosition()) > kReach) continue;
			if (auto party = NamedParties::LeaderOf(a.get()); !party.empty()) leaders.emplace_back(a->GetFormID(), std::move(party));
			else if (const auto who = WhoIs(a.get()); who != Who::kNone) seen.push_back({ a.get(), who == Who::kKept, RaceOf(a.get()), Visitors::Temper(a.get()) });
		}
		std::lock_guard l(g_lock);
		g_snap.clear();
		for (auto& n : seen)
			if (auto t = TextOf(PickOf(n.actor, n.keep, n.race, n.temper)); !t.seed.empty()) g_snap.emplace(n.actor->GetFormID(), std::move(t));
		for (auto& [id, party] : leaders)
			if (const auto it = g_deck.leaders.find(party); it != g_deck.leaders.end()) g_snap.emplace(id, Text{ {}, {}, it->second });
	}

	void Carry(RE::Actor* a_from, RE::Actor* a_to)
	{
		if (!a_from || !a_to) return;
		const RE::FormID race = RaceOf(a_from);
		const int        temper = Visitors::Temper(a_from);
		std::lock_guard  l(g_lock);
		auto             pick = PickOf(a_from, false, race, temper);
		if (pick.seed.empty()) return;
		g_kept[a_to->GetFormID()] = { BaseOf(a_to), pick };
		g_kept.erase(a_from->GetFormID());
		SKSE::log::info("BioSeeds: {:08X} keeps {:08X}'s seed {}{}{}", a_to->GetFormID(), a_from->GetFormID(), pick.seed, pick.flavours.empty() ? "" : ", flavours ",
			Ids(pick.flavours));
	}

	Text Of(RE::Actor* a_actor)
	{
		const RE::FormID id = a_actor ? a_actor->GetFormID() : 0;
		std::lock_guard  l(g_lock);
		const auto       it = g_snap.find(id);
		return it != g_snap.end() ? it->second : Text{};
	}

	nlohmann::json ChimOf(RE::Actor* a_actor)
	{
		const auto t = Of(a_actor);
		if (!t.bio.empty()) return { { "bio", t.bio } };
		if (t.seed.empty()) return nullptr;
		return { { "seed", t.seed }, { "flavour", t.flavour } };
	}

	nlohmann::json Save()
	{
		std::lock_guard l(g_lock);
		auto            list = nlohmann::json::array();
		// only those still in the game as the same actor (a deleted reference's FormID comes again)
		for (auto it = g_kept.begin(); it != g_kept.end();) {
			auto* a = RE::TESForm::LookupByID<RE::Actor>(it->first);
			if (!a || a->IsDeleted() || BaseOf(a) != it->second.base) {
				it = g_kept.erase(it);
				continue;
			}
			list.push_back({ { "who", fmt::format("{:08X}", it->first) }, { "base", fmt::format("{:08X}", it->second.base) }, { "seed", it->second.pick.seed },
				{ "flavours", it->second.pick.flavours } });
			++it;
		}
		return { { "kept", list } };
	}

	void Load(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_lock);
		g_kept.clear();
		g_snap.clear();
		try {
			for (auto& v : a_j.value("kept", nlohmann::json::array()))
				g_kept[static_cast<RE::FormID>(std::stoul(v.value("who", std::string("0")), nullptr, 16))] = {
					static_cast<RE::FormID>(std::stoul(v.value("base", std::string("0")), nullptr, 16)),
					{ v.value("seed", std::string()), v.value("flavours", std::vector<std::string>{}) } };
		} catch (const std::exception& e) {
			SKSE::log::error("BioSeeds: co-save: {}", e.what());
		}
	}

	void Revert()
	{
		std::lock_guard l(g_lock);
		g_kept.clear();
		g_snap.clear();
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		std::string     out = fmt::format("bio seeds: {} seeds, {} flavours ({}% each); {} leaders' bios; {} kept; {} adventurer(s) with one near the player:", g_deck.seeds.size(),
				g_deck.flavours.size(), g_deck.percent, g_deck.leaders.size(), g_kept.size(), g_snap.size());
		for (const auto& [id, t] : g_snap) {
			auto*       a = RE::TESForm::LookupByID<RE::Actor>(id);
			const auto  k = g_kept.find(id);
			out += fmt::format("\n{:08X} {}{}: {}{}{}", id, a ? a->GetDisplayFullName() : "?", k != g_kept.end() ? " (kept)" : "", t.seed, t.flavour.empty() ? "" : " | ",
				t.flavour);
			for (auto& l : t.bio) out += "\n   " + l;
		}
		return out;
	}
}
