// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <cstdint>
#include <string>

// The Guild Hall's tavern chatter (2.0): a background crowd while people sit in the tavern, heard from the tavern's
// direction, as vanilla's inns play their crowd loops (a looping ambient sound record with a stereo-radius output model,
// placed in the room). By how many are on the tavern's floor (anyone but the player, the staff and the player's
// followers): 3-5 a quiet room, 6-7 a busy one with a toast now and then, 8 or more the busy room louder; two or fewer, silence. Heard in the
// tavern, on the balconies over it, on the great hall's ground floor and in the kitchen, fainter with distance; silent in the hall's other
// rooms (the game's sound has no walls, so the volume is set from the player's room). Levels in guild.json "tavernChatter".
namespace AG::TavernChatter
{
	void LoadConfig();    // guild.json "tavernChatter" (also re-run by AG_Native.ReloadConfig)
	void Register();      // its beat, a quarter second, on the game's thread
	void OnPreLoadGame(); // a save about to be read: our sounds stopped
	void OnGameLoaded();  // a save read: start again from the room as it is

	bool Enabled();
	void SetEnabled(bool a_on);  // MCM > Audio > Tavern chatter (AG_Native.SetAudioOption 5)

	// DevBench
	std::string Describe();   // count, tier, the player's room and the volumes
	std::string DebugToast(); // a toast now (tiers 2-3 only, as in play)
	std::string DebugRestart(); // the chatter's sounds stopped and started again by its own next beat
}
