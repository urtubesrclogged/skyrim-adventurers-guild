// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#pragma once

// Before the Storm: in Dragonsreach's council scene Balgruuf sends word to the Guild Hall instead of a detachment. One
// line of the vanilla scene is pointed at a topic of the hall's plugin at load, so no vanilla record is overridden.
// See JarlRequest.cpp.
namespace AG::JarlRequest
{
	void Install();  // at kDataLoaded, once the forms exist
}
