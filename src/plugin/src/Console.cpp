// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Console.h"
#include "Guild.h"
#include "Loc.h"
#include "Party.h"
#include "RankCore.h"

#include <cctype>
#include <charconv>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace AG::Console
{
	namespace
	{
		// The game's console commands this one may take the place of, in this order: each does nothing in a released game
		// (the first is a PlayStation 3 leftover). A command another plugin has already taken has another name by then, is
		// not found, and is passed over.
		constexpr const char* kSlots[]{ "ForceRSXCrash", "StartAIControlledRobotTest", "TestHandleManagerWarnAndKillSDM", "RenderTestCell" };
		constexpr const char* kLong = "AdventurersGuild";
		constexpr const char* kShort = "ag";

		// three optional words, so the console takes the line; Exec reads them from the line itself (a word such as "-50"
		// as typed)
		RE::SCRIPT_PARAMETER g_params[3]{
			{ "show/add/set", RE::SCRIPT_PARAM_TYPE::kChar, true },
			{ "merit/rep/rank/renown", RE::SCRIPT_PARAM_TYPE::kChar, true },
			{ "value", RE::SCRIPT_PARAM_TYPE::kChar, true },
		};
		std::string g_help;  // the slot's help text points here

		void Print(const std::string& a_text)
		{
			if (auto* log = RE::ConsoleLog::GetSingleton()) log->Print("%s", a_text.c_str());
		}

		std::string Usage()
		{
			return Loc::T("$AG_Console_Usage",
				"Adventurers Guild: ag show | ag add <merit|rep|rank|renown> <amount> | ag set <merit|rep|rank|renown> <value> (rank: E, D, C, B, A, S or 0-5)");
		}

		std::string NotRegistered()
		{
			return Loc::T("$AG_RankReset_NotRegistered", "You are not registered with the Adventurers Guild. Register at any hold capital's inn first.");
		}

		std::string NoParty() { return Loc::T("$AG_Console_NoParty", "You have no active party. Renown belongs to a party."); }

		std::string NotNumber(const std::string& a_word) { return Loc::F("$AG_Console_NotNumber", "\"{}\" is not a whole number.", a_word); }

		std::string Lower(std::string a_s)
		{
			for (auto& c : a_s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return a_s;
		}

		bool ParseInt(std::string_view a_s, int& a_out)
		{
			if (!a_s.empty() && a_s.front() == '+') a_s.remove_prefix(1);
			const auto [end, ec] = std::from_chars(a_s.data(), a_s.data() + a_s.size(), a_out);
			return !a_s.empty() && ec == std::errc() && end == a_s.data() + a_s.size();
		}

		// a rank as typed: its letter (E to S) or its number (0 to 5)
		bool ParseRank(const std::string& a_s, int& a_out)
		{
			if (a_s.size() == 1 && std::isalpha(static_cast<unsigned char>(a_s[0]))) {
				a_out = FromLetter(static_cast<char>(std::toupper(static_cast<unsigned char>(a_s[0]))));
				return a_out >= 0;
			}
			return ParseInt(a_s, a_out) && a_out >= 0 && a_out < kRankCount;
		}

		// a sum kept inside int: a typed amount may be anything int holds
		int Sum(int a_a, int a_b) { return static_cast<int>(std::clamp<std::int64_t>(std::int64_t{ a_a } + a_b, 0, INT32_MAX)); }

		void Show()
		{
			if (!Guild::Registered()) return Print(NotRegistered());
			const int rank = Guild::Rank();
			const auto letter = rank == kRankCount - 1 && Guild::IsHero() ? std::string("SS") : LetterStr(rank);  // as the card shows it
			const auto next = rank < kRankCount - 1 ? Loc::F("$AG_Console_ShowNext", "Rank {} at {}", Letter(rank + 1), Guild::ReputationFor(rank + 1)) :
			                                          Loc::T("$AG_Console_ShowTop", "the highest rank");
			Print(Loc::F("$AG_Console_Show", "Adventurers Guild: Rank {}, Merit {}, Reputation {} ({})", letter, Guild::Merit(), Guild::Reputation(), next));
			float       renown;
			std::string party;
			Print(Party::ActiveRenown(renown, party) ? Loc::F("$AG_Console_ShowRenown", "Party \"{}\": Renown {:.0f}", party, renown) : NoParty());
		}

		void Change(bool a_set, const std::string& a_stat, const std::string& a_value)
		{
			const auto stat = Lower(a_stat);
			if (stat == "renown") {
				float       now;
				std::string party;
				if (!Party::ActiveRenown(now, party)) return Print(NoParty());
				int n;
				if (!ParseInt(a_value, n)) return Print(NotNumber(a_value));
				Party::SetRenown(a_set ? static_cast<float>(n) : now + static_cast<float>(n));
				Party::ActiveRenown(now, party);
				return Print(Loc::F("$AG_Console_DoneRenown", "Renown of \"{}\" is now {:.0f}.", party, now));
			}
			if (stat != "merit" && stat != "rep" && stat != "reputation" && stat != "rank") return Print(Usage());
			if (!Guild::Registered()) return Print(NotRegistered());
			if (stat == "rank") {
				int rank, n;
				if (a_set) {
					if (!ParseRank(a_value, rank)) return Print(Loc::F("$AG_Console_NotRank", "\"{}\" is not a rank: E, D, C, B, A, S or 0-5.", a_value));
				} else {
					if (!ParseInt(a_value, n)) return Print(NotNumber(a_value));
					rank = std::clamp(Sum(Guild::Rank(), n), 0, kRankCount - 1);
				}
				Guild::SetRank(rank);
				return Print(Loc::F("$AG_Console_Done", "{} is now {}.", Loc::T("$AG_Console_StatRank", "Rank"), LetterStr(Guild::Rank())));
			}
			int n;
			if (!ParseInt(a_value, n)) return Print(NotNumber(a_value));
			if (stat == "merit") {
				Guild::SetMerit(a_set ? n : Sum(Guild::Merit(), n));
				return Print(Loc::F("$AG_Console_Done", "{} is now {}.", Loc::T("$AG_Console_StatMerit", "Merit"), Guild::Merit()));
			}
			Guild::SetReputation(a_set ? n : Sum(Guild::Reputation(), n));
			Print(Loc::F("$AG_Console_Done", "{} is now {}.", Loc::T("$AG_Console_StatRep", "Reputation"), Guild::Reputation()));
		}

		bool Exec(const RE::SCRIPT_PARAMETER*, RE::SCRIPT_FUNCTION::ScriptData*, RE::TESObjectREFR*, RE::TESObjectREFR*, RE::Script* a_script,
			RE::ScriptLocals*, double&, std::uint32_t&)
		{
			std::vector<std::string> words;
			std::istringstream       line(a_script ? a_script->GetCommand() : std::string());
			for (std::string w; line >> w;) words.push_back(w);
			const auto verb = words.size() > 1 ? Lower(words[1]) : std::string();  // (words[0]: the command's own name)
			if (verb == "show" && words.size() == 2) Show();
			else if ((verb == "add" || verb == "set") && words.size() == 4) Change(verb == "set", words[2], words[3]);
			else Print(Usage());
			return true;
		}
	}

	void Install()
	{
		auto* first = RE::SCRIPT_FUNCTION::GetFirstConsoleCommand();
		if (!first) return;
		bool shortFree = true;
		for (std::uint16_t i = 0; i < RE::SCRIPT_FUNCTION::Commands::kConsoleCommandsEnd; ++i) {
			const auto& c = first[i];
			if (c.functionName && _stricmp(c.functionName, kLong) == 0) {
				SKSE::log::warn("Console: a console command is already named {} - the Guild's command is not added", kLong);
				return;
			}
			if ((c.shortName && _stricmp(c.shortName, kShort) == 0) || (c.functionName && _stricmp(c.functionName, kShort) == 0)) shortFree = false;
		}
		RE::SCRIPT_FUNCTION* slot = nullptr;
		const char*          took = nullptr;
		for (const auto* name : kSlots)
			if ((slot = RE::SCRIPT_FUNCTION::LocateConsoleCommand(name))) {
				took = name;
				break;
			}
		if (!slot) {
			SKSE::log::warn("Console: none of the game's unused console commands is free (other plugins have taken them) - the Guild's command is not added");
			return;
		}
		g_help = Usage();
		slot->functionName = kLong;
		slot->shortName = shortFree ? kShort : "";
		slot->helpString = g_help.c_str();
		slot->referenceFunction = false;
		slot->SetParameters(g_params);
		slot->executeFunction = Exec;
		slot->conditionFunction = nullptr;
		slot->editorFilter = false;
		slot->invalidatesCellList = false;
		if (shortFree) SKSE::log::info("Console: \"{}\" ({}) added in place of the unused {}", kShort, kLong, took);
		else SKSE::log::warn("Console: \"{}\" is another command's name - added as {} only, in place of the unused {}", kShort, kLong, took);
	}
}
