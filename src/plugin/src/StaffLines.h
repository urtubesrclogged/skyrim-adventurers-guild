// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <string>

// The hall staff's lines to visitors (npcgen's BuildPatrons): Brynja to a visitor eating or sitting in the tavern, Cassius
// to one on a bar stool, Margot and Nessa to one at the counter facing them. Each set is a Story Manager node under the
// Script Event node, answering its own keyword; this starts them. Every 30 to 60 seconds while the player is in the hall,
// near a member of staff free to talk and a visitor at that set's step, the keyword is sent with the two of them
// (Keyword.SendStoryEventAndWait), and the node picks one of its lines that is not resting. The Actor Dialogue event they
// answered before is shared with every plugin's ambient scenes, which took the staff and the visitors first.
namespace AG::StaffLines
{
	void        Tick();      // on the five-second beat (Party::Register), on the game thread
	std::string DebugNow();  // DevBench: each set's speaker and visitors as they stand, and one line started now if any pair is free
}
