// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "GuildHall.h"

#include "BountyWatch.h"
#include "Guild.h"
#include "Loc.h"
#include "MissiveWatch.h"
#include "hall/hall.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <atomic>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_set>
#include <vector>


namespace AG::GuildHall
{
	namespace
	{
		// the hall's plugin
		constexpr std::array<std::string_view, 1> kPlugins{ "AdventurersGuild - Guild Hall.esp" };
		// the clerks: Margot Belleau (day) and Elise Varnier (evening), their actor bases. Fixed IDs: the hall's merge step
		// gives every NPC record its NPC-build ID + 0x7800 (the NPC session, 2026-10-27). They are kept OUT of
		// AG_GuildLiaisonFaction (Guild's load watcher asks IsClerk): the core plugin's shared ask/nofee lines take anyone in
		// it, and the answers that follow are the innkeepers' own, so register, promote and card replacement would dead-end
		// with a clerk. Their own business topic (the hall's plugin, kBusinessTopic) opens the counter the way the
		// innkeepers' does: Guild's line watcher sees it begin (IsBusinessTopic). Its lines' fragment
		// (AG_Native.ActionOpenCounter) is SkyrimNet's way in, as on the innkeepers' lines; in the Dialogue Menu it opened
		// nothing (the SE test install, 2026-10-27).
		constexpr std::array<RE::FormID, 2> kClerks{ 0x8000, 0x800E };
		// the promotion trials' records, at fixed IDs of their block (0x9800-0x99FF, the hall session's grant, 2026-11-05;
		// npcgen's "Promotion trials" section makes them first, in this order): the global that conditions their dialogue,
		// the five quests (D ... S) and the five creatures' actor bases
		constexpr RE::FormID kTrialGlobal = 0x9800, kTrialQuests = 0x9802, kTrialCreatures = 0x9807;
		constexpr RE::FormID kSteadyHandsQuest = 0x9AC0;   // Nessa's Steady Hands (npcgen, her block's first record)
		constexpr RE::FormID kGuildSecretsQuest = 0x9C00;  // Guild Secrets, AGHallGuildSecretsQuest (npcgen, its block's first record)
		constexpr std::string_view          kBusinessTopic = "AGHallClerkTopicBusiness";

		template <class T>
		T* HallForm(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!dh) return nullptr;
			for (auto p : kPlugins)
				if (dh->LookupModByName(p))
					if (auto* f = dh->LookupForm<T>(a_local, p)) return f;
			return nullptr;
		}

		// Missives' hold names, in the order the picker lists them, and the town of each hold's counter
		struct Hold { const char* key; const char* city; };
		constexpr std::array<Hold, 10> kHolds{ { { "Whiterun", "Whiterun" }, { "Haafingar", "Solitude" }, { "Eastmarch", "Windhelm" },
			{ "Rift", "Riften" }, { "Reach", "Markarth" }, { "Falkreath", "Falkreath" }, { "Hjaalmarch", "Morthal" },
			{ "Pale", "Dawnstar" }, { "Winterhold", "Winterhold" }, { "Solstheim", "Raven Rock" } } };

