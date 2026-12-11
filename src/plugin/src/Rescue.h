// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

// A party in trouble (2.0, the adventurers expansion): of the groups the road makes (Roads.cpp), some (guild.json
// "rescue" chance) are in trouble. Vanilla's world encounters are the pattern (WE05, WE20, WEJS03, WEJS09: two sides
// created at markers by the road, each in a faction the other's enemy): the group and its attackers are placed ahead, out
// of sight, facing each other, both unaggressive (WEScript.pacifyAlias); once the player comes within hearing the fight
// starts (WEScript.makeAliasAggressiveAndAttackPlayer: aggression up, StartCombat) and one of them calls for help. The
// attackers, by kind (outlaws: bandits, in the Reach bandits or Forsworn; beasts: the hold's own predators, giants where
// it has a giant camp, from rank B werewolves too; undead: vampires with gargoyles; mages: warlocks; a Thalmor patrol),
// are vanilla's fixed-level tier records, picked by the engine's own leveled-list routine at the group leader's level: a
// chief, then the rank and file, until their strength reaches k x a factor by the leader's rank x the group's (the
// strength budget, guild.json "rescue.budget"; the strengths are npcgen's, Hall/rescue_strength.json). Placed as a quest
// alias's Create Reference is (AGAdvRescue.PlaceFoe: PlaceActorAtMe).
// The player helped (hit one of the attackers, or a follower or summon of theirs did) and they won: a guild Reputation and
// party Renown reward (settings), and a survivor comes up (a force-greet) and thanks the player as the gift is handed over
// (gold or a potion by temperament, settings). A lone adventurer rescued, or a sole survivor, who is not a Brute may then be
// asked "Why don't you join me?" and joins free (Recruit.cpp's join, no roll, no fee). Then the survivors walk on to an inn
// of the hold. They won without the player: they walk on. All of them fell: their bodies carry their guild cards
// (MemberCards), as any dead adventurer's. Everyone is taken away once far and unseen, as the road's are.
// Steered by the hall plugin's AGAdvRescueQuest (its aliases and their packages) and its state global; a save holds both.
// One at a time.
namespace AG::Rescue
{
	void LoadConfig();   // guild.json "rescue" (also re-run by AG_Native.ReloadConfig)
	void Install();      // at kDataLoaded: the hit and dialogue menu sinks
	void Beat();         // on the five-second beat
	void OnGameLoaded(); // after Visitors' and Roads': a party in trouble in the save taken up again from the quest's aliases

	// the co-save (Guild.cpp's record): whether the player has helped the party in trouble under way, as a quest variable
	// would be kept in the save
	nlohmann::json Save();
	void           Load(const nlohmann::json& a_j);
	void           Revert();

	// Roads.cpp, from under its own lock: whether a new road group is in trouble; and the group handed over with the marker
	// its attackers are placed at (kept until they are; a_kind -1 drawn by the settings, 0 outlaws, 1 beasts, 2 undead and
	// vampires, 3 mages, 4 Thalmor). "" when taken, else why not
	bool        Roll(std::string* a_why = nullptr);   // a_why: why not, for the road's log
	// MCM > NPC Adventurers > Rescues (2.0), on by default: off, no road group is in trouble, and one under way ends on the
	// next beat (before or in its fight AG lets go of everyone in it, taken away once out of sight; at the thanks they move on)
	void        SetOn(bool a_on);
	bool        On();
	std::string Take(const std::vector<RE::Actor*>& a_group, RE::BGSLocation* a_hold, RE::TESObjectREFR* a_foeMarker, int a_kind);

	// the lines' fragments (AGAdvRescueTIF): the thanks begun (the gift handed over), the yes to "Why don't you join me?" said
	void Thanked(RE::Actor* a_speaker);
	void Join(RE::Actor* a_speaker);
	// the party in trouble the actor is in, its leader first, the living only (none if not in it): the road hands this party
	// to the rescue before it records a group, so recruiting asks here (only the ids' own lock: safe under Recruit's)
	std::vector<RE::Actor*> PartyOf(RE::Actor* a_actor);

	// DevBench
	// a group of a_size (1-4) in trouble on the road now, its leader at a_rank (0 E .. 4 A; -1 as rolled), attackers of a_kind
	// (-1 drawn); the log (and Describe's last line) names every attacker's record, level and strength and the totals
	std::string DebugStart(int a_kind, int a_rank, int a_size);
	std::string DebugWin();                           // the player's side wins the fight: as if the player helped, every attacker dead
	std::string DebugEnd();                           // everyone of it taken away now, the trouble over
	std::string Describe();
}
