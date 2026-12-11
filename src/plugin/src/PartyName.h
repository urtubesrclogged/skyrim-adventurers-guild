// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <format>
#include <string>
#include <string_view>
#include <vector>

// A random party's name (tools/hall-private/plans/random-party-identity.md), the parts that need no game: which of the
// leader's names goes into it, and how the two words are put together. Visitors.cpp draws the words and keeps the names;
// this file uses nothing of the game's, so it can be tested on its own.
//
//   a place:  "the <Place> <Band>" ("the Rorikstead Blades"), or "<Place> <Band>" for a place whose own name carries its
//             article ("the Reach" -> "the Reach Watch")
//   a leader: "<Name>'s <Band>" ("Elphiron's Blades"), "<Name>' <Band>" for a name ending in s ("Walks-in-Shadows' Wolves")
// The four forms are translation keys (Visitors.cpp), so a language can put the words in its own order.
namespace AG::PartyName
{
	struct Forms
	{
		std::string place = "the {0} {1}";      // $AG_BandName_Place
		std::string placeOwn = "{0} {1}";       // $AG_BandName_PlaceOwn: the place's name has its article
		std::string leader = "{0}'s {1}";       // $AG_BandName_Leader
		std::string leaderS = "{0}' {1}";       // $AG_BandName_LeaderS: the name ends in s
	};

	inline bool Space(char a_c) { return a_c == ' ' || a_c == '\t' || a_c == '\r' || a_c == '\n'; }

	inline std::string Trim(std::string_view a_s)
	{
		while (!a_s.empty() && Space(a_s.front())) a_s.remove_prefix(1);
		while (!a_s.empty() && Space(a_s.back())) a_s.remove_suffix(1);
		return std::string(a_s);
	}

	inline char Lower(char a_c) { return a_c >= 'A' && a_c <= 'Z' ? static_cast<char>(a_c - 'A' + 'a') : a_c; }

	inline bool StartsWithNoCase(std::string_view a_s, std::string_view a_prefix)
	{
		if (a_s.size() < a_prefix.size()) return false;
		for (std::size_t i = 0; i < a_prefix.size(); ++i)
			if (Lower(a_s[i]) != Lower(a_prefix[i])) return false;
		return true;
	}

	// The name as a person is shown, without what a names mod or a label adds after it: "Hjalti [Bandit]", "Hjalti\n[Bandit]"
	// and "Hjalti (C)" are "Hjalti"
	inline std::string Shown(std::string_view a_shown)
	{
		std::string s(a_shown);
		if (const auto cut = s.find_first_of("[\n"); cut != std::string::npos) s.erase(cut);
		if (const auto cut = s.find(" ("); cut != std::string::npos) s.erase(cut);
		return Trim(s);
	}

	// The words of a name that are the person's own: an epithet is not a name ("Abbard the Good", "Caralion of Cloudrest":
	// what comes from " the " or " of " on is left out), and an Orc's gro-/gra- part names a parent ("Ghorbash gro-Ghash":
	// it and what follows are left out)
	inline std::vector<std::string> OwnWords(std::string_view a_shown)
	{
		std::vector<std::string> words;
		const auto               s = Shown(a_shown);
		std::size_t              i = 0;
		while (i < s.size()) {
			while (i < s.size() && Space(s[i])) ++i;
			std::size_t j = i;
			while (j < s.size() && !Space(s[j])) ++j;
			if (j > i) words.emplace_back(s.substr(i, j - i));
			i = j;
		}
		for (std::size_t w = 1; w < words.size(); ++w) {
			const auto& x = words[w];
			if (x == "the" || x == "of" || StartsWithNoCase(x, "gro-") || StartsWithNoCase(x, "gra-")) {
				words.resize(w);
				break;
			}
		}
		return words;
	}

	// The name the party is called by: one word used whole; of two or more, the first or the last (a_last), as a coin falls
	inline std::string LeaderWord(std::string_view a_shown, bool a_last)
	{
		const auto words = OwnWords(a_shown);
		if (words.empty()) return {};
		return a_last ? words.back() : words.front();
	}

	inline bool EndsInS(std::string_view a_name) { return !a_name.empty() && Lower(a_name.back()) == 's'; }

	inline std::string Put(std::string_view a_form, std::string_view a_fallback, std::string_view a_first, std::string_view a_second)
	{
		try {
			return std::vformat(a_form, std::make_format_args(a_first, a_second));
		} catch (const std::exception&) {
			return std::vformat(a_fallback, std::make_format_args(a_first, a_second));
		}
	}

	inline std::string OfPlace(const Forms& a_forms, std::string_view a_place, bool a_ownArticle, std::string_view a_band)
	{
		static const Forms english;
		return a_ownArticle ? Put(a_forms.placeOwn, english.placeOwn, a_place, a_band) : Put(a_forms.place, english.place, a_place, a_band);
	}

	inline std::string OfLeader(const Forms& a_forms, std::string_view a_name, std::string_view a_band)
	{
		static const Forms english;
		return EndsInS(a_name) ? Put(a_forms.leaderS, english.leaderS, a_name, a_band) : Put(a_forms.leader, english.leader, a_name, a_band);
	}
}