		// a hold's name in the player's language (each key written out: tools/make_translations.py reads them from here)
		std::string HoldName(const Hold& a_h)
		{
			const std::string_view k = a_h.key;
			if (k == "Whiterun") return Loc::T("$AG_Hold_Whiterun", "Whiterun");
			if (k == "Haafingar") return Loc::T("$AG_Hold_Haafingar", "Haafingar");
			if (k == "Eastmarch") return Loc::T("$AG_Hold_Eastmarch", "Eastmarch");
			if (k == "Rift") return Loc::T("$AG_Hold_Rift", "The Rift");
			if (k == "Reach") return Loc::T("$AG_Hold_Reach", "The Reach");
			if (k == "Falkreath") return Loc::T("$AG_Hold_Falkreath", "Falkreath");
			if (k == "Hjaalmarch") return Loc::T("$AG_Hold_Hjaalmarch", "Hjaalmarch");
			if (k == "Pale") return Loc::T("$AG_Hold_Pale", "The Pale");
			if (k == "Winterhold") return Loc::T("$AG_Hold_Winterhold", "Winterhold");
			return Loc::T("$AG_Hold_Solstheim", "Solstheim");
		}
		const Hold* HoldByKey(const std::string& a_key)
		{
			for (auto& h : kHolds)
				if (a_key == h.key) return &h;
			return nullptr;
		}
		const Hold* HoldByCity(const std::string& a_city)
		{
			for (auto& h : kHolds)
				if (a_city == h.city) return &h;
			return nullptr;
		}
	}

	bool IsBranch(const std::string& a_branch) { return a_branch == kBranch; }

	bool Loaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh) return false;
		for (auto p : kPlugins)
			if (dh->LookupModByName(p)) return true;
		return false;
	}

	namespace
	{
		// the toggles as the MCM set them; until it does (a game's first seconds), the 2.0 default: all on
		std::array<std::atomic<bool>, static_cast<std::size_t>(Only::kCount)> g_only{ true, true, true, true, true, true, true, true };
		std::atomic<bool> g_followersByHand{ true };
		std::atomic<bool> g_trials{ true };  // MCM > Guild Hall > Promotion Trials, on by default

		// each one in effect, as a global of the core plugin: registration and promotion for the innkeepers' lines
		// (AG_HallRegistrationGlobal 0xFD2, AG_HallPromotionGlobal 0xFD3), every one for SkyrimNet's actions and knowledge
		// (the rest 0xFD5-0xFDA), in GuildHall::Only's order
		constexpr std::array<RE::FormID, static_cast<std::size_t>(Only::kCount)> kGlobals{ 0xFD2, 0xFD3, 0xFD5, 0xFD6, 0xFD7, 0xFD8, 0xFD9, 0xFDA };
		void SyncGlobal(Only a_what)
		{
			const auto i = static_cast<std::size_t>(a_what);
			auto*      dh = RE::TESDataHandler::GetSingleton();
			auto*      g = dh && i < kGlobals.size() ? dh->LookupForm<RE::TESGlobal>(kGlobals[i], "AdventurersGuild.esp") : nullptr;
			if (!g) {
				SKSE::log::warn("GuildHall: the hall-only global {:03X} is missing (AdventurersGuild.esp) - dialogue and SkyrimNet will not follow toggle {}",
					i < kGlobals.size() ? kGlobals[i] : 0, i);
				return;
			}
			g->value = OnlyAtHall(a_what) ? 1.0f : 0.0f;
		}
	}

	void SetOnly(Only a_what, bool a_on)
	{
		const auto i = static_cast<std::size_t>(a_what);
		if (i >= g_only.size()) return;
		if (g_only[i].exchange(a_on) != a_on)
			SKSE::log::info("GuildHall: hall-only toggle {} {}{}", i, a_on ? "on" : "off", a_on && !Loaded() ? " (no effect: the hall's plugin is not loaded)" : "");
		SyncGlobal(a_what);
		if (a_what == Only::kRegistration) Guild::RegistrationRouteChanged();
	}

	bool OnlyAtHall(Only a_what)
	{
		const auto i = static_cast<std::size_t>(a_what);
		if (a_what == Only::kPromotion && TrialsOn()) return true;  // a trial is set by the Guild Master, at the hall
		return i < g_only.size() && g_only[i].load() && Loaded();
	}

	RE::TESQuest* TrialQuest(int a_rank)
	{
		return a_rank >= 1 && a_rank <= 5 ? HallForm<RE::TESQuest>(kTrialQuests + static_cast<RE::FormID>(a_rank - 1)) : nullptr;
	}

	bool TrialsOn() { return g_trials.load() && TrialQuest(1) != nullptr; }

	void SetTrials(bool a_on)
	{
		const bool was = TrialsOn();
		if (g_trials.exchange(a_on) != a_on)
			SKSE::log::info("GuildHall: promotion trials {}{}", a_on ? "on" : "off", a_on && !TrialQuest(1) ? " (no effect: the hall's trial quests are not loaded)" : "");
		if (auto* g = HallForm<RE::TESGlobal>(kTrialGlobal)) g->value = TrialsOn() ? 1.0f : 0.0f;
		SyncGlobal(Only::kPromotion);
		// a trial under way ends with the toggle (its quest script's Cancel): the player may promote at once
		if (was && !TrialsOn())
			for (int r = 1; r <= 5; ++r)
				if (auto* q = TrialQuest(r); q && q->IsRunning()) CallTrial(q, "Cancel");
	}

	int TrialCreatureRank(RE::TESNPC* a_base)
	{
		if (!a_base) return -1;
		for (int r = 1; r <= 5; ++r)
			if (auto* npc = HallForm<RE::TESNPC>(kTrialCreatures + static_cast<RE::FormID>(r - 1)); npc && npc == a_base) return r;
		return -1;
	}

	bool CallTrial(RE::TESQuest* a_quest, const char* a_function)
	{
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm || !a_quest) return false;
		const auto handle = vm->GetObjectHandlePolicy()->GetHandleForObject(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), a_quest);
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		auto* args = RE::MakeFunctionArguments();
		const bool ok = vm->DispatchMethodCall(handle, "AGHallTrialQuestScript", a_function, args, cb);
		delete args;
		SKSE::log::info("GuildHall: {} on trial quest {:08X}{}", a_function, a_quest->GetFormID(), ok ? "" : " - not called");
		return ok;
	}

	void SteadyHandsHit(RE::Actor* a_attacker, RE::TESObjectREFR* a_target, RE::FormID a_source)
	{
		static bool s_called = false;   // once per session; the quest's script also says it only once
		if (s_called || !a_attacker || !a_target) return;
		auto* q = HallForm<RE::TESQuest>(kSteadyHandsQuest);
		if (!q || !q->IsEnabled() || q->IsStopping()) return;
		const auto stage = q->GetCurrentStageID();
		if (stage < 10 || stage >= 30) return;
		auto* nessa = q->GetAliasedRef(0).get().get();
		if (!nessa || nessa != a_attacker) return;
		auto* target = a_target->As<RE::Actor>();
		auto* weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(a_source);
		if (!target || target->IsDead() || !weapon || !weapon->IsBow()) return;
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) return;
		const auto handle = vm->GetObjectHandlePolicy()->GetHandleForObject(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), q);
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		auto* args = RE::MakeFunctionArguments();
		s_called = vm->DispatchMethodCall(handle, "AGHallSteadyHandsQuestScript", "FirstHit", args, cb);
		delete args;
		SKSE::log::info("GuildHall: Nessa's first hit in Steady Hands{}", s_called ? "" : " - not called");
	}

	RE::TESQuest* GuildSecretsQuest() { return HallForm<RE::TESQuest>(kGuildSecretsQuest); }
	// (not HallForm<RE::TESForm>: LookupForm<T> keeps a form only if it Is(T::FORMTYPE), and TESForm's is None, so it never kept one)
	RE::TESForm* HallFormAt(RE::FormID a_local)
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh) return nullptr;
		for (auto p : kPlugins)
			if (dh->LookupModByName(p))
				if (auto* f = dh->LookupForm(a_local, p)) return f;
		return nullptr;
	}

	bool Allows(Only a_what, const std::string& a_branch) { return IsBranch(a_branch) || !OnlyAtHall(a_what); }

	std::string AtHallNote() { return Loc::T("$AG_UI_AtGuildHall", "At the Guild Hall"); }

	std::string RefusedHere() { return Loc::T("$AG_Hall_OnlyThere", "Only the Guild Hall offers that."); }

	std::optional<Only> ServiceFeature(std::string_view a_id)
	{
		if (a_id == "appraisal" || a_id == "perk" || a_id.starts_with("train:")) return Only::kTraining;
		if (a_id.starts_with("ware:")) return Only::kBoxes;
		if (a_id.starts_with("lib:")) return Only::kLibrary;
		if (a_id.starts_with("tome:")) return Only::kTomes;
		if (a_id.starts_with("augment:")) return Only::kAugments;
		return std::nullopt;
	}

	void GreyServices(nlohmann::json& a_services, const std::string& a_branch)
	{
		if (!a_services.is_array()) return;
		for (auto& row : a_services) {
			const auto f = ServiceFeature(row.value("id", ""));
			if (!f || Allows(*f, a_branch)) continue;
			row["available"] = false;
			row["note"] = AtHallNote();
		}
	}

	void SetFollowersByHand(bool a_on)
	{
		if (g_followersByHand.exchange(a_on) != a_on) SKSE::log::info("GuildHall: followers registered {}", a_on ? "by hand" : "on recruitment");
	}

	bool FollowersByHand() { return g_followersByHand.load(); }

	std::vector<RE::FormID> ClerkBases()
	{
		std::vector<RE::FormID> out;
		for (const auto id : kClerks)
			if (auto* npc = HallForm<RE::TESNPC>(id)) out.push_back(npc->GetFormID());
		return out;
	}

	bool IsClerk(RE::Actor* a_actor)
	{
		auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
		if (!base) return false;
		const auto clerks = ClerkBases();
		return std::ranges::find(clerks, base->GetFormID()) != clerks.end();
	}

	bool IsBusinessTopic(std::string_view a_editorID) { return a_editorID == kBusinessTopic; }

	std::string_view ClerkTopic(std::string_view a_editorID)
	{
		constexpr std::string_view kPrefix = "AGHallClerkTopic";
		if (!a_editorID.starts_with(kPrefix)) return {};
		const auto rest = a_editorID.substr(kPrefix.size());
		for (std::string_view k : { "RegisterPay", "PromotePay", "Replace", "CardHandIn", "StampRest" })
			if (rest == k) return k;
		return {};
	}

	void CounterData(nlohmann::json& a_data)
	{
		a_data["hall"] = true;
		auto holds = nlohmann::json::array();
		for (auto& h : kHolds) holds.push_back({ { "key", h.key }, { "name", HoldName(h) } });
		a_data["holds"] = std::move(holds);

		auto posts = MissiveWatch::AllPostings();
		for (auto& p : posts) {
			const auto* h = HoldByKey(p.value("hold", ""));
			p["holdName"] = h ? HoldName(*h) : p.value("hold", "");
			p["city"] = Guild::CityName(p.value("city", h ? h->city : ""));
		}
		a_data["postings"] = std::move(posts);

		// the hall posts no bounty above the rank of work the player may take, as the missives' gate does; the
		// player's own (taken or slain) is always listed, as a town counter lists it
		static constexpr std::string_view kRanks = "EDCBAS";
		const int rank = Guild::WorkRank();
		auto      bounties = nlohmann::json::array();
		for (auto& b : BountyWatch::All()) {
			const auto tier = b.value("tier", "E");
			if (const auto r = kRanks.find(tier.empty() ? 'E' : tier[0]);
				b.value("state", "offer") == "offer" && r != std::string_view::npos && static_cast<int>(r) > rank) continue;
			const auto* h = HoldByCity(b.value("city", ""));
			if (!h) continue;
			b["hold"] = h->key;
			b["holdName"] = HoldName(*h);
			b["city"] = Guild::CityName(h->city);
			bounties.push_back(std::move(b));
		}
		a_data["bounties"] = std::move(bounties);
		BountyRequests(a_data, {});  // every hold with none running may be asked for one
	}

	void BountyRequests(nlohmann::json& a_data, const std::string& a_onlyCity)
	{
		auto rows = nlohmann::json::array();
		for (const auto& city : BountyWatch::RequestCities()) {
			if (!a_onlyCity.empty() && city != a_onlyCity) continue;
			if (const auto* h = HoldByCity(city)) rows.push_back({ { "city", city }, { "hold", h->key }, { "holdName", HoldName(*h) } });
		}
		a_data["requests"] = std::move(rows);
		// the reason only where a bounty could be requested at all (Solstheim posts none)
		const auto* only = a_onlyCity.empty() ? nullptr : HoldByCity(a_onlyCity);
		if (a_onlyCity.empty() || (only && std::string_view(only->key) != "Solstheim")) {
			// every kind out, or a kind free with no target in any hold offered here
			if (BountyWatch::AllKindsHeld() || (a_data["requests"].empty() && BountyWatch::Requestable()))
				a_data["requestWhy"] = Loc::T("$AG_Bounty_NoneLeft", "You already have a bounty of every kind the Jarls post, or they have none left to offer. Complete one or come back later.");
		}
	}

	std::string HoldNameOfCity(const std::string& a_city)
	{
		const auto* h = HoldByCity(a_city);
		return h ? HoldName(*h) : a_city;
	}

	void NameHold(nlohmann::json& a_row)
	{
		if (const auto* h = HoldByCity(a_row.value("city", ""))) {
			a_row["hold"] = h->key;
			a_row["holdName"] = HoldName(*h);
		}
	}

	namespace
	{
		bool ScreenSpaceGIOn()
		{
			if (!REX::W32::GetModuleHandleW(L"CommunityShaders.dll") || !std::filesystem::exists("Data/Shaders/Features/ScreenSpaceGI.ini")) return false;
			std::ifstream in("Data/SKSE/Plugins/CommunityShaders/SettingsUser.json");
			if (!in) return true;  // (its default: on)
			const auto j = nlohmann::json::parse(in, nullptr, false);
			if (j.is_discarded()) return true;
			if (const auto boot = j.find("Disable at Boot"); boot != j.end() && boot->is_object() && boot->value("ScreenSpaceGI", false)) return false;
			if (const auto gi = j.find("Screen Space GI"); gi != j.end() && gi->is_object()) return gi->value("EnableGI", true);
			return true;
		}

		RE::Color Grey(std::uint8_t a_r, std::uint8_t a_g, std::uint8_t a_b) { return RE::Color(a_r, a_g, a_b, 0); }

		// Community Shaders' Light Limit Fix, which lifts the vanilla renderer's few lights a shape: its DLL, its feature file,
		// and not switched off at boot (the same test as the screen-space GI's)
		bool LightLimitFixOn()
		{
			if (!REX::W32::GetModuleHandleW(L"CommunityShaders.dll") || !std::filesystem::exists("Data/Shaders/Features/LightLimitFix.ini")) return false;
			std::ifstream in("Data/SKSE/Plugins/CommunityShaders/SettingsUser.json");
			if (!in) return true;
			const auto j = nlohmann::json::parse(in, nullptr, false);
			if (j.is_discarded()) return true;
			if (const auto boot = j.find("Disable at Boot"); boot != j.end() && boot->is_object() && boot->value("LightLimitFix", false)) return false;
			return true;
		}

		bool vanillaLighting = false;   // set at data load: no Light Limit Fix, so only the hall's chandeliers burn

		// the ambient raised where lights are switched off, so the rooms stay as easy to see: higher by day, when the window
		// lights would have carried the daylight, than at night
		constexpr float kNightAmbient = 2.0f, kDayAmbient = 2.4f;
		constexpr float kDayFrom = 6.0f, kDayTo = 20.0f;   // game hours
		RE::Color Scaled(RE::Color a_c, float a_f)
		{
			const auto up = [a_f](std::uint8_t v) { return static_cast<std::uint8_t>(std::min(255.0f, std::round(v * a_f))); };
			return RE::Color(up(a_c.red), up(a_c.green), up(a_c.blue), a_c.alpha);
		}
		// what is raised: the ambient and directional ambient of the hall's own template, or of a cell's own lighting, each with
		// its values as loaded, so every change scales from them
		struct Ambient
		{
			RE::Color*                                ambient;
			RE::BGSDirectionalAmbientLightingColors* dalc;
			RE::Color                                 ambient0;
			RE::BGSDirectionalAmbientLightingColors  dalc0;
		};
		std::vector<Ambient> ambients;
		float                ambientNow = 0.0f;

		void ApplyAmbient(float a_f)
		{
			if (a_f == ambientNow) return;
			for (auto& a : ambients) {
				*a.ambient = Scaled(a.ambient0, a_f);
				*a.dalc = a.dalc0;
				for (auto* mm : { &a.dalc->directional.x, &a.dalc->directional.y, &a.dalc->directional.z }) {
					mm->max = Scaled(mm->max, a_f);
					mm->min = Scaled(mm->min, a_f);
				}
			}
			ambientNow = a_f;
			SKSE::log::info("GuildHall: no Light Limit Fix: the hall's ambient x{}", a_f);
		}

		float WantedAmbient()
		{
			const auto* cal = RE::Calendar::GetSingleton();
			const float h = cal ? cal->GetHour() : 12.0f;
			return h >= kDayFrom && h < kDayTo ? kDayAmbient : kNightAmbient;
		}
	}

	void TuneLighting()
	{
		if (!ScreenSpaceGIOn()) return;
		const auto handler = RE::TESDataHandler::GetSingleton();
		if (!handler) return;
		constexpr std::string_view hall = "AdventurersGuild - Guild Hall.esp";
		const auto ours = [&](const RE::TESForm* a_form) {
			const auto file = a_form ? a_form->GetFile(0) : nullptr;
			return file && file->GetFilename() == hall;
		};
		for (const auto t : handler->GetFormArray<RE::BGSLightingTemplate>()) {
			if (!ours(t)) continue;
			t->data.ambient = Grey(51, 51, 51);
			auto& d = t->directionalAmbientLightingColors.directional;
			d.x.max = d.x.min = d.y.max = d.y.min = Grey(23, 21, 19);
			d.z.max = Grey(47, 46, 45);
			d.z.min = Grey(51, 51, 51);
		}
		for (const auto i : handler->GetFormArray<RE::TESImageSpace>()) {
			if (ours(i)) i->data.hdr.eyeAdaptStrength = 0.4f;
		}
		SKSE::log::info("GuildHall: Community Shaders' screen-space GI is on: the hall's lighting set for it");
	}

	namespace
	{
		// the hall's cells by the plugin's own IDs (carried build to build by its ledger)
		constexpr RE::FormID kMainCell = 0x000908, kStrongroomCell = 0x000924, kBasementCell = 0x000D14;   // AGHall2InteriorCell, AGHall2LookoutCell, AGHall2BasementCell

		RE::TESObjectCELL* HallCell(RE::TESDataHandler* a_dh, RE::FormID a_id)
		{
			for (const auto name : kPlugins)
				if (a_dh->LookupModByName(name))
					if (auto* c = a_dh->LookupForm<RE::TESObjectCELL>(a_id, name)) return c;
			return nullptr;
		}

		// Lux, known by its records, not its file name: a list that keeps Lux's place in its load order with Lux switched off
		// carries a Lux.esp with no records (FUS's "DUMMY PLUGINS"), and that game has no Lux. One test for every Lux check.
		struct LuxForms
		{
			RE::BGSLightingTemplate* houseTemplate = nullptr;   // Lux_LTHouseBrighterLowSouth
			RE::TESImageSpace*       houseImageSpace = nullptr; // Lux_ISHouses
			explicit operator bool() const { return houseTemplate && houseImageSpace; }
		};

		LuxForms FindLux(RE::TESDataHandler* a_dh)
		{
			constexpr RE::FormID kLuxTemplate = 0x3D58D5, kLuxImageSpace = 0x0924B3;
			if (!a_dh || !a_dh->LookupModByName("Lux.esp")) return {};
			LuxForms lux{ a_dh->LookupForm<RE::BGSLightingTemplate>(kLuxTemplate, "Lux.esp"),
				a_dh->LookupForm<RE::TESImageSpace>(kLuxImageSpace, "Lux.esp") };
			if (!lux) {
				static bool warned = false;
				if (!warned)
					SKSE::log::warn("GuildHall: a Lux.esp is loaded without Lux's house template ({:06X}) or image space ({:06X}) (a placeholder, or a Lux whose records moved): the hall is lit as without Lux", kLuxTemplate, kLuxImageSpace);
				warned = true;
			}
			return lux;
		}
	}

	bool InHall(const RE::TESObjectREFR* a_ref)
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		auto* here = a_ref ? a_ref->GetParentCell() : nullptr;
		if (!dh || !here || !Loaded()) return false;
		for (const auto id : { kMainCell, kStrongroomCell, kBasementCell })
			if (HallCell(dh, id) == here) return true;
		return false;
	}

	bool PlayerInHall() { return InHall(RE::PlayerCharacter::GetSingleton()); }

	std::pair<int, int> PrepareUninstall()
	{
		int trials = 0, followers = 0;
		if (!Loaded()) return { 0, 0 };
		for (int r = 1; r <= 5; ++r)
			if (auto* q = TrialQuest(r); q && q->IsRunning() && CallTrial(q, "Cancel")) ++trials;
		// vanilla's follower: DialogueFollower (Skyrim.esm 0x0750BA), its Follower alias, DismissFollower(0, 0) as the hall folk's own line
		auto* dh = RE::TESDataHandler::GetSingleton();
		auto* quest = dh ? dh->LookupForm<RE::TESQuest>(0x0750BA, "Skyrim.esm") : nullptr;
		RE::Actor* follower = nullptr;
		if (quest)
			for (auto* alias : quest->aliases)
				if (alias && alias->aliasName == "Follower")
					if (auto* ra = skyrim_cast<RE::BGSRefAlias*>(alias))
						if (auto* ref = ra->GetReference()) follower = ref->As<RE::Actor>();
		const auto* base = follower ? follower->GetActorBase() : nullptr;
		const auto* file = base ? base->GetFile(0) : nullptr;
		const bool  ours = file && std::find(kPlugins.begin(), kPlugins.end(), std::string_view(file->GetFilename())) != kPlugins.end();
		if (ours) {
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			const auto handle = vm ? vm->GetObjectHandlePolicy()->GetHandleForObject(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), quest) : 0;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(static_cast<std::int32_t>(0), static_cast<std::int32_t>(0));
			if (vm && handle && vm->DispatchMethodCall(handle, "DialogueFollowerScript", "DismissFollower", args, cb)) ++followers;
			delete args;
			SKSE::log::info("GuildHall: Prepare to Uninstall dismisses {} ({:08X}){}", follower->GetDisplayFullName(), follower->GetFormID(), followers ? "" : " - not called");
		}
		SKSE::log::info("GuildHall: Prepare to Uninstall: {} trial(s) cancelled, {} follower(s) dismissed", trials, followers);
		return { trials, followers };
	}

	// Lux (in the DLL, as all of the mod's support for other mods is): with Lux
	// installed (FindLux), the hall's cells are lit Lux's way, as Lux's own patches light a house: Jorrvaskr's cell on Lux_LTHouseBrighterLowSouth
	// with Lux_ISHouses, every lighting value inherited. All three cells, the basement and strongroom too (the basement
	// had stayed on the hall's own template, a brighter cellar under a darker hall). Lux's Show Sky and sky region are
	// not copied. No plugin, master or load order; without Lux nothing changes.
	void ApplyLux()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		const auto lux = FindLux(dh);
		if (!lux) return;
		auto* tmpl = lux.houseTemplate;
		auto* isp = lux.houseImageSpace;
		int n = 0;
		for (const auto id : { kMainCell, kStrongroomCell, kBasementCell }) {
			auto* cell = HallCell(dh, id);
			if (!cell) continue;
			cell->GetRuntimeData().lightingTemplate = tmpl;
			if (auto* li = cell->GetLighting()) {
				li->lightingTemplateInheritanceFlags.reset();
				li->lightingTemplateInheritanceFlags.set(static_cast<RE::INTERIOR_DATA::Inherit>(0x7FF));
			}
			if (auto* x = cell->extraList.GetByType<RE::ExtraCellImageSpace>()) x->imageSpace = isp;
			++n;
		}
		SKSE::log::info("GuildHall: Lux loaded: {} of the hall's cells on Lux's house template and image space", n);
	}

	// Helios (through the DLL, as Lux): Helios makes an interior's ambient follow the outside weather
	// and hour by giving the cell Show Sky + Use Sky Lighting and a sky region of its own interior weathers (its Luma Utility files,
	// one per vanilla cell). The hall takes the region Helios gives the nearest vanilla houses: the installed site's (its layout,
	// from sites.json: Helios_WeatherPineForest at Riverwood, Helios_WeatherSnow at site B by Solitude). The two cells with
	// windows only (Helios is for interiors with windows; the basement keeps a steady cellar light).
	void ApplyHelios()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh || !dh->LookupModByName("Helios.esp")) return;
		constexpr RE::FormID kPineForest = 0x000E4F;   // Helios_WeatherPineForest: a layout from before 2026-11-17 names none
		const RE::FormID     site = Hall::HeliosRegion();
		auto* region = site ? RE::TESForm::LookupByID<RE::TESRegion>(site) : dh->LookupForm<RE::TESRegion>(kPineForest, "Helios.esp");
		if (!region) {
			SKSE::log::warn("GuildHall: Helios is loaded but the site's region ({:08X}) is not where it was: the hall's ambient stays fixed", site ? site : kPineForest);
			return;
		}
		int n = 0;
		for (const auto id : { kMainCell, kStrongroomCell }) {
			auto* cell = HallCell(dh, id);
			if (!cell) continue;
			cell->cellFlags.set(RE::TESObjectCELL::Flag::kShowSky, RE::TESObjectCELL::Flag::kUseSkyLighting);
			if (auto* x = cell->extraList.GetByType<RE::ExtraCellSkyRegion>()) x->skyRegion = region;
			else if (auto* nx = RE::BSExtraData::Create<RE::ExtraCellSkyRegion>()) { nx->skyRegion = region; cell->extraList.Add(nx); }
			++n;
		}
		SKSE::log::info("GuildHall: Helios loaded: {} of the hall's cells follow the sky ({})", n, region->GetFormEditorID());
	}

	namespace
	{
		std::unordered_set<RE::FormID> g_keptOut;   // the quests of the nodes KeepOutAmbientScenes conditioned (set at kDataLoaded only)
	}

	// Haem Projects Goblands (through the DLL, as Lux): its ambient scenes answer the Actor Dialogue event, and the node
	// most of them hang from asks nothing of the two people (only that the player has no Memory Stone). Its lines are for
	// goblin voices only, so with anyone else the scene has nothing to say and never ends, and while it holds the hall's
	// people they are no one's to talk to. Every quest node of Goblands' that starts Actor Dialogue quests gets six
	// conditions at the head of its list, as Goblands' own tribe nodes test the event's people: neither of the two (R1,
	// R2) in the hall's guild faction (the staff and residents), the visitors' faction or the Golden Hand's. At the head,
	// each joined to the next with AND, so whatever the node holds after them is read as before. Goblands is unchanged
	// for everyone else; without it nothing is done.
	void KeepOutAmbientScenes()
	{
		constexpr std::string_view kGoblands = "Haem Projects Goblands.esp";
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh || !dh->LookupModByName(kGoblands)) return;
		// AGHall2GuildFaction, AGHallVisitorFaction, AGHallGoldenHandFaction
		std::vector<RE::TESFaction*> factions;
		for (const RE::FormID id : { 0x000995u, 0x009E00u, 0x008F01u })
			if (auto* f = HallForm<RE::TESFaction>(id)) factions.push_back(f);
		if (factions.size() != 3) {
			SKSE::log::warn("GuildHall: Goblands is loaded but {} of the hall's three factions were found: its scenes are not kept from the hall's people", factions.size());
			return;
		}
		constexpr std::uint32_t kR1 = 0x3152, kR2 = 0x3252;   // the event's members, as a condition names them ('R1', 'R2')
		int nodes = 0;
		for (auto* node : dh->GetFormArray<RE::BGSStoryManagerQuestNode>()) {
			auto* file = node ? node->GetFile(0) : nullptr;
			if (!file || file->GetFilename() != kGoblands) continue;
			if (std::none_of(node->quests.begin(), node->quests.end(), [](RE::TESQuest* q) { return q && q->eventID == RE::QuestEvent::kActorDialogue; })) continue;
			for (auto* f : factions)
				for (const auto member : { kR2, kR1 }) {
					auto* c = new RE::TESConditionItem();
					c->data.functionData.function = RE::FUNCTION_DATA::FunctionID::kGetInFaction;
					c->data.functionData.params[0] = f;
					c->data.functionData.params[1] = nullptr;
					c->data.comparisonValue.f = 0.0f;
					c->data.flags.opCode = RE::CONDITION_ITEM_DATA::OpCode::kEqualTo;
					c->data.flags.isOR = false;
					c->data.object = RE::CONDITIONITEMOBJECT::kEventData;
					c->data.dataID = member;
					c->next = node->conditions.head;
					node->conditions.head = c;
				}
			for (auto* q : node->quests)
				if (q) g_keptOut.insert(q->GetFormID());
			++nodes;
		}
		SKSE::log::info("GuildHall: Goblands loaded: {} of its Actor Dialogue nodes ({} quests) take none of the hall's people", nodes, g_keptOut.size());
	}

	bool KeptOut(const RE::TESQuest* a_quest) { return a_quest && g_keptOut.contains(a_quest->GetFormID()); }

	// The basement's acoustic space is the hall plugin's own copy of vanilla's stone cellar space (IntRoomStoneMediumAcousticSpace)
	// with no sound region, so no weather mod's rain reaches the cellar. Its reverb and ambient loop are taken from vanilla's
	// space as the load order leaves it, so a reverb mod's cellar sound (Reverb Interior Sounds Expansion) applies here too.
	void BasementAcoustics()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		auto* cell = dh ? HallCell(dh, kBasementCell) : nullptr;
		auto* stone = dh ? dh->LookupForm<RE::BGSAcousticSpace>(0x0C5B6D, "Skyrim.esm") : nullptr;
		if (!cell || !stone) return;
		auto* x = cell->extraList.GetByType<RE::ExtraCellAcousticSpace>();
		auto* ours = x ? x->space : nullptr;
		if (!ours || ours == stone) {
			SKSE::log::warn("GuildHall: the basement has no acoustic space of its own ({:08X}): its sound stays as the plugin set it", ours ? ours->GetFormID() : 0);
			return;
		}
		ours->reverbType = stone->reverbType;
		ours->loopingSound = stone->loopingSound;
		ours->soundRegion = nullptr;
		SKSE::log::info("GuildHall: the basement's acoustic space takes vanilla's stone cellar reverb ({:08X}), no sound region", stone->reverbType ? stone->reverbType->GetFormID() : 0);
	}

	namespace
	{
		// each cell's switch for the lights that burn only with Light Limit Fix (the hall build's AGHall2VanillaLights* X markers, the
		// enable parent of those lights)
		constexpr std::array<RE::FormID, 3> kVanillaSwitches{ 0x007F26, 0x007F27, 0x007F28 };   // interior, basement, lookout
	}

	void VanillaLighting()
	{
		vanillaLighting = !LightLimitFixOn();
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh || !Loaded()) return;
		if (!vanillaLighting) {
			SKSE::log::info("GuildHall: Light Limit Fix found: every hall light burns");
			return;
		}
		// the ambient raised on the hall's own template, which only its cells use, or, where a cell is on another's (Lux's house
		// template, shared with every house), on that cell's own lighting, the template's values copied to it first
		std::vector<RE::BGSLightingTemplate*> seen;
		int cells = 0;
		for (const auto id : { kMainCell, kStrongroomCell, kBasementCell }) {
			auto* cell = HallCell(dh, id);
			auto* li = cell ? cell->GetLighting() : nullptr;
			if (!li) continue;
			auto* t = cell->GetRuntimeData().lightingTemplate;
			const bool inherits = t && li->lightingTemplateInheritanceFlags.all(RE::INTERIOR_DATA::Inherit::kAmbientColor);
			if (inherits && t->GetFile(0) && std::find(kPlugins.begin(), kPlugins.end(), std::string_view(t->GetFile(0)->GetFilename())) != kPlugins.end()) {
				if (std::find(seen.begin(), seen.end(), t) == seen.end()) {
					ambients.push_back({ &t->data.ambient, &t->directionalAmbientLightingColors, t->data.ambient, t->directionalAmbientLightingColors });
					seen.push_back(t);
				}
			} else {
				if (inherits) {
					li->ambient = t->data.ambient;
					li->directionalAmbientLightingColors = t->directionalAmbientLightingColors;
					li->lightingTemplateInheritanceFlags.reset(RE::INTERIOR_DATA::Inherit::kAmbientColor);
				}
				ambients.push_back({ &li->ambient, &li->directionalAmbientLightingColors, li->ambient, li->directionalAmbientLightingColors });
			}
			++cells;
		}
		ApplyAmbient(kNightAmbient);
		SKSE::log::info("GuildHall: no Light Limit Fix: only the hall's chandeliers burn; ambient x{} by day ({}:00-{}:00), x{} at night, in {} cells",
			kDayAmbient, static_cast<int>(kDayFrom), static_cast<int>(kDayTo), kNightAmbient, cells);
		// day or night, followed while the game runs: checked every few seconds on the game's own thread
		std::thread([] {
			for (;;) {
				std::this_thread::sleep_for(std::chrono::seconds(5));
				SKSE::GetTaskInterface()->AddTask([] {
					if (RE::PlayerCharacter::GetSingleton() && RE::PlayerCharacter::GetSingleton()->Is3DLoaded()) ApplyAmbient(WantedAmbient());
				});
			}
		}).detach();
	}

	void SwitchVanillaLights()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh || !Loaded()) return;
		int found = 0, changed = 0;
		for (const auto id : kVanillaSwitches)
			for (const auto name : kPlugins)
				if (auto* r = dh->LookupForm<RE::TESObjectREFR>(id, name)) {
					++found;
					if (vanillaLighting && !r->IsDisabled()) r->Disable(), ++changed;
					else if (!vanillaLighting && r->IsDisabled()) r->Enable(false), ++changed;
				}
		if (found != static_cast<int>(kVanillaSwitches.size()))
			SKSE::log::warn("GuildHall: {} of the hall's {} light switches found", found, kVanillaSwitches.size());
		if (changed) SKSE::log::info("GuildHall: the lights that need Light Limit Fix switched {}", vanillaLighting ? "off" : "on");
		if (vanillaLighting) ApplyAmbient(WantedAmbient());
	}

	// The windows' glow cards (vanilla's FXGlowFillRoundBrt, on the window fills' light region) have a switch in each windowed cell,
	// their enable parent (the hall build's AGHall2WindowGlow* X markers). Lux turns vanilla's own glow-fill cards off (initially
	// disabled, opposite to the player), so with Lux installed (FindLux) the hall's go off too and its windows look as Lux's houses do.
	void SwitchWindowGlow()
	{
		constexpr std::array<RE::FormID, 2> kGlowSwitches{ 0x007F32, 0x007F33 };   // interior, lookout
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh || !Loaded()) return;
		const bool lux = static_cast<bool>(FindLux(dh));
		int found = 0, changed = 0;
		for (const auto id : kGlowSwitches)
			for (const auto name : kPlugins)
				if (auto* r = dh->LookupForm<RE::TESObjectREFR>(id, name)) {
					++found;
					if (lux && !r->IsDisabled()) r->Disable(), ++changed;
					else if (!lux && r->IsDisabled()) r->Enable(false), ++changed;
				}
		if (found != static_cast<int>(kGlowSwitches.size()))
			SKSE::log::warn("GuildHall: {} of the hall's {} window glow switches found", found, kGlowSwitches.size());
		if (changed) SKSE::log::info("GuildHall: Lux {}: the windows' glow cards switched {}", lux ? "loaded" : "not loaded", lux ? "off" : "on");
	}

	// Which vanilla lists each of the hall folk's voices joins (the followers Ghrulek, Ylva and
	// Zhasim; the marriageable Margot, Nessa, Brynja and Ylva; Nessa a follower for her own quest). Vanilla's marriage and
	// combat lines test GetIsVoiceType against these lists, so a custom voice is in none of them until added: the lists
	// are the ones the vanilla lines recorded in these voices were picked by (plans/vanilla-follower-marriage-lines.md).
	// NOT the Orc/Rough/Neutral follower lists (2026-11-08): the followers' follower dialogue is the hall's own quest
	// (npcgen AGHallFollowerQuest), as Sofia's, Inigo's and Lucien's are, and those lists would show vanilla's same choices
	// beside ours wherever no dialogue mod ties them to exact voices. VoicesFollowerAll gates no vanilla line and stays.
	// Each NPC by its fixed actor base ID in the hall's plugin; its voice is read from the record, so the list gets the voice
	// the NPC really has, and nothing while that is still a vanilla one.
	void JoinVoiceLists()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh || !Loaded()) return;
		struct List { RE::FormID id; std::string_view file; };
		constexpr List FollowerAll{ 0x0C78E7, "Skyrim.esm" }, Favor{ 0x03B98A, "Skyrim.esm" }, Combatant{ 0x06D062, "Skyrim.esm" },
			MarriageNeutral{ 0x0CCD78, "Skyrim.esm" }, MarriageRough{ 0x0CCE4D, "Skyrim.esm" }, MarriageArrogant{ 0x0CCE3F, "Skyrim.esm" },
			MarriageAll{ 0x047A00, "Skyrim.esm" }, AdoptNeutral{ 0x004D8C, "HearthFires.esm" }, AdoptRough{ 0x017FDE, "HearthFires.esm" },
			AdoptArrogant{ 0x004D8B, "HearthFires.esm" }, AdoptAll{ 0x004D8A, "HearthFires.esm" };
		struct Who { const char* name; RE::FormID npc; std::vector<List> lists; };
		const std::array<Who, 6> folk{ {
			{ "Ghrulek", 0x803A, { FollowerAll, Favor, Combatant } },
			{ "Ylva", 0x803C, { FollowerAll, Favor, Combatant, MarriageRough, MarriageAll, AdoptRough, AdoptAll } },
			{ "Zhasim", 0x803E, { FollowerAll, Favor, Combatant } },
			{ "Margot", 0x8000, { MarriageNeutral, MarriageAll, AdoptNeutral, AdoptAll } },
			{ "Nessa", 0x800E, { MarriageNeutral, MarriageAll, AdoptNeutral, AdoptAll, FollowerAll, Favor, Combatant } },
			{ "Brynja", 0x8038, { MarriageArrogant, MarriageAll, AdoptArrogant, AdoptAll } },
		} };
		const auto ours = [](const RE::TESForm* a_form) {
			const auto* file = a_form ? a_form->GetFile(0) : nullptr;
			if (!file) return false;
			for (auto p : kPlugins)
				if (file->GetFilename() == p) return true;
			return false;
		};
		int joined = 0;
		for (const auto& w : folk) {
			auto* npc = HallForm<RE::TESNPC>(w.npc);
			auto* vt = npc ? npc->voiceType : nullptr;
			if (!vt || !ours(vt)) {
				SKSE::log::info("GuildHall: {} has no voice of the hall's own yet: vanilla's voice lists left as they are", w.name);
				continue;
			}
			for (const auto& l : w.lists) {
				auto* list = dh->LookupForm<RE::BGSListForm>(l.id, l.file);
				if (!list) {
					SKSE::log::warn("GuildHall: voice list {:06X} in {} not found: {} not joined to it", l.id, l.file, w.name);
					continue;
				}
				// into the list's own forms, as if a plugin listed the voice: NOT AddForm, whose script-added part a save
				// replaces with its own on load wherever the save has a change record for the list (measured on a test save,
				// 2026-11-07: VoicesFollowerAll has one, so Ylva's voice vanished from it and the followers lost "Follow me";
				// VoicesFollowerRough has none and kept it)
				if (!list->HasForm(vt)) { list->forms.push_back(vt); ++joined; }
			}
		}
		SKSE::log::info("GuildHall: the hall folk's voices joined to {} of vanilla's voice lists", joined);
	}

	// ---- the hall folk's clothes in a save from before their outfits last changed ----
	// When the hall gives one of its people another outfit (another record, or other pieces in theirs), a save made before
	// it does not dress them in it: on a test install, 2026-12-24, after the hall folk each got an outfit record of their own
	// (58287f5), Ylva carried four sets of hers and wore none, Old Henriette two of hers and wore none, and Marius, Willem and
	// Merila still wore their old outfits' pieces. The cure is vanilla's Papyrus SetOutfit, which takes an outfit's pieces
	// away and puts the new outfit's on, but it does nothing when the outfit is the one the NPC already has (CommonLib's
	// Actor::SetDefaultOutfit returns at once), so each is put in AG's bare outfit and straight back in their own: every copy
	// of their outfit's pieces goes, one set comes back worn (tested in game, Ylva and Henriette, 2026-12-24).
	// Only an NPC the change left that way is touched: one who still has their own outfit and carries pieces the engine
	// marked with an outfit that is neither it nor their sleep outfit (the outfit the hall gave them before). Those pieces
	// are taken away; what the player or another mod gave them carries no such mark and stays. They are then put back in
	// their own outfit only if nothing unmarked is worn where it goes: one the player or another mod dressed (SeverActions'
	// outfits are unmarked pieces, and it clears the marks of the pieces it keeps) keeps those clothes on. Looked at once
	// per save for each outfit change (kFolkOutfits), each NPC as the save loads, wherever they are (one the hall's plugin
	// does not place: when first loaded), and never again, needed or not. A follower is left as they are and counted done.
	namespace
	{
		constexpr int        kFolkOutfits = 1;         // raise when npcgen changes a hall NPC's outfit
		constexpr RE::FormID kBareOutfit = 0xA30F;     // AG's empty outfit (npcgen; Recruit.cpp gives it to recruits)
		constexpr RE::FormID kOwnOutfitsFirst = 0x9FA0, kOwnOutfitsLast = 0x9FAF;  // the hall folk's own outfits (npcgen)
		constexpr RE::FormID kGuildMasterOutfit = 0x8024;                         // Willem's

		std::mutex          g_folkLock;
		std::set<RE::FormID> g_folkDone;   // actor bases (the hall plugin's local IDs) dressed for kFolkOutfits in this save

		// a_npc's outfit when it is one of the hall folk's own, else nullptr
		RE::BGSOutfit* OwnOutfit(RE::TESNPC* a_npc)
		{
			auto* own = a_npc ? a_npc->defaultOutfit : nullptr;
			if (!own) return nullptr;
			const auto o = own->GetLocalFormID();
			if (!((o >= kOwnOutfitsFirst && o <= kOwnOutfitsLast) || o == kGuildMasterOutfit) || HallForm<RE::BGSOutfit>(o) != own) return nullptr;
			return own;
		}

		// a_actor's own outfit when they are one of the hall folk (a_local: their actor base's ID in the hall's plugin)
		RE::BGSOutfit* FolkOutfit(RE::Actor* a_actor, RE::FormID& a_local)
		{
			auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
			if (!npc) return nullptr;
			a_local = npc->GetLocalFormID();
			return HallForm<RE::TESNPC>(a_local) == npc ? OwnOutfit(npc) : nullptr;
		}

		void DressFolk(RE::Actor* a_actor)
		{
			RE::FormID local = 0;
			auto* own = FolkOutfit(a_actor, local);
			if (!own || a_actor->IsDead() || a_actor->IsDisabled()) return;
			{
				std::lock_guard l(g_folkLock);
				if (!g_folkDone.insert(local).second) return;
			}
			const auto name = a_actor->GetDisplayFullName();
			if (a_actor->IsPlayerTeammate()) {
				SKSE::log::info("GuildHall: {} follows the player: their clothes left as they are (outfit {:X})", name ? name : "?", own->GetFormID());
				return;
			}
			auto* bare = HallForm<RE::BGSOutfit>(kBareOutfit);
			if (!bare) return;
			auto* npc = a_actor->GetActorBase();
			const auto ownID = own->GetFormID();
			const auto sleepID = npc && npc->sleepOutfit ? npc->sleepOutfit->GetFormID() : 0;
			std::uint32_t ownSlots = 0;   // where their outfit's pieces go
			for (auto* f : own->outfitItems)
				if (auto* arm = f ? f->As<RE::TESObjectARMO>() : nullptr) ownSlots |= arm->GetSlotMask().underlying();
			// what the outfit change left: pieces the engine marked with an outfit that is neither their outfit nor their sleep
			// outfit (the outfit the hall gave them before), collected first and removed after; and where they wear something
			// with no outfit mark, which the player or another mod put on them (SeverActions' outfits are such pieces)
			std::vector<std::pair<RE::TESBoundObject*, RE::ExtraDataList*>> old;
			std::uint32_t othersWorn = 0;
			if (auto* inv = a_actor->GetInventoryChanges(); inv && inv->entryList)
				for (auto* e : *inv->entryList) {
					if (!e || !e->object || !e->extraLists) continue;
					for (auto* xl : *e->extraLists) {
						if (!xl) continue;
						if (auto* mark = xl->GetByType<RE::ExtraOutfitItem>()) {
							if (mark->id != ownID && mark->id != sleepID) old.emplace_back(e->object, xl);
						} else if (xl->HasType<RE::ExtraWorn>() || xl->HasType<RE::ExtraWornLeft>()) {
							if (auto* arm = e->object->As<RE::TESObjectARMO>()) othersWorn |= arm->GetSlotMask().underlying();
						}
					}
				}
			// nothing the outfit change left: the save is from after it, or they were dressed since; nothing done
			if (old.empty()) return;
			int removed = 0;
			for (auto& [obj, xl] : old) {
				const auto n = std::max<std::int32_t>(1, xl->GetCount());
				a_actor->RemoveItem(obj, n, RE::ITEM_REMOVE_REASON::kRemove, xl, nullptr);
				removed += n;
			}
			if (othersWorn & ownSlots) {   // dressed by the player or another mod where their outfit goes: that stays on
				SKSE::log::info("GuildHall: {}: {} piece(s) of an old outfit taken away; they wear clothes not of their outfit {:X} "
								"(the player's or another mod's): left on", name ? name : "?", removed, ownID);
				return;
			}
			a_actor->SetDefaultOutfit(bare, false);
			a_actor->SetDefaultOutfit(own, a_actor->Is3DLoaded());
			SKSE::log::info("GuildHall: {} dressed in their outfit {:X} again ({} piece(s) of an old outfit taken away)", name ? name : "?", ownID, removed);
		}

		class FolkLoadSink : public RE::BSTEventSink<RE::TESObjectLoadedEvent>
		{
		public:
			static FolkLoadSink* Get()
			{
				static FolkLoadSink s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_e, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
			{
				if (!a_e || !a_e->loaded) return RE::BSEventNotifyControl::kContinue;
				RE::FormID local = 0;
				if (!FolkOutfit(RE::TESForm::LookupByID<RE::Actor>(a_e->formID), local)) return RE::BSEventNotifyControl::kContinue;
				const auto id = a_e->formID;
				SKSE::GetTaskInterface()->AddTask([id] {   // (inventory and outfit changes from inside the load event: deferred)
					DressFolk(RE::TESForm::LookupByID<RE::Actor>(id));
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void InstallFolkOutfits()
	{
		if (!Loaded()) return;
		if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) events->AddEventSink<RE::TESObjectLoadedEvent>(FolkLoadSink::Get());
	}

	void FolkOutfitsLoaded(bool a_newGame)
	{
		if (!Loaded()) return;
		if (a_newGame) {   // a new game's hall folk are dressed by the engine from their records: all done
			std::lock_guard l(g_folkLock);
			for (RE::FormID id = 0x8000; id < 0xB000; ++id)
				if (auto* npc = HallForm<RE::TESNPC>(id); npc && OwnOutfit(npc)) g_folkDone.insert(id);
			return;
		}
		// every one of the hall's people wherever they are, loaded or not: on a test install, 2026-12-25, Old Henriette slept in the
		// basement (a cell of its own) as the save loaded, so she was not among those loaded around the player, and walking up
		// into the main hall later sent no load event that dressed her; then those loaded with the save that are no reference
		// of the hall's plugin
		SKSE::GetTaskInterface()->AddTask([] {
			for (RE::FormID id = 0x8000; id < 0xB000; ++id)
				if (auto* a = HallForm<RE::Actor>(id)) DressFolk(a);
			if (auto* pl = RE::ProcessLists::GetSingleton())
				pl->ForEachHighActor([](RE::Actor* a) { DressFolk(a); return RE::BSContainer::ForEachResult::kContinue; });
		});
	}

	nlohmann::json SaveFolkOutfits()
	{
		std::lock_guard l(g_folkLock);
		return { { "v", kFolkOutfits }, { "done", std::vector<RE::FormID>(g_folkDone.begin(), g_folkDone.end()) } };
	}

	void LoadFolkOutfits(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_folkLock);
		g_folkDone.clear();
		if (a_j.is_object() && a_j.value("v", 0) == kFolkOutfits)
			for (auto id : a_j.value("done", std::vector<RE::FormID>{})) g_folkDone.insert(id);
	}

	void RevertFolkOutfits()
	{
		std::lock_guard l(g_folkLock);
		g_folkDone.clear();
	}

	namespace
	{
		// SeatBeat: one seated with their reference more than kSeatUp above or below their seat's floor, or more than
		// kSeatAside from every one of its markers' floor points, is off it. Measured in game (2026-12-09, 2026-12-24): one
		// seated in view stands on the floor within 10 of a marker point (a bench 9.6 in toward the table, a stool 4.5, a
		// counter leaner 0 to 5); those off it stood 26 to 31 up and 16 to 25 aside (Willem and Caralion on a long table's top,
		// Margot over the guild counter). Off on kSeatLooks beats running before anything is done, so one still sitting down
		// is never taken; kSeatTries goes at each person a session, then they are left and the log says so once
		constexpr float kSeatUp = 10.0f, kSeatAside = 20.0f;
		constexpr int   kSeatLooks = 2, kSeatTries = 3;
		struct SeatWatch
		{
			int  looks = 0;          // beats running seen off their seat
			int  tries = 0;          // times got up this session
			bool released = false;   // got up on the last beat: their package is evaluated on this one
		};
		std::map<RE::FormID, SeatWatch> g_seatWatch;   // (the main thread's only)

		struct SeatOff { float up, aside; RE::NiPoint3 spot; };

		// where a_actor's reference stands against a_seat: up or down from the seat's floor (its reference) and aside from the
		// nearest of its markers' floor points (the seat's model's BSFurnitureMarkerNode), with that point; none without the
		// seat's 3D or markers
		std::optional<SeatOff> OffSeat(RE::Actor* a_actor, RE::TESObjectREFR* a_seat)
		{
			auto* root = a_seat->Get3D();
			auto* node = root ? RE::BSFurnitureMarkerNode::FindBSFurnitureMarkerNode(root) : nullptr;
			if (!node || node->markers.empty()) return std::nullopt;
			const auto  p = a_actor->GetPosition();
			const auto  s = a_seat->GetPosition();
			const float rz = a_seat->GetAngleZ(), sc = a_seat->GetScale(), c = std::cos(rz), n = std::sin(rz);
			SeatOff off{ std::abs(p.z - s.z), std::numeric_limits<float>::max(), s };
			for (const auto& m : node->markers) {
				const RE::NiPoint3 at(s.x + sc * (m.offset.x * c + m.offset.y * n), s.y + sc * (-m.offset.x * n + m.offset.y * c), s.z);
				if (const float d = std::hypot(p.x - at.x, p.y - at.y); d < off.aside) off.aside = d, off.spot = at;
			}
			return off;
		}
	}

	void SeatBeat()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* lists = RE::ProcessLists::GetSingleton();
		if (!pc || !lists || !PlayerInHall()) return;
		RE::Actor* talking = nullptr;
		if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))
			if (auto* mtm = RE::MenuTopicManager::GetSingleton())
				if (auto sp = mtm->speaker.get()) talking = sp->As<RE::Actor>();
		std::set<RE::FormID> seen;
		for (auto& h : lists->highActorHandles) {
			auto a = h.get();
			if (!a || a->IsPlayerRef() || a->IsDead() || a->IsDisabled() || !a->Is3DLoaded() || a->IsInCombat() || a.get() == talking || !InHall(a.get())) continue;
			const auto  id = a->GetFormID();
			auto        it = g_seatWatch.find(id);
			const auto* st = a->AsActorState();
			const auto  state = st ? st->GetSitSleepState() : RE::SIT_SLEEP_STATE::kNormal;
			// got up on the last beat: their package seats them again, with the hall loaded (the way everyone who sits in view
			// sits right)
			if (it != g_seatWatch.end() && it->second.released) {
				seen.insert(id);
				it->second.released = false;
				it->second.looks = 0;
				if (state == RE::SIT_SLEEP_STATE::kNormal) a->EvaluatePackage(true, false);
				continue;
			}
			if (state != RE::SIT_SLEEP_STATE::kIsSitting) continue;
			auto  seatRef = a->GetOccupiedFurniture().get();
			auto* seat = seatRef.get();
			auto* base = seat ? seat->GetBaseObject() : nullptr;
			if (!base || !base->Is(RE::FormType::Furniture) || !InHall(seat)) continue;
			const auto off = OffSeat(a.get(), seat);
			if (!off || (off->up <= kSeatUp && off->aside <= kSeatAside)) continue;
			seen.insert(id);
			auto& w = g_seatWatch[id];
			if (w.tries >= kSeatTries || ++w.looks < kSeatLooks) continue;
			// out of the seat, on the floor at its nearest marker's point (not dropped from where they hung), and their
			// package evaluated on the next beat
			++w.tries;
			w.released = true;
			a->StopInteractingQuick(true);
			a->SetPosition(RE::NiPoint3(off->spot.x, off->spot.y, off->spot.z + 10.0f), true);
			SKSE::log::info("GuildHall: {} ({:08X}) sat in {:08X} with their reference {:.0f} off its floor and {:.0f} from its nearest marker: got up on that marker's spot to sit again (try {} of {})",
				a->GetName(), id, seat->GetFormID(), off->up, off->aside, w.tries, kSeatTries);
			if (w.tries == kSeatTries)
				SKSE::log::warn("GuildHall: {} ({:08X}): the last try at their seat this session; if they are off it again they are left there", a->GetName(), id);
		}
		// one back on their seat (or up and about) starts counting again; their tries stay for the session
		for (auto& [id, w] : g_seatWatch)
			if (!seen.contains(id)) w.looks = 0, w.released = false;
	}
}
