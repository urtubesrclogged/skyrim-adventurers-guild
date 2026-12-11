// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#include "StaffLines.h"

#include "Visitors.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <format>
#include <mutex>
#include <random>
#include <string_view>
#include <vector>

namespace AG::StaffLines
{
	namespace
	{
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		constexpr RE::FormID       kMainCell = 0x000908;
		constexpr RE::FormID       kWoodenBarStool = 0x074EC6;   // Skyrim.esm: the bar's four stools, used nowhere else in the hall

		// npcgen's BuildPatrons, a set each: the speaker's placed ref, the set's event keyword (the record after its last
		// line), and the visitor's steps (Visitors.cpp: 4 the counter facing the day clerk, 5 the evening clerk, 6 the meal,
		// 7 the tavern). The lines check the speaker's shift and the visitor's step again; this only picks who to ask about.
		struct Set
		{
			std::string_view name;
			RE::FormID       speaker;
			RE::FormID       keyword;
			int              stepLo, stepHi;
			bool             stool;   // the visitor must be sitting on a bar stool
		};
		constexpr std::array<Set, 4> kSets{ {
			{ "Brynja's customers", 0x008039, 0x009EA2, 6, 7, false },
			{ "Cassius's bar", 0x008035, 0x009ED2, 6, 7, true },
			{ "Margot's counter", 0x008001, 0x009F0E, 4, 4, false },
			{ "Nessa's counter", 0x00800F, 0x009F2E, 5, 5, false },
		} };

		constexpr float kHear = 1500.0f;   // the player within this of the speaker, so a line is said where it can be heard
		constexpr float kNear = 800.0f;    // the visitor within this of the speaker (the tavern step's spot is 450 across)
		// seconds: from one line started to the next try, and after a try the Story Manager refused (every line of the set
		// resting, or the speaker off shift), to the next
		constexpr double kGapLo = 30.0, kGapHi = 60.0, kRetry = 10.0;

		using Clock = std::chrono::steady_clock;

		std::mutex      g_lock;
		Clock::time_point g_next{};
		bool            g_waiting = false;            // a send's answer not back yet
		Clock::time_point g_sentAt{};                 // when it went (an answer lost to a load is given up after kLost)
		constexpr double kLost = 30.0;
		std::array<int, kSets.size()>  g_started{};   // lines started this session, per set (DebugNow)
		std::array<bool, kSets.size()> g_refusedLogged{};
		bool            g_failLogged = false;         // a send that could not be made, logged once
		std::string     g_last = "none yet";
		std::mt19937    g_rng{ std::random_device{}() };

		template <class T>
		T* Hall(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kPlugin) ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
		}

