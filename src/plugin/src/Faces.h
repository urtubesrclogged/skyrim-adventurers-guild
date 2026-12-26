// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#pragma once

// The Guild Hall's people ship baked faces (FaceGen files) in two sets, vanilla and High Poly Head; the hall's other NPCs
// (visitors, adventurers) have their faces built at run time from their records. Two things here:
//  - the tint fix: a face built at run time keeps its skin tint (Face Discoloration Fix's method; it steps aside when
//    the game is already patched, and writes nothing where the game's code is not what it expects);
//  - High Poly Head: when it is loaded, the hall's NPCs are given its twin of their face, brows and beard, in memory, and
//    the baked people wear the High Poly Head set (their face NPC set to their face record: Faces.cpp).
namespace AG::Faces
{
	void InstallTint();   // at plugin load, as Face Discoloration Fix patches inside its own load: logs the bytes, the patch
	void LogTint();       // at kPostPostLoad (every SKSE plugin loaded): the sites' bytes, and whether they still hold the patch
	void OnDataLoaded();  // High Poly Head's heads on the hall's NPCs
	std::string Status();
	std::string Parts(RE::TESNPC* a_npc);  // the head parts the engine will build a face from, by editor ID (diagnostics)
}
