// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#pragma once

#include <nlohmann/json.hpp>

// Townsfolk requests (with SkyrimNet, optional): the people of a hold who have work for an adventurer, posted with
// the Guild. Nothing is posted unless SkyrimNet.dll is loaded and its plugin API has quest leads (v19); a request
// already taken is followed, reported and cleared on uninstall without it.
//
// What a request is: SkyrimNet reads, for each named person of a hold, the dialogue they would
// offer right now, and reports those with a line that opens a quest the player has not begun (a "lead": who, where,
// the line, and what the person says around it). Of those the Guild posts a few per hold, chosen at random. For each
// one SkyrimNet's language model is asked, through a prompt this mod ships (adventurersguild_petition), whether the
// person is really asking for help, and if so to write the notice in their voice. A lead that is no request (a
// rumour, a lesson, a shopkeeper's line) is remembered and not asked about again in this save.
//
// Two rules:
//  - The Guild points, it never starts anything. Taking a request gives the journal one line, "Speak with <who>",
//    with a marker on them (AG_PetitionQuest, six at a time). The quest is the person's own and begins when the
//    player talks to them, as it always would.
//  - No rank, no gate. What the work is worth is not known until it is done: the report is ranked by the most
//    dangerous place the player stood in while the quest moved on (a dungeon's threat rank), E when there was none,
//    and paid as a missive of that rank is, in Merit and Reputation. The person pays their own reward.
//
// SkyrimNet scans in the background and not while the game is paused, and the counter pauses it: the list is kept
// up on the Guild's few-second beat, wherever the player is, so it is there when the counter opens.
//
// Which holds: the one the player is in, always and first. An inn's counter lists its own hold's requests. With the
// Guild Hall installed, whose counter lists every hold's, the other holds are kept supplied too: SkyrimNet reads a
// hold's people wherever the player is, one hold at a time, and the holds take turns at a notice. Three posted per
// hold; one up for two days untaken gives its place to another.
//
// A lead is as of its read: the person's line can stop being offered (another mod's condition, timer or roll). Every
// fresh read of a hold is checked against what is posted and taken there. A posted request whose person no longer
// offers the work comes down; a taken one is cancelled, its marker cleared and the player told, after two reads in a row
// without it. A hold with a taken request is read every six game hours, and once soon after the request is taken.
namespace AG::PetitionWatch
{
	void Register();  // at kDataLoaded: SkyrimNet's quest leads found, the pointer quest resolved
	bool On();        // SkyrimNet has its quest leads: requests are posted (the lore's AG_PetitionsOnGlobal, CHIM's plugin list)
	bool Active();    // the counter shows the tab: SkyrimNet answers, and reads the holds or has something posted

	void Tick();      // game thread, on the Guild's few-second beat: post, follow what was taken, report what is done

	nlohmann::json Save();  // what is posted, taken and declined (co-save, in the Guild's record)
	void           Load(const nlohmann::json& a_j);
	void           Revert();
	void           PrepareUninstall();  // the pointer quest stopped, its markers gone

	// The requests posted for the hold whose counter is in a_city, untaken. [{id, title, who, place}]
	nlohmann::json Postings(const std::string& a_city);
	int            InProgress();  // taken and not yet finished, in every hold
	bool           Owns(const std::string& a_id);  // one of the Guild's requests (the counter's Take / Details)
	// The notice as the player would read it. {id, title, who, place, posted, text, kind: "petition"}
	nlohmann::json Details(const std::string& a_id);
	// Take a request from the counter: the journal points at the person. Returns the line for the page.
	std::string    Accept(const std::string& a_id);
}
