// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

// Visiting adventurers (2.0, tools/hall-private/plans/visiting-adventurers.md): while the player is in the Guild Hall,
// adventurers (most alone, rarely a party of two to four) come in at the front door: one in the morning for the Guild
// Board and the counter, one or two at a time through the day (board, counter, a meal, the tavern), and three or four of
// an evening, mostly for the tavern, gone by about midnight. At most four at once.
// Made fresh each visit from the hall's AGHallVisitor (vanilla's road adventurers under the name "Adventurer") and
// deleted when they have gone out or the player has left the hall; nothing about them is kept in the save.
// Vanilla's analogue is the Courier (WICourier): he exists only where the player is, and is taken away out of sight.
namespace AG::Visitors
{
	void Tick();                             // on the five-second beat (Party::Register), on the game thread
	void SetEnabled(bool a_on);              // MCM > Guild Hall > Visiting adventurers (on by default)
	int  Active();                           // visitors in the hall now
	int  Visit(int a_count);                 // DevBench/console: bring a visitor (1) or a party (2-4) in now; the count made
	void SendAllOut();                       // DevBench/console: every visitor to the way out
	bool IsVisitor(RE::Actor* a_actor);      // in the hall's visitor faction (a wandering adventurer whatever a Real Names mod calls them)
	void OnGameLoaded();                     // visitors a save holds outside the hall are taken away

	// shared with the road's adventurers (Roads.cpp), who are the same adventurer on another errand
	RE::Actor* Make(RE::TESObjectREFR* a_at);            // made at a_at: in the visitor faction, area spells gone; none without the hall's records
	void       Unmake(RE::TESObjectREFR* a_ref);         // taken away (an adventurer or the marker he was made at): disabled now, deleted on a later beat
	void       SetStepOf(RE::Actor* a_actor, int a_step);  // the step faction's rank (it picks the package), AI re-evaluated
	int        StepOf(RE::Actor* a_actor);               // -1 when not on a step
}
