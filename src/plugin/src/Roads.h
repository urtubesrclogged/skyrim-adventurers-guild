// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <vector>

// Wandering adventurers on the roads (2.0, tools/hall-private/plans/visiting-adventurers.md, step two): while the player
// travels outdoors in Skyrim's wilds, about once in five minutes of real time (a roll every 30 seconds, its chance rising
// with the time since the last one; and at vanilla's road encounter triggers) an adventurer, rarely a party of two to
// four, turns up on the road out of the player's sight and walks to an inn in the hold, or, on the
// roads near the Guild Hall, toward the hall. The hall's visitor (AGHallVisitor) on another errand: made by Visitors,
// steered by the hall plugin's AGHallRoadQuest (its aliases: the leader, the others, where they are going) and the step
// faction's rank, as vanilla's road quests (WERoad06, WERoad07) steer theirs. Taken away once unseen and out of the
// loaded area. Where they appear: the road itself, the navmesh triangles vanilla flags Preferred (its road pathing).
namespace AG::Roads
{
	void        Tick();                    // on the five-second beat (Party::Register), on the game thread
	void        OnGameLoaded();            // road adventurers a save holds: taken up again near the player, taken away elsewhere
	int         Meet(int a_count);         // DevBench/console: one (1) or a party (2-4) on the road now, if a place is found; the count made
	std::string Describe();                // DevBench/console: the group on the road, and the time to the next
	std::vector<RE::Actor*> GroupOf(RE::Actor* a_actor);  // the road's group a_actor walks with, its leader first (empty: not one of them)
	void                    Forget(RE::Actor* a_actor);   // recruiting (Recruit.cpp): one who has joined the player walks the road no more
	// tag along (TagAlong.cpp): a party made on the road for it now, its leader's temperament a_temper (0 Friendly, 1
	// Coin-minded; -1 as rolled, Friendly when it is neither); "" when made, else why not. DevBench's start
	std::string             MeetTag(int a_count, int a_temper);
	RE::TESObjectREFR*      InnIn(RE::BGSLocation* a_hold);  // an inn of that hold (its center marker), picked at random; null when it has none
	// a party in trouble (Rescue.cpp): a group on the road in trouble now, a_count (1-4) of them, the leader at a_rank (0 E ..
	// 4 A; -1 drawn as any group in trouble's), attackers of kind a_kind (-1 any); "" when made, else why not. DevBench's start
	std::string             MeetTrouble(int a_count, int a_kind, int a_rank = -1);
	// fallen adventurers (Fallen.cpp): one by the road ahead now, out of sight; "" when made, else why not. DevBench's
	std::string             PlaceFallen();
	// a challenge (Challenge.cpp, DevBench): a_count (1-4) on the road 1,500-3,500 from the player, out of sight, never in
	// trouble, the leader at a_rank (-1 drawn); the road's group before them taken away. "" when made (a_made: the leader
	// first), else why not
	std::string             MeetChallenger(int a_count, int a_rank, std::vector<RE::Actor*>& a_made);
	RE::BGSLocation*        HoldOfPlayer();  // the hold the player is in, as the road reads it (most of the wilds have no location)
	// a marker on a road ahead of the player, out of sight, as a group's place is found (NamedParties.cpp); the caller takes
	// it away (Visitors::Unmake); nullptr when none
	RE::TESObjectREFR*      MarkerOnRoad();
	// the named parties (NamedParties::Tick, on the same beat after Tick): a road encounter is due and offered to them first;
	// NamedAnswer(true) when one of them is now on the road (the odds start low again), false to leave it to a group
	bool                    NamedAsked();
	void                    NamedAnswer(bool a_met);
}