		// why a_actor can't take part in a line now ("" when they can)
		std::string NotFree(RE::Actor* a_actor)
		{
			if (!a_actor) return "not found";
			if (a_actor->IsDead()) return "dead";
			if (a_actor->IsDisabled() || !a_actor->Is3DLoaded()) return "not drawn";
			if (a_actor->IsInCombat()) return "in a fight";
			if (a_actor->IsPlayerTeammate()) return "with the player";
			if (auto* s = a_actor->GetCurrentScene()) {
				auto* q = s->parentQuest;
				return std::format("in the scene {:08X} (quest {} {:08X})", s->GetFormID(), q && q->GetFormEditorID() ? q->GetFormEditorID() : "", q ? q->GetFormID() : 0);
			}
			// (the last speaker stays set after the talk has ended: asked only while the Dialogue Menu is open)
			if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME))
				if (auto* topics = RE::MenuTopicManager::GetSingleton()) {
				const auto h = a_actor->GetHandle();
				if (topics->speaker == h || topics->lastSpeaker == h) return "talking with the player";
			}
			return "";
		}

		bool OnStool(RE::Actor* a_actor)
		{
			auto seat = a_actor->GetOccupiedFurniture().get();
			auto* base = seat ? seat->GetBaseObject() : nullptr;
			return base && base->GetFormID() == kWoodenBarStool;
		}

		struct Pair
		{
			std::size_t set;
			RE::Actor*  speaker;
			RE::Actor*  visitor;
		};

		// every set's speaker who is free and near the player, with each free visitor near them at the set's step; a_why
		// (when given) gets a line per set on what stands in the way
		std::vector<Pair> Pairs(std::string* a_why)
		{
			std::vector<Pair> out;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* cell = Hall<RE::TESObjectCELL>(kMainCell);
			if (!pc || !cell || pc->GetParentCell() != cell) {
				if (a_why) *a_why += cell ? "the player is not in the hall's main cell\n" : "the hall's plugin is not loaded\n";
				return out;
			}
			const auto visitors = Visitors::InHall();
			for (std::size_t i = 0; i < kSets.size(); ++i) {
				const auto& s = kSets[i];
				auto*       sp = Hall<RE::Actor>(s.speaker);
				std::string why = NotFree(sp);
				if (why.empty() && sp->GetParentCell() != cell) why = "not in the hall's main cell";
				if (why.empty() && sp->GetPosition().GetDistance(pc->GetPosition()) > kHear) why = std::format("{:.0f} units from the player", sp->GetPosition().GetDistance(pc->GetPosition()));
				int nearby = 0, ready = 0;
				if (why.empty())
					for (auto& [v, step] : visitors) {
						if (step < s.stepLo || step > s.stepHi || v->GetParentCell() != cell) continue;
						if (v->GetPosition().GetDistance(sp->GetPosition()) > kNear) continue;
						++nearby;
						if (!NotFree(v).empty() || (s.stool && !OnStool(v))) continue;
						++ready;
						out.push_back({ i, sp, v });
					}
				if (a_why) {
					if (!why.empty()) *a_why += std::format("{}: {} {}\n", s.name, sp ? sp->GetDisplayFullName() : "the speaker", why);
					else *a_why += std::format("{}: {} free; {} visitor(s) at step {}-{} near, {} free{}\n", s.name, sp->GetDisplayFullName(), nearby, s.stepLo, s.stepHi, ready, s.stool ? " and on a bar stool" : "");
				}
			}
			return out;
		}

		double Between(double a_lo, double a_hi) { return std::uniform_real_distribution<double>(a_lo, a_hi)(g_rng); }
		Clock::duration Seconds(double a_s) { return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(a_s)); }

		class Answered : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			Answered(std::size_t a_set, std::string a_who) : _set(a_set), _who(std::move(a_who)) {}
			void operator()(RE::BSScript::Variable a_result) override
			{
				const bool started = a_result.IsBool() && a_result.GetBool();
				std::lock_guard l(g_lock);
				g_waiting = false;
				const auto& s = kSets[_set];
				if (started) {
					if (g_started[_set]++ == 0) SKSE::log::info("StaffLines: {}: the first line started ({})", s.name, _who);
					g_refusedLogged[_set] = false;
					g_next = Clock::now() + Seconds(Between(kGapLo, kGapHi));
					g_last = std::format("{}: started ({})", s.name, _who);
				} else {
					// every line of the set resting, the speaker off shift, or the visitor gone from the step since
					if (!g_refusedLogged[_set]) SKSE::log::info("StaffLines: {}: the Story Manager started no line ({}); quiet until one starts", s.name, _who);
					g_refusedLogged[_set] = true;
					g_next = Clock::now() + Seconds(kRetry);
					g_last = std::format("{}: no line started ({})", s.name, _who);
				}
			}
			bool CanSave() const override { return false; }
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::size_t _set;
			std::string _who;
		};

		// one pair, picked at random: the set's keyword sent with the speaker and the visitor. Called with g_waiting set and
		// g_lock NOT held (the answer comes back on a Papyrus thread, which takes the lock)
		std::string Send(const std::vector<Pair>& a_pairs, std::size_t a_pick)
		{
			const auto& p = a_pairs[a_pick];
			const auto& s = kSets[p.set];
			auto*       vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto*       kw = Hall<RE::BGSKeyword>(s.keyword);
			const auto  who = std::format("{} to {} {:08X}", p.speaker->GetDisplayFullName(), p.visitor->GetDisplayFullName(), p.visitor->GetFormID());
			bool        ok = false;
			if (vm && kw) {
				// the keyword's script object: a keyword has no script of its own attached, so none is bound to it until one is
				// made and bound here, as the VM does for a form passed to Papyrus (a call by handle and class alone finds none)
				const auto handle = vm->GetObjectHandlePolicy()->GetHandleForObject(static_cast<RE::VMTypeID>(RE::BGSKeyword::FORMTYPE), kw);
				RE::BSTSmartPointer<RE::BSScript::Object> obj;
				if (handle && !vm->FindBoundObject(handle, "Keyword", obj) && vm->CreateObject("Keyword", obj) && obj)
					vm->GetObjectBindPolicy()->BindObject(obj, handle);
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb(new Answered(p.set, who));
				auto* args = RE::MakeFunctionArguments(static_cast<RE::BGSLocation*>(nullptr), static_cast<RE::TESObjectREFR*>(p.speaker),
					static_cast<RE::TESObjectREFR*>(p.visitor), static_cast<std::int32_t>(0), static_cast<std::int32_t>(0));
				ok = obj && vm->DispatchMethodCall(obj, "SendStoryEventAndWait", args, cb);
				delete args;
			}
			if (ok) return std::format("{}: asked ({})", s.name, who);
			const auto why = kw ? std::format("{}: the call was not made ({})", s.name, who) : std::format("{}: no event keyword {:06X} in the hall's plugin", s.name, s.keyword);
			std::lock_guard l(g_lock);
			if (!g_failLogged) SKSE::log::warn("StaffLines: {}", why);   // once a session: every later try would fail the same way
			g_failLogged = true;
			g_waiting = false;
			g_next = Clock::now() + Seconds(Between(kGapLo, kGapHi));
			g_last = why;
			return why;
		}

		// the pairs free now, and one of them claimed for a send (g_waiting set); none claimed while a send is out or not due
		std::pair<std::vector<Pair>, std::size_t> Claim(bool a_due, std::string* a_why)
		{
			std::lock_guard l(g_lock);
			auto pairs = Pairs(a_why);
			if (g_waiting || pairs.empty() || (a_due && Clock::now() < g_next)) return { std::move(pairs), SIZE_MAX };
			g_waiting = true;
			g_sentAt = Clock::now();
			const auto pick = std::uniform_int_distribution<std::size_t>(0, pairs.size() - 1)(g_rng);
			return { std::move(pairs), pick };
		}
	}

	void Tick()
	{
		if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return;
		{
			std::lock_guard l(g_lock);
			if (g_waiting && Clock::now() - g_sentAt > Seconds(kLost)) g_waiting = false;
			if (g_waiting || Clock::now() < g_next) return;   // (cheap: nothing looked at between tries)
		}
		auto [pairs, pick] = Claim(true, nullptr);
		if (pick != SIZE_MAX) Send(pairs, pick);   // (none free: the next beat looks again)
	}

	std::string DebugNow()
	{
		std::string out;
		auto [pairs, pick] = Claim(false, &out);
		{
			std::lock_guard l(g_lock);
			const double wait = std::chrono::duration<double>(g_next - Clock::now()).count();
			out += std::format("next try {}; lines started this session:", wait > 0 ? std::format("in {:.0f} s", wait) : std::string("on the next beat"));
			for (std::size_t i = 0; i < kSets.size(); ++i) out += std::format(" {} {}", kSets[i].name, g_started[i]);
			out += std::format("\nlast: {}\n", g_last);
		}
		if (pick != SIZE_MAX) out += "now: " + Send(pairs, pick);
		else out += pairs.empty() ? "now: nobody to ask" : "now: waiting on the last send's answer";
		return out;
	}
}
