// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#pragma once

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <tuple>
#include <vector>

// Guild Wares (1.6.0): a gear piece bought at the counter and enchanted on the spot (wares.json). Weapons and armor come
// from the gear pool (2.0: the load order's ordinary gear by material, weighed by the player's exact level), jewelry from
// vanilla's leveled list at the player's level; its enchantment is made at run time the way the enchanting table makes
// one (BGSCreatedObjectManager + InventoryChanges::EnchantObject), from vanilla's base enchantments at a strength set by
// the tier: Guild (weak), Blessed (strong), Cursed (twice the strongest vanilla, plus a curse), Heroic (two effects).
// A worn Cursed Item carries its curse inside its enchantment; a cursed weapon's owner gets the curse as an ability
// (AdventurersGuild.esp 0xFE0+) while it is equipped.
namespace AG::Wares
{
	void Load();          // at kDataLoaded
	void OnGameLoaded();  // after the co-save is read: the curse abilities as the equipped weapons call for

	// the co-save's part (inside the Guild's JSON)
	nlohmann::json Saved();
	void           Restore(const nlohmann::json& a_j);  // an empty object on a new game or revert; never throws

	// What the counter offers: the tiers with a rank (a tier with rank -1 is not offered), in order, with the player's
	// text translated. A "hero" tier (Heroic) is offered to Hero of the Guild only (Guild::IsHero).
	struct Offer
	{
		int         tier{ 0 };
		std::string id;          // "cursed"
		std::string name, desc;  // "Cursed Box", what is in it
		int         rank{ 0 }, merit{ 0 }, reputation{ 0 }, gold{ 0 };
		bool        hero{ false };  // for Hero of the Guild only (the first one bought is free: Guild::HeroBoxFree)
	};
	std::vector<Offer> Offers();
	// The strongbox's sounds for a tier (wares.json "sounds"): (ms from the start of the notice, sound record FormID, dB
	// below the file at the default volume step). a_drums: MCM > Audio's Guild Drums set, else the game's own sounds.
	std::vector<std::tuple<int, RE::FormID, float>> LootBoxSounds(int a_tier, bool a_drums);

	// A ware made: its name, and its description as the item card reads it, one line per effect (curse = the price).
	struct Made
	{
		std::string tier, name;
		struct Line
		{
			std::string text;
			bool        curse{ false };
		};
		std::vector<Line> lines;
		std::string       log;  // the same, for the log and DevBench
	};
	// Makes a ware of tier 0..3 and gives it to the player; nullopt on failure, with the reason in a_err.
	std::optional<Made> Make(int a_tier, std::string& a_err);

	void        SyncCurses();  // equipped cursed weapons -> curse abilities (main thread)
	std::string DebugDump();   // families, their vanilla ranges, the cursed weapons known
	std::string DebugRoll(int a_count);  // rolls a_count Guild boxes without making them: how materials, slots and enchantments spread
}
