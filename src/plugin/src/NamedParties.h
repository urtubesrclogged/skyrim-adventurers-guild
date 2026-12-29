// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

// The named adventuring parties in the world (the Guild Board's seven active parties). Each is a fixed leader (npcgen's
// record, templated on a vanilla adventurer kind) and a crew drawn once from the party's recipe (npcgen's crew records),
// placed once and kept in the save, disabled while off the stage. They live in their home hold: by day on its roads,
// walking to tonight's inn (met once a day, out of sight, while the player travels that hold), of an evening and through
// the night inside that inn (there when the player walks in); one party a week visits the Guild Hall (Visitors.cpp runs
// the visit as any other). Never challenged, rescued or recruited; a crew member now and then leaves and another is drawn
// (out of sight); a dead crew member is replaced at the party's next meeting, by chance. The leader's death disbands the
// party (LeaderBoard: Disbanded (MIA), then (KIA) once the leader's card is handed in). IDs: build/named_parties.json
// beside the hall's plugin (npcgen).
namespace AG::NamedParties
{
	void LoadConfig();  // at kDataLoaded: named_parties.json, the records resolved
	void Tick();        // on the five-second beat, on the game thread
	void OnGameLoaded();  // after the co-save: names and levels back on the records, each member's reference found again

	bool        IsNamed(RE::Actor* a_actor);    // a named party's leader or crew (AGAdvNamedFaction)
	bool        IsLeader(RE::Actor* a_actor);   // a named party's leader
	std::string LeaderOf(RE::Actor* a_actor);   // the id of the party they lead (named_parties.json), "" for anyone else
	void        Leave(RE::Actor* a_actor);      // Recruit: a crew member who left the party to follow the player
	std::string NameOf(RE::Actor* a_actor);     // the party's name on the board ("" for none)
	void        OffStage(RE::Actor* a_actor);   // taken away (Visitors' Remove): disabled and kept, never deleted

	// the Guild Hall (Visitors.cpp, while the player is in the main hall): whether a party's visit is due now, and its
	// members (leader first) to bring in as one visit; marks the week's visit made
	bool                    HallVisitDue();
	std::vector<RE::Actor*> HallVisitStart();

	void LeaderCardHandedIn(RE::Actor* a_leader);  // MemberCards: a dead leader's card came in (the board's KIA)

	nlohmann::json Save();
	void           Load(const nlohmann::json& a_j);
	void           Revert();

	// DevBench
	std::string Describe();
	std::string DebugMeet(int a_party, int a_where);  // party 0-6: 0 on the road ahead now, 1 its hall visit due now
}
