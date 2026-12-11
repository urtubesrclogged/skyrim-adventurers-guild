// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <string>
#include <string_view>
#include <vector>

// Tag along (2.0, the adventurers expansion): a road party (Roads.cpp, two to four) whose leader is Friendly or
// Coin-minded is on its way to a dungeon nearby, and its leader invites the player along as they meet (a force-greet).
// The dungeon is picked as vanilla's WERoad06 picks its adventurer's: a LocTypeDungeon place of the hold with a
// LocationEdgeMarker, and here also a living Boss, not cleared, not on the hall plugin's AGAdvTagExclude list. They walk to
// its edge marker (WERoad06's Travel) and wait there (its sandbox) for the player; once the player comes, the leader says
// the door line and they follow the player inside (the Companions' questgiver's Follow package), fighting as allies of the
// player's. The end: the place cleared, the game's own flag, the same as the DUNGEON CLEARED toast (2026-12-02: not the
// Boss's container opened, which in Embershard stands midway, nor the Bosses tracked here, a second rule): the leader's
// force-greet (the end's line), the parting line, and they go out to the edge marker and on to an inn of the hold. The
// player gone their own way before the Boss is dead: they head on to the Boss without the player and are taken away as
// soon as nobody sees them, so nothing of theirs clears the place. A party nobody comes for is taken away once far and unseen, as the road's are. One at a time.
// Steered by the hall plugin's AGAdvTagQuest (its aliases and their packages) and its state global; a save holds both, so a
// tag-along goes on after a load. How often a road party is on such a way is guild.json "tagAlong" (0: only DevBench).
namespace AG::TagAlong
{
	void LoadConfig();          // guild.json "tagAlong" (also re-run by AG_Native.ReloadConfig)
	void Install();             // at kDataLoaded: the dialogue menu and activation sinks
	void Beat();                // on the five-second beat
	void OnGameLoaded();        // after Visitors' and Roads': a tag-along in the save taken up again from the quest's aliases
	void Choose(int a_choice);  // the talk's fragment (AG_Native.AdvTagChoice): 0 declined, 1 accepted, 2 the end's line said, 3 changed their mind, 4 abandoned the job, 5/6 the ask's yes taken/declined, 7 its no said

	// Roads.cpp, from under its own lock: whether a new road party (its leader given) is on its way to a dungeon; and the
	// party handed over ("" when taken, else why not)
	bool        Roll(RE::Actor* a_leader, std::string* a_why = nullptr);   // a_why: why not, for the road's log
	// MCM > NPC Adventurers > Tag-alongs (2.0), on by default: off, no party invites the player along and none can be asked
	// for a job (the menu's ask, AGAdvTagOn; the AI's offer), and one under way parts on the next beat, as an early end
	void        SetOn(bool a_on);
	bool        On();
	std::string Take(const std::vector<RE::Actor*>& a_party, RE::BGSLocation* a_hold);
	bool        Busy(RE::Actor* a_actor);  // one of the party of a tag-along now (the challenge leaves them alone)
	bool        OnJob(RE::Actor* a_actor); // ... and its job not done yet (not asked to join; from the job's end on they may be)
	// the tag-along's party the actor is in, its leader first, the living only (none if not in it): the road and the hall hand
	// this party over before either records it, so recruiting asks here (only the members' own lock: safe under Recruit's)
	std::vector<RE::Actor*> JobPartyOf(RE::Actor* a_actor);

	// SkyrimNet and CHIM (AdvActions.cpp): what a_actor's AI may do now, as the menu would let the player ask it. offer: "Got a
	// job you could use some help with?" (1 their roll said yes, 0 it said no but a dungeon is in reach, so the AI may still
	// be talked round; -1 not now), dungeon its name; rejoin: "Changed my mind." to a declined party's leader; lead: "Allow me
	// to lead the way." on the walk; abandon: "Change of plans." while the job is under way. AiDo: one of them now ("Offer",
	// "Rejoin", "Lead", "Abandon"), as the menu's choice does it: what is done, or "refused: why"
	struct Ai
	{
		int         offer = -1;
		std::string dungeon;
		bool        rejoin = false, lead = false, abandon = false;
	};
	Ai          AiOf(RE::Actor* a_actor);
	std::string AiDo(RE::Actor* a_actor, std::string_view a_what);

	// Dungeons.cpp, as a dungeon is cleared: the tag-along's job there rewarded now (if not yet) and the line of what was
	// given, for its "DUNGEON CLEARED" toast to carry ("" when the dungeon is not the job's), so one toast says both
	std::string ClearedLine(RE::BGSLocation* a_dungeon, int a_rank);   // a_rank: the dungeon's threat rank, as its clear pays
	// Dungeons.cpp, as a dungeon is cleared: the dungeon is a tag-along's job (the party's), so its report pays Reputation
	// only, its gold and Merit going to the party
	bool        JobAt(RE::BGSLocation* a_dungeon);

	// DevBench
	std::string DebugStart(int a_count, int a_temper);  // a party (2-4) on the road now, on its way to the nearest dungeon that may be picked
	std::string DebugJump(int a_state);                 // 2 the invitation, 3 accepted, 5 at the door, 6 inside, 7 the player left, 8 the Boss dead
	std::string DebugEnd();                             // the party taken away, the tag-along over
	std::string Describe();
}
