// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <nlohmann/json.hpp>

#include <string>

// The challenge (2.0, the adventurers expansion): an Arrogant or Brute random adventurer walks up to the player (a
// force-greet) and challenges them; the player accepts or walks away (the jeer). Always party against party: the
// challenger and their crew (a lone challenger is a party of one) against the player and everyone with them (their
// registered party's members and their followers present), weapons and magic. All Essential through the hall plugin's
// AGAdvChallengeQuest, in one Special Combat faction, the challenger's side at Confidence 4, so a knock-down is a bleedout
// and that is a yield; it ends when one side are all down: everyone stands down every half second for a few seconds,
// factions reset, Essential lifted once all are up, then the challenger's line (win or lose). At the Guild Hall both step
// outside first. Not in towns, inns or any other interior.
// Stakes and how often a meeting turns into a challenge are guild.json "challenges" (all 0 until set: no challenge comes
// on its own, and none changes Reputation or Renown).
namespace AG::Challenge
{
	void LoadConfig();               // guild.json "challenges" (also re-run by AG_Native.ReloadConfig)
	void Install();                  // at kDataLoaded: the hit and menu sinks
	void Beat();                     // on the five-second beat: a meeting may become a challenge; the hall's challengers leave
	void OnGameLoaded();             // a challenge in the co-save taken up again where it was; else whatever it changed put back

	// the co-save (Guild.cpp's record): the run under way, as vanilla keeps its brawl in the save; read before OnGameLoaded
	nlohmann::json Save();
	void           Load(const nlohmann::json& a_j);
	void           Revert();
	// Visitors::OnGameLoaded: one of the hall's challengers the saved run held outside (left to this file, not taken away)
	bool           HeldBySave(RE::Actor* a_actor);
	void Choose(int a_choice);       // the player's reply (AG_Native.AdvChallengeChoice): 0 walk away, else the fight

	// recruiting (Recruit.cpp): an Arrogant adventurer's "beat me first" starts the fight at once (no walk up, no talk: it
	// was agreed in theirs), they alone against the player's side; won, they join the player in place of the loser's line.
	// "" when started, else why not. And where that fight may happen with this adventurer: 0 not here, 1 the wilds, 2 the
	// Guild Hall (both step outside)
	std::string StartFight(RE::Actor* a_actor);
	int         FightPlace(RE::Actor* a_with);
	// the one fight-minded roll of an Arrogant or Brute adventurer (guild.json challenges.chance, rolled the first time it is
	// asked and kept on the adventurer): a fight-minded one challenges the player when they first meet, and an Arrogant one
	// answers "Want to join me?" with "beat me first". False for any other temperament, and while challenges are off
	bool        FightMinded(RE::Actor* a_actor);
	// MCM > NPC Adventurers > Challenges (2.0), on by default: off, no challenge starts (on meeting, or the fight an Arrogant
	// one asks before joining), and one under way is called off on the next beat (nothing won or lost)
	void        SetOn(bool a_on);
	bool        On();

	// DevBench
	// a challenger made for it: a lone adventurer (kind 0) or a party of three (1) on the road
	// 1,500-3,500 away, of a kind whose voice has lines for a_temper (2 Arrogant, 3 Brute), the leader at a_rank (0 E .. 4 A,
	// -1 drawn); the challenge starts at once. Outdoors, out of towns
	std::string DebugMake(int a_kind, int a_temper, int a_rank);
	std::string DebugStart(int a_kind, int a_temper);   // the nearest lone adventurer (kind 0) or party leader (1) made fight-minded; temper 2/3 forced, -1 as is
	std::string DebugOutcome(bool a_playerWins);        // the fight under way ends as if the other side were all down
	std::string DebugEnd();                             // called off: everyone stands down, nothing won or lost
	std::string Describe();
}
