// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <nlohmann/json.hpp>

#include <string>

// Recruiting a random adventurer (2.0, the adventurers expansion): the player may ask a lone random adventurer (a hall
// visitor or a road adventurer, not in a party, not a Brute, not in a challenge or a tag-along) "Want to join me?". Whether
// they would is rolled once, by their Guild rank against the player's (below the player 3 in 4, the same rank 1 in 2, one
// rank above 1 in 4, more than one above 1 in 8); an Arrogant one either wants to fight first (guild.json "recruit"
// fightPercent) or refuses. A refusal is final. A Friendly one joins free; a Coin-minded one asks a fee up front (by rank,
// guild.json, vanilla's hireling fee where unset); an Arrogant one says "beat me first", and the challenge's fight
// (Challenge.cpp) won, joins free.
// Joining: the random adventurer (a leveled actor with a temporary base the game may throw away) is replaced where they
// stand by one of the hall plugin's own recruit records of the same vanilla kind (four unique NPCs per kind), with their
// level, name and temperament, held in AGAdvRecruitQuest's alias for that record, and made a follower through vanilla's
// DialogueFollower (AGAdvRecruit.Join), so vanilla's follower lines and follower frameworks take over. The name: the one a
// naming mod gave the adventurer, else one of AG's lists (recruit_names.json) by race and sex, never one given before in
// the save. Dismissed, they go to the Guild Hall (their alias's package) and stay as regulars; within a day a Coin-minded
// one comes back free through vanilla's follower line (as vanilla's hirelings), after that as a new hire.
// The name, temperament, level and state of each recruit are kept in the co-save and put back on load.
namespace AG::Recruit
{
	void LoadConfig();    // guild.json "recruit" (also re-run by AG_Native.ReloadConfig)
	void Install();       // at kDataLoaded: the recruit records, the names, the four voices joined to vanilla's follower lists, the menu sink
	void Beat();          // on the five-second beat: lone adventurers rolled, recruits' dismissal and rehire window watched
	void OnGameLoaded();  // after the co-save: each recruit's name, level and temperament put back on its record and actor
	void Choose(RE::Actor* a_speaker, int a_choice);  // the answer's fragment (AG_Native.AdvRecruitChoice): 0 refused, 1 joins free, 2 pays, 3 the fight, 4 walked away, 5 not now
	void OnBeaten(RE::Actor* a_actor);                // Challenge.cpp: the player won the fight an Arrogant one asked for
	// Challenge.cpp: a Brute on the side the player's beat (not a party's leader): "Want to join me?" answered once, free, at
	// a party member's odds (half a lone one's)
	void BruteBeaten(RE::Actor* a_actor);
	// a random adventurer another mod has with the player (Visitors::LetGo): watched until it lets go of them; a companion
	// it dismisses becomes one of AG's recruits, already dismissed (to the Guild Hall, as any), one who walked along is
	// taken away once out of sight. Its own lock: callable under any file's
	void TakeOver(RE::Actor* a_actor, bool a_companion);
	bool IsRecruit(RE::Actor* a_actor);               // one of AG's recruit records
	std::string DrawCrewName(RE::Actor* a_actor);     // a name from AG's lists for a_actor's race and sex, never one given before in the save (NamedParties.cpp's crews)
	// a party in trouble (Rescue.cpp): the rescued are not rolled for "Want to join me?" while it lasts (the roll's faction:
	// answered), and rolled as anyone met on the road once it moves on (AskAgain: out of the roll's faction); whether one of
	// AG's recruit records of their kind is free for them; and joining free, with no roll and no fee ("" when joined, else why not)
	void        NotAsked(RE::Actor* a_actor);
	void        AskAgain(RE::Actor* a_actor);
	// goodwill (Rescue.cpp, TagAlong.cpp, Challenge.cpp): rescued, a tag-along's job seen through with them, or beaten in a
	// challenge: better odds at a roll still to come (an answer given stands). Its own lock: callable under any file's
	void        Goodwill(RE::Actor* a_actor, std::string_view a_why);
	// won over (Challenge.cpp, Rescue.cpp): a lone adventurer or a sole survivor the player rescued, or a lone challenger the
	// player beat, never a Brute. Kept on the adventurer (AGAdvWonOverFaction) for as long as they exist: asked to join, they
	// agree with no roll and no fee
	enum WonHow : int { kWonRescued = 0, kWonBeaten = 1 };
	void        WonOver(RE::Actor* a_actor, int a_how);
	bool        CanJoin(RE::Actor* a_actor);
	std::string JoinFree(RE::Actor* a_actor, std::string_view a_why);
	// MCM > NPC Adventurers > Recruitment (2.0), on by default: off, no adventurer joins the player by AG's asks (the menu's,
	// the rescue's, the AI's; the hall's AGAdvRecruitOn global hides the menu's), and an Arrogant one's "beat me first" turns
	// to a refusal while challenges are off. Recruits already the player's stay, and vanilla's follower lines still work
	void        SetOn(bool a_on);
	bool        On();

	// SkyrimNet and CHIM (AdvActions.cpp): the menu's "Want to join me?" as the AI may answer it. yes: 1 their answer is yes,
	// 0 it is no or they have said no (the AI may still be talked round), -1 not one the menu asks now (an Arrogant one not
	// yet beaten, a Brute the player's side has not beaten, a party's leader, the follower place taken, ...); paid: a fee
	// first, fee gold. AiJoinNow: the AI's yes, as the menu's join or pay answer ("joining ..." or "refused: why")
	struct AiJoinAnswer
	{
		int  yes = -1;
		bool paid = false;
		int  fee = 0;
	};
	AiJoinAnswer AiJoin(RE::Actor* a_actor);
	std::string  AiJoinNow(RE::Actor* a_actor);

	nlohmann::json Save();
	void           Load(const nlohmann::json& a_j);
	void           Revert();

	// DevBench
	std::string DebugMake(int a_temper, int a_rank);  // a lone adventurer about 300 units ahead of the player, of that temperament (0-2) and rank (0-4; -1 as drawn), rolled at once
	std::string DebugForceRoll(int a_outcome);        // the next roll: 1 agrees (an Arrogant one wants a fight), 0 refuses, -1 rolled again
	std::string DebugRecruitNearest(bool a_paid);     // the nearest lone adventurer recruited now, without the talk (a_paid: as if the fee were paid)
	std::string DebugDismiss();                       // the nearest recruit following the player dismissed
	std::string DebugAge(float a_days);               // every dismissed recruit's dismissal moved a_days earlier (DevBench cannot pass time)
	std::string Describe();                           // every recruit: record, name, temperament, level, follower state
}
