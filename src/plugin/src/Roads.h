// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

// Wandering adventurers on the roads (2.0, tools/hall-private/plans/visiting-adventurers.md, step two): while the player
// travels outdoors in Skyrim's wilds, about once an hour of real time (never two within 20 minutes) an adventurer, rarely
// a party of two to four, turns up on the road out of the player's sight and walks to an inn in the hold, or, on the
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
}
