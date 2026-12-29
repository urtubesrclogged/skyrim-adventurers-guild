// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#include "AdvActions.h"
#include "BioSeeds.h"
#include "Guild.h"
#include "Recruit.h"
#include "TagAlong.h"
#include "Visitors.h"

#include "../external/skyrimnet/PublicAPI.h"

#include <atomic>
#include <mutex>
#include <unordered_map>

namespace AG::AdvActions
{
	namespace
	{
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		constexpr RE::FormID kChallengeState = 0xA103;   // AGAdvChallengeState: 0 while no challenge is under way
		// the adventurers kept in the snapshot: as far as SkyrimNet and CHIM list the people near the player
		constexpr float kReach = 4096.0f;

		struct State
		{
			int  join = -1;
			bool trade = false;
			int  job = -1;
			int  tag = 0;
		};

		std::atomic<bool>                     g_skyrimNet{ false }, g_chim{ false };
		std::mutex                            g_lock;   // the snapshot: written on the beat, read on SkyrimNet's threads
		std::unordered_map<RE::FormID, State> g_snap;

		template <class T>
		T* Hall(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kPlugin) ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
		}

		int JoinCode(const Recruit::AiJoinAnswer& a_answer)
		{
			if (a_answer.yes < 0) return -1;
			return (a_answer.yes ? 2 : 0) + (a_answer.paid ? 1 : 0);
		}

		// the menu's "Have anything to trade?": a random adventurer in the vendor faction of their rank (never a Brute), to a
		// registered player, while no challenge is under way and they are not fighting
		// "" when they trade, else why not (for the log)
		const char* NoTrade(RE::Actor* a_actor)
		{
			if (!a_actor) return "no one";
			if (a_actor->IsDead()) return "dead";
			if (a_actor->IsInCombat()) return "in combat";
			if (Guild::Rank() < 0) return "the player not registered";
			if (!Visitors::IsVisitor(a_actor)) return "not a random adventurer";
			if (!Visitors::Trades(a_actor)) return Visitors::Temper(a_actor) == 3 ? "a Brute, who never trades" : "no wares (trade off in the MCM, or no temperament)";
			if (auto* challenge = Hall<RE::TESGlobal>(kChallengeState); challenge && challenge->value != 0.0f) return "a challenge under way";
			return "";
		}
		bool Trades(RE::Actor* a_actor) { return !*NoTrade(a_actor); }

		int TagCode(const TagAlong::Ai& a_ai)
		{
			if (a_ai.rejoin) return 1;
			if (a_ai.lead) return 2;
			return a_ai.abandon ? 3 : 0;
		}

		State StateOf(RE::Actor* a_actor)
		{
			State s;
			s.join = JoinCode(Recruit::AiJoin(a_actor));
			s.trade = Trades(a_actor);
			const auto ai = TagAlong::AiOf(a_actor);
			s.job = ai.offer;
			s.tag = TagCode(ai);
			return s;
		}

		bool Any(const State& a_s) { return a_s.join >= 0 || a_s.trade || a_s.job >= 0 || a_s.tag > 0; }

		// The decorators answer in words, never in digits: SkyrimNet reads an eligibility rule's expectedValue as JSON (so
		// "1" is the number 1) but keeps a decorator's answer as text unless it holds a '{', and text never equals a number.
		// A word JSON cannot read (not true, false or null) stays text on both sides.
		std::string JoinWord(int a_join)
		{
			switch (a_join) {
			case 0:  return "refused_free";
			case 1:  return "refused_fee";
			case 2:  return "agrees_free";
			case 3:  return "agrees_fee";
			default: return "none";
			}
		}

		std::string JobWord(int a_job) { return a_job == 1 ? "has_job" : a_job == 0 ? "could_find" : "none"; }

		std::string TagWord(int a_tag)
		{
			switch (a_tag) {
			case 1:  return "declined";
			case 2:  return "walking";
			case 3:  return "job_under_way";
			default: return "none";
			}
		}

