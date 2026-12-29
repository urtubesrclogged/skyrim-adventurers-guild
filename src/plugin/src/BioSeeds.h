// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

// Bio seeds (2.0): a past and a drive for each of AG's random adventurers, which SkyrimNet's and CHIM's AI build the
// character on: a hall visitor, a road adventurer (a tag-along's leader too), a recruit, a named party's crew member.
// Not vanilla's adventurers, and not a named party's leader, who has a written bio instead (bio_seeds.json "leaders", by
// the party's id: fixed people, nothing drawn or kept). Each of the others draws one seed from bio_seeds.json
// and after it flavours (a trait, a like, a dislike): each rolled at flavourPercent, again after every hit until one
// misses; never one twice, never one the seed or another flavour drawn excludes ("notWith", either way), never one
// limited to other races or temperaments ("races", "tempers").
// The draw is a fixed roll of the actor's FormID (with its own salt), so an adventurer has the same past on every load.
// A recruit and a crew member keep theirs (the ids) in the co-save: a recruit the one the adventurer they replaced had
// (Carry), a crew member the one first drawn, so a later change to the deck never rewrites a past the AI has already
// built on. A visitor's is not kept: they are taken away by the next load, and a later actor given the same FormID
// draws afresh.
// SkyrimNet reads it through two decorators (prompts/submodules/character_bio/0027_bio_seed.prompt):
//   ag_bio_seed     the seed's text, "" for anyone without one
//   ag_bio_flavour  the flavours' texts, one after another, "" for none
//   ag_leader_bio   a named party's leader's bio, a line each for their past, manner and so on, "" for anyone else
// Their callbacks run on SkyrimNet's threads: they read a snapshot the five-second beat keeps, by FormID. CHIM reads
// the same snapshot in ChimData's list of the people near the player ("seed" and "flavour", or "bio").
namespace AG::BioSeeds
{
	void LoadConfig();   // at kDataLoaded: bio_seeds.json
	void Register();     // AdvActions::Install, once SkyrimNet's functions are found: the three decorators
	void Beat();         // on the five-second beat: the snapshot of the seeded adventurers and named leaders near the player
	// Recruit's swap: the recruit record placed (a_to) keeps the seed of the adventurer it replaced (a_from)
	void Carry(RE::Actor* a_from, RE::Actor* a_to);

	struct Text
	{
		std::string              seed, flavour;
		std::vector<std::string> bio;   // a named party's leader's, by line (no seed then)
	};
	Text           Of(RE::Actor* a_actor);       // the snapshot's, any thread: empty when none
	nlohmann::json ChimOf(RE::Actor* a_actor);   // {seed, flavour} or {bio: [lines]} for CHIM, null when none

	nlohmann::json Save();
	void           Load(const nlohmann::json& a_j);
	void           Revert();

	std::string Describe();   // DevBench: the deck, the kept and the snapshot
}
