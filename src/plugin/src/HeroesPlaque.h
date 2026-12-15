// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

// The Guild Hall's Heroes of the Guild plaque (2.0): one stone plaque on the great hall's wall by the hearth, the Guild's five
// Heroes carved in its texture and a sixth entry left for the player. Once the player is named Hero of the Guild (Guild
// Secrets, Guild::MakeHero), the DLL carves that entry: the player's name, "SKYRIM - 4E <the year they were named>", and the
// honor "DEFENDER OF SKYRIM", which becomes "DEFENDER OF SKYRIM AND SLAYER OF ALDUIN" once the main quest's end (MQ305) is
// done. Each letter, digit and line is a carved piece, a static of the hall's plugin, placed as a reference of its own on the
// plaque's face (heroes.json: the face's lines, the pieces' advances and records, made by tools/HallGen/heroes/heroes_nif.py).
// A name the pieces cannot spell (no letter A-Z left once accents are folded) is carved "DOVAHKIIN"; a long one is set smaller.
// The pieces are checked when the plaque's cell comes in, when the player is named Hero and when the main quest ends: kept
// as they are while the entry is unchanged, made again when it changes (the name, the year, the honor). The save holds the
// pieces themselves.
namespace AG::HeroesPlaque
{
	void LoadConfig();  // heroes.json (also re-run by AG_Native.ReloadConfig)
	void Install();     // at kDataLoaded: the plaque's cell coming in, and MQ305's stages
	void Refresh();     // the entry checked now, on the game thread (Guild::MakeHero)

	std::string Dump();  // DevBench: the entry as it would be carved now, and the pieces in place
}
