// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#pragma once

// The console command "ag" (long name AdventurersGuild): the player's Guild standing shown, added to or set.
//   ag show
//   ag add <merit|rep|rank|renown> <amount>     a negative amount takes away; nothing goes below 0
//   ag set <merit|rep|rank|renown> <value>      rank: E, D, C, B, A, S or 0-5
// It takes the place of one of the game's own console commands that does nothing in a released game, as SKSE plugins do.
namespace AG::Console
{
	void Install();  // at kDataLoaded
}