		// what the snapshot holds for an actor (SkyrimNet's thread: the FormID only); none when they are not in it
		State Snap(RE::Actor* a_actor)
		{
			const RE::FormID id = a_actor ? a_actor->GetFormID() : 0;
			std::lock_guard  l(g_lock);
			const auto       it = g_snap.find(id);
			return it != g_snap.end() ? it->second : State{};
		}
	}

	bool AiPresent() { return g_skyrimNet || g_chim; }

	void Install()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_chim = dh && dh->LookupModByName("AIAgent.esp");
		g_skyrimNet = GetModuleHandleW(L"SkyrimNet.dll") != nullptr;
		if (!g_skyrimNet) return;
		FindFunctions();
		if (!PublicRegisterDecorator) {
			SKSE::log::warn("AdvActions: SkyrimNet has no PublicRegisterDecorator (plugin API v{}): the adventurers' actions are never offered",
				PublicGetVersion ? PublicGetVersion() : 0);
			return;
		}
		const bool ok =
			PublicRegisterDecorator("ag_adv_join",
				"Adventurers Guild: whether this random adventurer may join the player now (none; agrees_free, agrees_fee; refused_free, refused_fee: their answer was no, or they said it)",
				[](RE::Actor* a) { return JoinWord(Snap(a).join); }) &&
			PublicRegisterDecorator("ag_adv_trade", "Adventurers Guild: whether this random adventurer trades with the player now (yes, no)",
				[](RE::Actor* a) { return std::string(Snap(a).trade ? "yes" : "no"); }) &&
			PublicRegisterDecorator("ag_adv_job", "Adventurers Guild: a party leader's job the player may ask to help with (none; has_job; could_find: none rolled, but one could be found)",
				[](RE::Actor* a) { return JobWord(Snap(a).job); }) &&
			PublicRegisterDecorator("ag_adv_tag",
				"Adventurers Guild: the tag-along's leader (none; declined: may still take the player; walking: on the walk; job_under_way: the job past the walk)",
				[](RE::Actor* a) { return TagWord(Snap(a).tag); });
		SKSE::log::info("AdvActions: SkyrimNet plugin API v{}: the adventurers' decorators {}", PublicGetVersion ? PublicGetVersion() : 0,
			ok ? "registered" : "NOT all registered (a name taken?)");
		BioSeeds::Register();
	}

	void Beat()
	{
		if (!AiPresent()) return;
		std::unordered_map<RE::FormID, State> snap;
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* pl = RE::ProcessLists::GetSingleton();
		if (pc && pl)
			for (auto& h : pl->highActorHandles) {
				auto a = h.get();
				if (!a || a->IsDead() || a->GetPosition().GetDistance(pc->GetPosition()) > kReach) continue;
				if (const auto s = StateOf(a.get()); Any(s)) snap.emplace(a->GetFormID(), s);
			}
		std::lock_guard l(g_lock);
		g_snap = std::move(snap);
	}

	nlohmann::json ChimOf(RE::Actor* a_actor)
	{
		if (!a_actor || !g_chim) return nullptr;
		std::lock_guard l(g_lock);
		const auto      it = g_snap.find(a_actor->GetFormID());
		if (it == g_snap.end()) return nullptr;
		const auto& s = it->second;
		return { { "join", s.join }, { "trade", s.trade }, { "job", s.job }, { "tag", s.tag } };
	}

	std::string Act(RE::Actor* a_actor, std::string_view a_what)
	{
		std::string result;
		const char* why = "";   // (the log's reason, where the AI hears a plain refusal)
		if (!a_actor) result = "refused: no one by that name is here";
		else if (a_what == "Join") result = Recruit::AiJoinNow(a_actor);
		else if (a_what == "Trade") {
			why = NoTrade(a_actor);
			result = *why ? "refused: not trading with the player now" : "trading";
		}
		else if (a_what == "Offer" || a_what == "Rejoin" || a_what == "Lead" || a_what == "Abandon") result = TagAlong::AiDo(a_actor, a_what);
		else result = "refused: no such action";
		SKSE::log::info("AdvActions: {} by {} ({:08X}): {}{}{}", a_what, a_actor ? a_actor->GetDisplayFullName() : "(no one)", a_actor ? a_actor->GetFormID() : 0, result,
			*why ? " - " : "", why);
		// the snapshot follows at once, so the action is not offered again before the next beat
		if (a_actor && !result.starts_with("refused")) {
			std::lock_guard l(g_lock);
			g_snap.erase(a_actor->GetFormID());
		}
		return result;
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		std::string     out = fmt::format("SkyrimNet {}, CHIM {}; {} adventurer(s) near the player:", g_skyrimNet ? "yes" : "no", g_chim ? "yes" : "no", g_snap.size());
		for (const auto& [id, s] : g_snap) {
			auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
			out += fmt::format("\n{:08X} {}: join {}, trade {}, job {}, tag {}", id, a ? a->GetDisplayFullName() : "?", s.join, s.trade ? 1 : 0, s.job, s.tag);
		}
		return out + "\n" + BioSeeds::Describe();
	}
}
