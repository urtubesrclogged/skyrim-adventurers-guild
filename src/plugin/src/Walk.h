// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <cstdint>
#include <limits>

// Walking distance from the player over the loaded exterior navmesh: a search from the player's triangle through each
// triangle's neighbours, the links between navmeshes, and down (never up) a ledge. Doors are not crossed, and a triangle
// over water costs kWaterCost times its length (they swim). The game thread only.
//
// Why: a place picked by its straight-line distance can be across a river and up a cliff, reachable only by a long way
// round the loaded area or not at all (in a test, 2026-12-02: a tag-along party placed 8,431 out on a road whose
// walk to the player was 19,903; its leader stood on the clifftop across the river, 3,164 out and 31,107 by foot, with
// no path for his walk up). Vanilla's road encounters never meet this: their actors are made at markers a designer linked
// to the trigger the player stands in. Anywhere in Skyrim that guarantee is computed here instead.
namespace AG::Walk
{
	inline constexpr float kNone = std::numeric_limits<float>::infinity();
	inline constexpr float kWaterCost = 3.0f;
	// a place the player can be met from: on foot no more than kDetour times its straight-line distance (on the
	// Embershard test, the two road places picked were 2.36 and 2.64; the clifftop 9.8)
	inline constexpr float kDetour = 2.0f;

	// the walking distance from the player to a_at (kNone: no way there within the loaded area, or the player or a_at off
	// the navmesh). A search is kept for two seconds while the player stays within 256 of where it started
	float FromPlayer(const RE::NiPoint3& a_at);
	// the same for one navmesh triangle (its mesh's FormID and index), without looking up where a point stands
	float FromPlayer(RE::FormID a_mesh, std::uint32_t a_triangle);
	// a_at may be met from where the player stands: a walk there, no more than kDetour times the straight line (a_walk:
	// the walk, kNone when none)
	bool Reachable(const RE::NiPoint3& a_at, float* a_walk = nullptr);
	// the same for a walk already known (a_walk from FromPlayer) to a_at
	bool Within(const RE::NiPoint3& a_at, float a_walk);
}
