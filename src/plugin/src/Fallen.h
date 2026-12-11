// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <string>

// Fallen adventurers (2.0, the adventurers expansion): the body of a random adventurer (the hall's visitor, Visitors::Make),
// made where the player does not see it and killed once loaded, as vanilla's WE100 creates its dead treasure hunter at a
// scene marker by the road and kills it on load (WEAliasScript's KillOnLoad). The body carries the adventurer's guild card
// as any dead adventurer's does (MemberCards: given when the player looks, handed in at a counter); nothing else is added.
// By the road: of the road's events (Roads.cpp), about 1 in guild.json "fallen" roadOneIn is a body beside the road ahead
// instead of a group. In dungeons: about 1 in dungeonOneIn of the dungeons the player enters has a fresh body, placed as
// vanilla places its own dungeon adventurers' bodies (dunFolgunthurAdventurer1 and the rest: in the first cell, on the floor
// some way in from the entrance, out of sight of it). Taken away as the road's adventurers are: a road body once far and
// unseen, a dungeon body once the player has left that dungeon. Those who fall in a party in trouble are Rescue.cpp's.
namespace AG::Fallen
{
	void LoadConfig();    // guild.json "fallen" (also re-run by AG_Native.ReloadConfig)
	void Beat();          // on the five-second beat: bodies killed once loaded, taken away once gone from the player; a dungeon's placed
	void OnGameLoaded();  // bodies a save holds: kept near the player or in a dungeon (an hour out of it from now), taken away elsewhere

	// Roads.cpp, from under its own lock: whether this road event is a fallen adventurer; and one made at a marker beside the
	// road ("" when made, else why not)
	bool        RollRoad();
	std::string OnRoad(RE::TESObjectREFR* a_marker);
	void        OnDungeonEntered(RE::BGSLocation* a_dungeon);  // Dungeons.cpp: the player has entered a dungeon
	// a random adventurer fallen anywhere (the road's, the Guild Hall's, a challenge's, a tag-along's, a party in trouble's):
	// the body kept where it lies, lootable (their guild card, MemberCards), and taken away only once it is far and unseen
	void        Keep(RE::Actor* a_body);

	// DevBench
	std::string DebugRoad();     // one by the road ahead now, out of sight
	std::string DebugDungeon();  // one in the dungeon cell the player is in now, out of sight
	std::string Describe();
}
