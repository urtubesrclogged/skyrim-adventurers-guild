// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

// The answer to the adventurersguild_petition prompt (PetitionWatch), read leniently:
//
//   REQUEST: yes
//   TITLE: A suitor who will not take no
//   NOTICE: (the rest, any number of lines)
//
// "REQUEST: no" needs nothing more. Labels are matched without regard to case, with or without markdown emphasis
// around them, and a code fence around the answer is dropped. An answer with no REQUEST line, or a yes with no notice,
// is unreadable: the lead is asked about again later rather than struck. No game types: this file stands alone.
namespace AG::PetitionText
{
	enum class Verdict { kUnreadable, kNo, kYes };

	struct Notice
	{
		Verdict     verdict{ Verdict::kUnreadable };
		std::string title, text;
	};

	inline std::string Trim(std::string_view a_s)
	{
		const auto skip = [](unsigned char c) { return std::isspace(c) || c == '*' || c == '#' || c == '"' || c == '`'; };
		while (!a_s.empty() && skip(static_cast<unsigned char>(a_s.front()))) a_s.remove_prefix(1);
		while (!a_s.empty() && skip(static_cast<unsigned char>(a_s.back()))) a_s.remove_suffix(1);
		return std::string(a_s);
	}

	// The text after "<label>:" when the line starts with that label; false otherwise.
	inline bool After(std::string_view a_line, std::string_view a_label, std::string& a_out)
	{
		std::size_t i = 0;
		while (i < a_line.size() && (std::isspace(static_cast<unsigned char>(a_line[i])) || a_line[i] == '*' || a_line[i] == '#' || a_line[i] == '`')) ++i;
		if (a_line.size() - i < a_label.size()) return false;
		for (std::size_t k = 0; k < a_label.size(); ++k)
			if (std::toupper(static_cast<unsigned char>(a_line[i + k])) != a_label[k]) return false;
		i += a_label.size();
		while (i < a_line.size() && a_line[i] == '*') ++i;
		if (i >= a_line.size() || a_line[i] != ':') return false;
		a_out = Trim(a_line.substr(i + 1));
		return true;
	}

	inline Notice Parse(std::string_view a_answer)
	{
		Notice      out;
		bool        inNotice = false, sawVerdict = false, yes = false;
		std::string value;
		for (std::size_t pos = 0; pos <= a_answer.size();) {
			auto end = a_answer.find('\n', pos);
			if (end == std::string_view::npos) end = a_answer.size();
			auto line = a_answer.substr(pos, end - pos);
			if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
			pos = end + 1;
			if (!inNotice && After(line, "REQUEST", value)) {
				std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				sawVerdict = true;
				yes = value.starts_with("yes");
			} else if (!inNotice && After(line, "TITLE", value)) {
				out.title = value;
			} else if (!inNotice && After(line, "NOTICE", value)) {
				inNotice = true;
				out.text = value;
			} else if (inNotice) {
				if (!out.text.empty()) out.text += '\n';
				out.text += std::string(line);
			}
		}
		out.text = Trim(out.text);
		if (!sawVerdict) return out;
		if (!yes) {
			out.verdict = Verdict::kNo;
			return out;
		}
		if (!out.text.empty()) out.verdict = Verdict::kYes;
		return out;
	}
}
