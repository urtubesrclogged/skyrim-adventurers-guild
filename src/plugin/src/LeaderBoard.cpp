// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "LeaderBoard.h"
#include "GameText.h"

#include "ControlsGuard.h"
#include "Counter.h"
#include "Guild.h"
#include "GuildHall.h"
#include "Loc.h"
#include "Party.h"
#include "UiHost.h"
#include "hall/hall.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace AG::LeaderBoard
{
	namespace
	{
		constexpr std::string_view kModel = "adventurersguild\\leaderboard\\agleaderboard";   // known by its model, as the Guild Board
		constexpr RE::FormID kPassedGlobal = 0xFDD;                                          // AG_LB_PassedRival, AdventurersGuild.esp
		constexpr RE::FormID kRenownGlobal = 0xFDE;                                          // AG_LB_PartyRenownGlobal: the player's best party's Renown
		constexpr RE::FormID kPlaceGlobal = 0xFDF;                                           // AG_LB_PlayerPlaceGlobal: its place on the board, 0 with none

		UiHost::Handle              g_view{ 0 };
		std::atomic<bool>           g_open{ false };

		bool Valid() { return g_view && UiHost::Valid(g_view); }

		// ---- the Guild's other parties (names, years, scores and endings; the scores spaced along
		// the player's Renown, about 8.4 an hour, so the Frostbitten falls near the end of a 100-hour playthrough) ----
		struct Old { std::string name; int from, to; float renown; std::string note; };
		std::vector<Old> OldParties()
		{
			const auto war = Loc::T("$AG_LB_NoteWar", "Disbanded (Great War)");
			const auto civil = Loc::T("$AG_LB_NoteCivilWar", "Disbanded (Civil War)");
			const auto gone = Loc::T("$AG_LB_NoteDisbanded", "disbanded");
			return { { Loc::T("$AG_LB_Frostbitten", "The Frostbitten"), 172, 174, 698.0f, war },
			         { Loc::T("$AG_LB_HorkerCompany", "The Horker Company"), 182, 201, 587.0f, civil },
			         { Loc::T("$AG_LB_BaneOfTheRift", "Bane of the Rift"), 196, 200, 489.0f, gone },
			         { Loc::T("$AG_LB_ColdHearth", "The Cold Hearth"), 171, 174, 433.0f, war },
			         { Loc::T("$AG_LB_StendarrsMercenaries", "Stendarr's Mercenaries"), 193, 201, 347.0f, civil },
			         { Loc::T("$AG_LB_CurvedSwords", "Curved Swords"), 197, 199, 283.0f, gone },
			         { Loc::T("$AG_LB_DraugrBait", "Draugr Bait"), 199, 200, 211.0f, Loc::T("$AG_LB_NoteMIA", "MIA") },
			         { Loc::T("$AG_LB_WinterholdFour", "The Winterhold Four"), 197, 201, 168.0f, civil },
			         { Loc::T("$AG_LB_SecondDawn", "Second Dawn"), 200, 201, 96.0f, Loc::T("$AG_LB_NoteKIA", "KIA") },
			         { Loc::T("$AG_LB_ThreeTankards", "The Three Tankards"), 199, 200, 58.0f, gone },
			         { Loc::T("$AG_LB_MadMudcrabs", "The Mad Mudcrabs"), 200, 201, 23.0f, gone } };
		}

		// ---- the parties still climbing: guild.json "leaderBoard". Paced by the player's own party, not the calendar:
		// none moves until the player has registered a party, so none can be on top before the player starts. Each eases
		// from its start into its peak, fast at first and flat once the player's party reaches its levels-off point L:
		// start + (peak - start) x (1 - (1 - P / L)^2) for the player's Renown P below L, then the peak. The Golden Hand's
		// L is set so the player catches him at exactly "catchAt" Renown, whatever their pace ----
		struct Pace { float start, peak, level; };
		// the levels-off point that has a party starting at a_start and peaking at a_peak caught by the player's party at
		// exactly a_at Renown (a_start < a_at < a_peak)
		float CatchLevel(float a_start, float a_peak, float a_at)
		{
			const float f = std::clamp((a_at - a_start) / std::max(1.0f, a_peak - a_start), 0.001f, 0.999f);
			return a_at / (1.0f - std::sqrt(1.0f - f));
		}

		// the named parties, each led by a named leader the player can meet; an id is the party's key on the board
		// ($AG_LB_<id>), in guild.json "leaderBoard.named", in the co-save and in Disband
		constexpr std::array<std::string_view, 7> kNamed{ "Stormbringers", "IronOath", "GreyLanterns", "AshfallCompany", "MeadAndSteel",
		                                                  "TornPage", "SkeeverKings" };
		struct Named { std::string name, leader; int since; };
		std::array<Named, kNamed.size()> NamedParties()   // in kNamed's order
		{
			return { { { Loc::T("$AG_LB_Stormbringers", "Stormbringers"), Loc::T("$AG_LB_StormbringersLeader", "J'zahri"), 198 },
			           { Loc::T("$AG_LB_IronOath", "The Iron Oath"), Loc::T("$AG_LB_IronOathLeader", "Decimus Atellus"), 194 },
			           { Loc::T("$AG_LB_GreyLanterns", "The Grey Lanterns"), Loc::T("$AG_LB_GreyLanternsLeader", "Sigrun Halfhand"), 196 },
			           { Loc::T("$AG_LB_AshfallCompany", "Ashfall Company"), Loc::T("$AG_LB_AshfallCompanyLeader", "Adrisa Faryon"), 199 },
			           { Loc::T("$AG_LB_MeadAndSteel", "Mead and Steel"), Loc::T("$AG_LB_MeadAndSteelLeader", "Halvar"), 197 },
			           { Loc::T("$AG_LB_TornPage", "The Torn Page"), Loc::T("$AG_LB_TornPageLeader", "Vulcar the Blasphemous"), 200 },
			           { Loc::T("$AG_LB_SkeeverKings", "The Skeever Kings"), Loc::T("$AG_LB_SkeeverKingsLeader", "Remy the Sly"), 200 } } };
		}
		bool SameText(std::string_view a, std::string_view b)
		{
			return a.size() == b.size() && std::ranges::equal(a, b, [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
		}
		// a named party by its id or by its name as the board writes it, blind to case: its index in kNamed, -1 for none
		int NamedIndex(std::string_view a_party)
		{
			for (std::size_t i = 0; i < kNamed.size(); ++i)
				if (SameText(a_party, kNamed[i])) return static_cast<int>(i);
			const auto named = NamedParties();
			for (std::size_t i = 0; i < named.size(); ++i)
				if (SameText(a_party, named[i].name)) return static_cast<int>(i);
			return -1;
		}

		struct Config
		{
			Pace                              rival{ 180.0f, 419.0f, CatchLevel(180.0f, 419.0f, 300.0f) };
			std::array<Pace, kNamed.size()>   named{ { { 340.0f, 683.0f, 1800.0f }, { 213.0f, 401.0f, 1600.0f }, { 289.0f, 386.0f, 1500.0f },
			                                           { 88.0f, 279.0f, 1750.0f }, { 177.0f, 263.0f, 1500.0f }, { 47.0f, 241.0f, 1700.0f },
			                                           { 31.0f, 172.0f, 1550.0f } } };
		};
		float Paced(const Pace& a_p, float a_player)
		{
			const float p = std::max(0.0f, a_player);
			if (a_p.level <= 0.0f || p >= a_p.level) return std::floor(a_p.peak);
			const float t = 1.0f - p / a_p.level;
			return std::floor(a_p.start + (a_p.peak - a_p.start) * (1.0f - t * t));
		}

		std::mutex g_lock;
		Config     g_cfg;
		// co-save
		bool  g_passed{ false };
		int   g_endHow{ 0 };       // 0 still on the board; 1 he fell, 2 he left Skyrim (both after his treachery); 3 he died before his quest
		float g_endDay{ -1.0f };
		float g_endScore{ -1.0f }; // his Renown frozen the day he was done (-1: not taken yet, a save from before it was kept)
		// the named parties disbanded by their leader's death, by id: the Renown frozen that day, the day, and whether the
		// leader's card has been handed in ("Disbanded (KIA)"; until then "Disbanded (MIA)")
		struct Ended { float score{ -1.0f }, day{ -1.0f }; bool card{ false }; };
		std::map<std::string, Ended, std::less<>> g_disbanded;
		// the board's news: the player's party passed the Golden Hand (0), is among the first three (1), is first (2). Each
		// line is written once, as a fact the Guild's people may have heard, and kept: CHIM's state carries this save's
		// lines; SkyrimNet is given each once (g_told) as world knowledge (AG_SkyrimNetInit), whose condition shows it only
		// while this save's board globals hold it, so an earlier save reloaded does not know it
		constexpr int                       kNewsCount = 3;
		std::array<std::string, kNewsCount> g_news;
		int                                 g_told{ 0 };   // the news SkyrimNet has been given, 1 << each
		std::chrono::steady_clock::time_point g_loadedAt{};  // (SkyrimNet's script registers for the news as a save loads: none sent before then)

		// the Renown of the player's best party, active or disbanded (0 with none)
		float PlayerRenown(const nlohmann::json& a_standings)
		{
			float best = 0.0f;
			for (auto& p : a_standings) best = std::max(best, p.value("renown", 0.0f));
			return best;
		}

		// caller holds g_lock. The Golden Hand's Renown: paced by the player's party, frozen the day he is done
		float RivalScore(float a_player)
		{
			if (g_endHow && g_endScore >= 0.0f) return g_endScore;
			const float s = Paced(g_cfg.rival, a_player);
			if (g_endHow) g_endScore = s;
			return s;
		}

		// ---- the calendar ----
		constexpr std::array<int, 12> kMonthDays{ 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
		int DayOfYear(RE::Calendar* a_cal)
		{
			int n = 0;
			for (std::uint32_t m = 0; m < a_cal->GetMonth() && m < 12; ++m) n += kMonthDays[m];
			return n + static_cast<int>(a_cal->GetDay()) - 1;
		}
		int YearOf(float a_day)  // the year (of the Fourth Era) a day passed fell in
		{
			auto* cal = RE::Calendar::GetSingleton();
			if (!cal) return 201;
			const int   y = static_cast<int>(cal->GetYear());
			const float back = Guild::Day() - a_day;
			const int   doy = DayOfYear(cal);
			if (back <= static_cast<float>(doy)) return y;
			return y - 1 - static_cast<int>((back - static_cast<float>(doy) - 1.0f) / 365.0f);
		}
		std::string Ord(int a_n)
		{
			const int t = a_n % 100;
			const char* sfx = (t >= 11 && t <= 13) ? "th" : a_n % 10 == 1 ? "st" : a_n % 10 == 2 ? "nd" : a_n % 10 == 3 ? "rd" : "th";
			return Loc::F("$AG_LB_Ordinal", "{0}{1}", a_n, sfx);
		}
		std::string MonthName(std::uint32_t a_m)
		{
			switch (a_m) {
			case 0: return Loc::T("$AG_LB_Month0", "Morning Star");
			case 1: return Loc::T("$AG_LB_Month1", "Sun's Dawn");
			case 2: return Loc::T("$AG_LB_Month2", "First Seed");
			case 3: return Loc::T("$AG_LB_Month3", "Rain's Hand");
			case 4: return Loc::T("$AG_LB_Month4", "Second Seed");
			case 5: return Loc::T("$AG_LB_Month5", "Midyear");
			case 6: return Loc::T("$AG_LB_Month6", "Sun's Height");
			case 7: return Loc::T("$AG_LB_Month7", "Last Seed");
			case 8: return Loc::T("$AG_LB_Month8", "Hearthfire");
			case 9: return Loc::T("$AG_LB_Month9", "Frostfall");
			case 10: return Loc::T("$AG_LB_Month10", "Sun's Dusk");
			default: return Loc::T("$AG_LB_Month11", "Evening Star");
			}
		}

		// ---- the rows ----
		struct Row
		{
			std::string name, leader, note;
			int         from{ 0 }, to{ 0 };
			float       renown{ 0 };
			bool        gone{ false }, yours{ false }, rival{ false }, struck{ false };
		};
		std::vector<Row> Rows(const nlohmann::json& a_standings)   // a_standings: Party::Standings()
		{
			const float today = Guild::Day();
			std::vector<Row> rows;
			auto* player = RE::PlayerCharacter::GetSingleton();
			const std::string you = player ? player->GetDisplayFullName() : std::string();
			const auto& standings = a_standings;
			const float mine = PlayerRenown(standings);
			for (auto& p : standings) {
				Row r; r.name = p.value("name", std::string()); r.yours = true;
				r.from = YearOf(p.value("founded", today)); r.renown = p.value("renown", 0.0f);
				const float dis = p.value("disbanded", -1.0f);
				if (dis >= 0.0f) { r.gone = true; r.to = YearOf(dis); r.note = Loc::T("$AG_LB_NoteDisbanded", "disbanded"); }
				else r.leader = you;
				rows.push_back(std::move(r));
			}
			for (auto& o : OldParties()) rows.push_back({ o.name, "", o.note, o.from, o.to, o.renown, true, false, false, false });
			const auto named = NamedParties();
			std::lock_guard l(g_lock);
			for (std::size_t i = 0; i < named.size(); ++i) {
				auto& n = named[i];
				const auto e = g_disbanded.find(kNamed[i]);
				if (e == g_disbanded.end()) {
					rows.push_back({ n.name, n.leader, "", n.since, 0, Paced(g_cfg.named[i], mine), false, false, false, false });
					continue;
				}
				if (e->second.score < 0.0f) e->second.score = Paced(g_cfg.named[i], mine);
				rows.push_back({ n.name, "", e->second.card ? Loc::T("$AG_LB_NoteDisbandedKIA", "Disbanded (KIA)") : Loc::T("$AG_LB_NoteDisbandedMIA", "Disbanded (MIA)"),
				                 n.since, YearOf(e->second.day), e->second.score, true, false, false, false });
			}
			Row r; r.rival = true; r.name = Loc::T("$AG_LB_GoldenHand", "The Golden Hand"); r.from = 200;
			r.renown = RivalScore(mine);
			if (g_endHow) {
				// after his treachery the Guild strikes his party out, name and Renown, where it stands;
				// dead before his quest it is simply disbanded. Either way it stays on the sheet and sinks as others pass it
				r.gone = true; r.to = YearOf(g_endDay);
				r.struck = g_endHow != 3;
				r.note = r.struck ? Loc::T("$AG_LB_NoteDishonored", "dishonored") : Loc::T("$AG_LB_NoteDisbanded", "disbanded");
			} else r.leader = Loc::T("$AG_LB_GoldenHandLeader", "Caralion of Cloudrest");
			rows.push_back(std::move(r));
			std::ranges::stable_sort(rows, [](const Row& a, const Row& b) { return std::floor(a.renown) > std::floor(b.renown); });
			return rows;
		}
		std::vector<Row> Rows() { return Rows(Party::Standings()); }

		// the place of the player's active party (a_rival false) or of the Golden Hand while he is on the board: 0 with none
		int PlaceOf(const std::vector<Row>& a_rows, bool a_rival)
		{
			for (std::size_t i = 0; i < a_rows.size(); ++i)
				if (a_rival ? (a_rows[i].rival && !a_rows[i].gone) : (a_rows[i].yours && !a_rows[i].gone)) return static_cast<int>(i) + 1;
			return 0;
		}
		// the place of the player's best party, active or disbanded, the one PlayerRenown reads (the rows are ranked, so it is
		// the first of theirs): 0 with none
		int BestPlaceOf(const std::vector<Row>& a_rows)
		{
			for (std::size_t i = 0; i < a_rows.size(); ++i)
				if (a_rows[i].yours) return static_cast<int>(i) + 1;
			return 0;
		}

		nlohmann::json Data(const std::vector<Row>& a_rows)
		{
			nlohmann::json j;
			auto& out = j["rows"] = nlohmann::json::array();
			for (auto& r : a_rows) {
				nlohmann::json x{ { "name", r.name }, { "renown", static_cast<int>(std::floor(r.renown)) }, { "from", r.from }, { "gone", r.gone }, { "yours", r.yours } };
				if (r.gone) { x["to"] = r.to; x["note"] = r.note; }
				else x["leader"] = r.leader;
				if (r.struck) x["struck"] = true;
				out.push_back(std::move(x));
			}
			j["yours"] = PlaceOf(a_rows, false);
			if (auto* cal = RE::Calendar::GetSingleton())
				j["asOf"] = Loc::F("$AG_LB_AsOf", "as it stood on the {0} of {1}, 4E {2} · kept by {3}", Ord(static_cast<int>(cal->GetDay())),
				                   MonthName(cal->GetMonth()), cal->GetYear(), Loc::T("$AG_LB_Keeper", "M. Andalen"));
			return j;
		}
		nlohmann::json Data() { return Data(Rows()); }

		void Refresh(const std::vector<Row>& a_rows)
		{
			if (g_open.load() && Valid()) UiHost::Js(g_view, "window.agSetData(" + GameText::Dump(Data(a_rows)) + ")");
		}
		void Refresh()
		{
			if (g_open.load() && Valid()) Refresh(Rows());
		}

		void SendModEvent(const char* a_name, const std::string& a_str, float a_num)
		{
			SKSE::ModCallbackEvent ev{ a_name, a_str.c_str(), a_num, RE::PlayerCharacter::GetSingleton() };
			if (auto* src = SKSE::GetModCallbackEventSource()) src->SendEvent(&ev);
		}

		void SetGlobal(RE::FormID a_id, float a_value)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (auto* g = dh ? dh->LookupForm<RE::TESGlobal>(a_id, "AdventurersGuild.esp") : nullptr) g->value = a_value;
		}

		// ---- the board's story pieces: the hall places two NIFs on the board's own spot, and
		// they are shown when the story calls for them, as the Guild Board's day arrangements are: a fresh slip pinned up
		// once the player has a party (AGLeaderSlip.nif), the Golden Hand's row struck through once Caralion is dishonored
		// (AGLeaderStrike.nif). Known by their models; nothing stored in the save: the state decides each time ----
		constexpr std::string_view kSlipModel = "adventurersguild\\leaderboard\\agleaderslip";
		constexpr std::string_view kStrikeModel = "adventurersguild\\leaderboard\\agleaderstrike";

		// whether a form's model path holds a_needle (written lower case, with backslashes), blind to case and slashes and
		// without copying the path: the load sink asks it of every Activator the game loads
		bool ModelHas(RE::TESBoundObject* a_base, std::string_view a_needle)
		{
			auto* model = a_base ? a_base->As<RE::TESModel>() : nullptr;
			const char* path = model ? model->GetModel() : nullptr;
			if (!path) return false;
			const std::string_view p(path);
			auto norm = [](char c) { return c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
			for (std::size_t i = 0; i + a_needle.size() <= p.size(); ++i) {
				std::size_t k = 0;
				while (k < a_needle.size() && norm(p[i + k]) == a_needle[k]) ++k;
				if (k == a_needle.size()) return true;
			}
			return false;
		}
		bool IsBoard(RE::TESObjectREFR* a_ref)
		{
			auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
			return base && base->Is(RE::FormType::Activator) && ModelHas(base, kModel);
		}
		int PieceOf(RE::TESObjectREFR* a_ref)  // 1 the slip, 2 the strike, 0 neither (the hall makes them statics)
		{
			auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
			if (!base || base->Is(RE::FormType::Activator)) return 0;
			return ModelHas(base, kSlipModel) ? 1 : ModelHas(base, kStrikeModel) ? 2 : 0;
		}

		// Game thread only (the load sink's task, Check, EndRival's task): the pieces found in the board's cell when its 3D
		// last loaded. Kept so the half-minute check touches two references, not every one in the player's cell
		std::vector<std::pair<RE::FormID, int>> g_pieces;

		void SetPieces(bool a_slip)  // a_slip: the player has a party (Party::Standings() not empty)
		{
			if (g_pieces.empty() || Guild::Dormant()) return;
			bool strike;
			{
				std::lock_guard l(g_lock);
				strike = g_endHow == 1 || g_endHow == 2;
			}
			for (auto& [id, k] : g_pieces) {
				auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
				if (!ref || ref->IsDeleted()) continue;
				const bool want = k == 1 ? a_slip : strike;
				if (want && ref->IsDisabled()) ref->Enable(false);
				else if (!want && !ref->IsDisabled()) ref->Disable();
			}
		}
		// the board's cell has loaded: find its pieces (a hidden piece loads no 3D of its own, so the board's load is the cue),
		// then show or hide each before the player sees the wall
		void ScanPieces(RE::TESObjectCELL* a_cell)
		{
			if (!a_cell) return;
			g_pieces.clear();
			a_cell->ForEachReference([](RE::TESObjectREFR* a_ref) {
				if (const int k = PieceOf(a_ref)) g_pieces.emplace_back(a_ref->GetFormID(), k);
				return RE::BSContainer::ForEachResult::kContinue;
			});
			SetPieces(!Party::Standings().empty());
		}

		class LoadSink : public RE::BSTEventSink<RE::TESObjectLoadedEvent>
		{
		public:
			static LoadSink* Get()
			{
				static LoadSink s;
				return &s;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_e, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
			{
				if (!a_e || !a_e->loaded || !IsBoard(RE::TESForm::LookupByID<RE::TESObjectREFR>(a_e->formID))) return RE::BSEventNotifyControl::kContinue;
				const auto id = a_e->formID;
				SKSE::GetTaskInterface()->AddTask([id] {   // (enabling and disabling from inside the load event: deferred)
					if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id)) ScanPieces(ref->GetParentCell());
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		bool SkyrimNetLoaded()
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* file = dh ? dh->LookupModByName("SkyrimNet.esp") : nullptr;
			return file && file->GetCompileIndex() != 0xFF;
		}

		// the board's news (g_news), from the ranking just made: written the first time each holds, and sent to SkyrimNet
		void TellNews(const std::vector<Row>& a_rows)
		{
			const int best = BestPlaceOf(a_rows), active = PlaceOf(a_rows, false);
			if (best < 1) return;
			auto* player = RE::PlayerCharacter::GetSingleton();
			const std::string you = player ? player->GetDisplayFullName() : std::string();
			const bool net = SkyrimNetLoaded() && std::chrono::steady_clock::now() - g_loadedAt > std::chrono::seconds(10);
			std::vector<std::pair<int, std::string>> send;
			{
				std::lock_guard l(g_lock);
				const bool holds[kNewsCount] = { g_passed, best <= 3, best == 1 };
				for (int k = 0; k < kNewsCount; ++k) {
					if (!holds[k]) continue;
					auto& line = g_news[k];
					if (line.empty()) {
						const auto& party = a_rows[(k == 0 && active > 0 ? active : best) - 1].name;   // (passing him: the party that did it)
						line = k == 0 ? Loc::F("$AG_LB_NewsPassed", "{0}, the adventuring party of {1}, has risen above Caralion of Cloudrest's Golden Hand on the Adventurers Guild's party leader board.", party, you)
						     : k == 1 ? Loc::F("$AG_LB_NewsTopThree", "{0}, the adventuring party of {1}, is written in red among the first three parties on the Adventurers Guild's party leader board.", party, you)
						              : Loc::F("$AG_LB_NewsFirst", "{0}, the adventuring party of {1}, stands first on the Adventurers Guild's party leader board, above the Frostbitten, who had held it since the Great War.", party, you);
						SKSE::log::info("LeaderBoard: news: {}", line);
					}
					if (net && !(g_told & (1 << k))) {
						g_told |= 1 << k;
						send.emplace_back(k, line);
					}
				}
			}
			for (auto& [k, line] : send) SendModEvent("AG_LeaderBoard_News", line, static_cast<float>(k));
		}

		// The standings for the NPCs' lines (dialogue conditions read globals, not natives), the board's story pieces, the
		// day the player's party passed him, and the board's news. One look at the standings and one ranking serve all of it
		void Check()
		{
			if (Guild::Dormant()) return;
			const auto standings = Party::Standings();
			const auto rows = Rows(standings);
			SetGlobal(kRenownGlobal, std::floor(PlayerRenown(standings)));
			SetGlobal(kPlaceGlobal, static_cast<float>(BestPlaceOf(rows)));
			SetPieces(!standings.empty());
			bool passedNow = false;
			{
				std::lock_guard l(g_lock);
				passedNow = !g_passed && !g_endHow;
			}
			if (passedNow) {
				const int mine = PlaceOf(rows, false), his = PlaceOf(rows, true);
				if (mine > 0 && his > 0 && mine < his) {
					{
						std::lock_guard l(g_lock);
						g_passed = true;
					}
					SetGlobal(kPassedGlobal, 1.0f);
					SKSE::log::info("LeaderBoard: the player's party ({}) passed the Golden Hand ({})", mine, his);
					SendModEvent("AG_LeaderBoard_PassedRival", "", static_cast<float>(mine));
				}
			}
			TellNews(rows);
			Refresh(rows);
		}

		void OnClose(const std::string&) { Close(); }  // on the game thread (UiHost)

		std::atomic<bool> g_pending{ false };  // asked for in a conversation: opens as the Dialogue Menu closes
		class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			static MenuSink* Get()
			{
				static MenuSink s;
				return &s;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (a_e && !a_e->opening && a_e->menuName == RE::DialogueMenu::MENU_NAME && g_pending.exchange(false))
					SKSE::GetTaskInterface()->AddTask([] { Open(); });
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		class ActivateSink : public RE::BSTEventSink<RE::TESActivateEvent>
		{
		public:
			static ActivateSink* Get()
			{
				static ActivateSink s;
				return &s;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_e, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				if (!a_e || !a_e->actionRef || !a_e->actionRef->IsPlayerRef() || !IsBoard(a_e->objectActivated.get())) return RE::BSEventNotifyControl::kContinue;
				SKSE::GetTaskInterface()->AddTask([] { Open(); });
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void LoadConfig()
	{
		Config c;
		try {
			std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/guild.json");
			if (f) {
				auto j = nlohmann::json::parse(f, nullptr, true, true);
				if (j.contains("leaderBoard")) {
					const auto& b = j.at("leaderBoard");
					auto pace = [](const nlohmann::json& a_j, Pace a_p) {
						a_p.start = std::max(0.0f, a_j.value("start", a_p.start));
						a_p.peak = std::max(a_p.start, a_j.value("peak", a_p.peak));
						if (a_j.contains("catchAt") && a_p.peak - a_p.start > 2.0f) {   // the player's party catches it at exactly this Renown
							const float at = std::clamp(a_j.at("catchAt").get<float>(), a_p.start + 1.0f, a_p.peak - 1.0f);
							a_p.level = CatchLevel(a_p.start, a_p.peak, at);
						} else a_p.level = std::max(1.0f, a_j.value("levelsAt", a_p.level));
						return a_p;
					};
					if (b.contains("rival")) c.rival = pace(b.at("rival"), c.rival);
					if (auto n = b.find("named"); n != b.end() && n->is_object())
						for (auto& [id, p] : n->items()) {
							const auto it = std::ranges::find_if(kNamed, [&](std::string_view k) { return SameText(k, id); });
							if (it == kNamed.end()) SKSE::log::warn("LeaderBoard: guild.json: leaderBoard.named: no party {}", id);
							else c.named[static_cast<std::size_t>(it - kNamed.begin())] = pace(p, c.named[static_cast<std::size_t>(it - kNamed.begin())]);
						}
				}
			}
		} catch (const std::exception& e) {
			SKSE::log::error("LeaderBoard: guild.json: {}", e.what());
		}
		std::lock_guard l(g_lock);
		g_cfg = std::move(c);
	}

	void Install()
	{
		if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
			events->AddEventSink<RE::TESActivateEvent>(ActivateSink::Get());
			events->AddEventSink<RE::TESObjectLoadedEvent>(LoadSink::Get());
		}
		if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuSink::Get());
		g_view = UiHost::Create({ "leaderboard", "leaderboard.html", UiHost::Layer::kPanel, false, false });
		if (!g_view) return;  // UiHost says why in the log
		UiHost::Listen(g_view, "agClose", OnClose);
		UiHost::OnHostClosed(g_view, [] { Close(); });
	}

	void Register()
	{
		std::thread([] {
			for (;;) {
				std::this_thread::sleep_for(std::chrono::seconds(30));
				SKSE::GetTaskInterface()->AddTask([] { Check(); });
			}
		}).detach();
	}

	void Open()
	{
		if (g_open.load() || Guild::Dormant()) return;
		if (!Valid()) {
			RE::SendHUDMessage::ShowHUDMessage(Loc::T("$AG_Hud_LeaderBoardNoPrisma", "The leader board needs PrismaUI to be read.").c_str());
			return;
		}
		g_open = true;
		UiHost::Js(g_view, "window.agStrings(" + GameText::Dump(Loc::UiStrings()) + ")");
		UiHost::Js(g_view, "window.agOpened && window.agOpened()");
		UiHost::Js(g_view, REL::Module::IsVR() ? "window.agFlat && window.agFlat(false)" : "window.agFlat && window.agFlat(true)");
		// the sheet's heading names the installed hall's site: 0 no hall (the inns' copy), 1 Riverwood, 2 Solitude
		const int site = !GuildHall::Loaded() ? 0 : Hall::SitePlace() == 2 ? 2 : 1;
		UiHost::Js(g_view, std::format("window.agHall && window.agHall({})", site));
		Check();   // the standings as of now, then the data
		SKSE::GetTaskInterface()->AddTask([] { Invoke(std::format("window.agInputMode({})", Counter::PadMode())); });
		if (!UiHost::ManagesControls()) {  // Prisma UI only: Magelight UI suspends the player's controls itself
			ControlsGuard::Shown();
			ControlsGuard::Mask();
		}
		UiHost::Show(g_view);
		if (!UiHost::Focus(g_view)) {  // another mod's page has the input
			Close();
			return;
		}
		SKSE::log::info("LeaderBoard: opened");
	}

	void OpenAfterDialogue()
	{
		g_pending = true;
		// if the Dialogue Menu is somehow already gone, open right away (as Counter::OpenAfterDialogue)
		SKSE::GetTaskInterface()->AddTask([] {
			auto* ui = RE::UI::GetSingleton();
			if (ui && !ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) && g_pending.exchange(false)) Open();
		});
	}

	void Close()
	{
		if (!g_open.exchange(false) || !Valid()) return;
		UiHost::Unfocus(g_view);
		UiHost::Hide(g_view);
		if (!UiHost::ManagesControls()) {
			ControlsGuard::Unmask();
			ControlsGuard::Hidden();
		}
	}

	bool IsOpen() { return g_open.load(); }

	void Invoke(const std::string& a_script)
	{
		if (g_open.load() && Valid()) UiHost::Js(g_view, a_script);
	}

	int Rank() { return PlaceOf(Rows(), false); }
	int RivalRank() { return PlaceOf(Rows(), true); }

	void EndRival(int a_how)
	{
		if (a_how < 1 || a_how > 3) return;
		const float mine = PlayerRenown(Party::Standings());
		float       at;
		{
			std::lock_guard l(g_lock);
			if (g_endHow) return;
			at = g_endScore = Paced(g_cfg.rival, mine);
			g_endHow = a_how; g_endDay = Guild::Day();
		}
		SKSE::log::info("LeaderBoard: the Golden Hand is done ({}) at {}", a_how == 1 ? "he fell" : a_how == 2 ? "he left Skyrim" : "he died before his quest", at);
		SKSE::GetTaskInterface()->AddTask([] { SetPieces(!Party::Standings().empty()); });   // (a native call: the pieces are touched on the game's thread)
		Refresh();
	}

	void Disband(std::string_view a_party, bool a_cardHandedIn)
	{
		const int i = NamedIndex(a_party);
		if (i < 0) {
			SKSE::log::warn("LeaderBoard: Disband: no named party {}", a_party);
			return;
		}
		const float mine = PlayerRenown(Party::Standings());
		float       at;
		bool        fresh;
		{
			std::lock_guard l(g_lock);
			auto [e, made] = g_disbanded.try_emplace(std::string(kNamed[i]));
			fresh = made;
			if (!fresh && (e->second.card || !a_cardHandedIn)) return;   // already as asked: its Renown stays frozen, a card stays handed in
			if (fresh) { e->second.score = Paced(g_cfg.named[i], mine); e->second.day = Guild::Day(); }
			if (e->second.score < 0.0f) e->second.score = Paced(g_cfg.named[i], mine);
			e->second.card = e->second.card || a_cardHandedIn;
			at = e->second.score;
		}
		SKSE::log::info("LeaderBoard: {} {} at {}{}", kNamed[i], fresh ? "disbanded" : "leader's card handed in", at, a_cardHandedIn ? " (KIA)" : " (MIA)");
		Refresh();
	}

	bool IsDisbanded(std::string_view a_party)
	{
		const int i = NamedIndex(a_party);
		std::lock_guard l(g_lock);
		return i >= 0 && g_disbanded.contains(kNamed[i]);
	}

	std::string Dump()
	{
		nlohmann::json j = Data();
		std::lock_guard l(g_lock);
		j["rival"] = { { "passed", g_passed }, { "endHow", g_endHow }, { "endDay", g_endDay }, { "endScore", g_endScore } };
		auto& d = j["disbanded"] = nlohmann::json::object();
		for (auto& [id, e] : g_disbanded) d[id] = { { "score", e.score }, { "day", e.day }, { "card", e.card } };
		return GameText::Dump(j, 1);
	}

	std::vector<std::string> News()
	{
		std::lock_guard l(g_lock);
		std::vector<std::string> out;
		for (auto& n : g_news)
			if (!n.empty()) out.push_back(n);
		return out;
	}

	nlohmann::json Save()
	{
		std::lock_guard l(g_lock);
		nlohmann::json d = nlohmann::json::object();
		for (auto& [id, e] : g_disbanded) d[id] = { { "score", e.score }, { "day", e.day }, { "card", e.card } };
		return { { "passed", g_passed }, { "endHow", g_endHow }, { "endDay", g_endDay }, { "endScore", g_endScore },
		         { "news", g_news }, { "told", g_told }, { "disbanded", std::move(d) } };
	}

	void Load(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_lock);
		g_passed = a_j.value("passed", false);
		g_endHow = a_j.value("endHow", 0);
		g_endDay = a_j.value("endDay", -1.0f);
		g_endScore = a_j.value("endScore", -1.0f);   // (missing: taken at the next look, from the player's Renown then)
		g_news = {};
		if (auto n = a_j.find("news"); n != a_j.end() && n->is_array())   // (a save from before the news: written at the next look)
			for (std::size_t i = 0; i < n->size() && i < g_news.size(); ++i)
				if ((*n)[i].is_string()) g_news[i] = (*n)[i].get<std::string>();
		g_told = a_j.value("told", 0);
		g_disbanded.clear();
		if (auto d = a_j.find("disbanded"); d != a_j.end() && d->is_object())   // (a save from before the named parties: none)
			for (auto& [id, e] : d->items())
				if (e.is_object()) g_disbanded[id] = { e.value("score", -1.0f), e.value("day", -1.0f), e.value("card", false) };
		g_loadedAt = std::chrono::steady_clock::now();
	}

	void Revert()
	{
		std::lock_guard l(g_lock);
		g_passed = false; g_endHow = 0; g_endDay = -1.0f; g_endScore = -1.0f;
		g_news = {}; g_told = 0; g_disbanded.clear(); g_loadedAt = std::chrono::steady_clock::now();
	}
}
