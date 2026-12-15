// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

// Text read from the game's records (names, titles, places) is whatever bytes the plugin holds: UTF-8, or a plugin
// saved in its language's old Windows code page - "Thane Begj\xE6r" in Windows-1252. nlohmann's dump() throws
// type_error 316 on any string that is not UTF-8, so every json that can carry game text is written through Dump().
namespace AG::GameText
{
	bool IsUtf8(std::string_view a_s);

	// a_s itself when it is UTF-8; otherwise read in the game language's code page (1250 Polish and Czech, 1251 Russian,
	// 1252 every other) and converted, the way xEdit reads a plugin's strings
	std::string Utf8(std::string_view a_s);

	// a_j.dump(a_indent), except that a string or key that is not UTF-8 is converted with Utf8() first. Never throws
	// for text: what still cannot be converted is written as U+FFFD.
	std::string Dump(const nlohmann::json& a_j, int a_indent = -1);
}
