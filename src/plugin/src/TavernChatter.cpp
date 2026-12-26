// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#include "TavernChatter.h"
#include "SoundPosition.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <functional>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

namespace AG::TavernChatter
{
	namespace
	{
		constexpr std::string_view kHallPlugin = "AdventurersGuild - Guild Hall.esp";
		constexpr RE::FormID       kMainCell = 0x000908;    // AGHall2InteriorCell
		constexpr RE::FormID       kTavernSpot = 0x000C8A;  // AGHallSpotTavern: where the cell is, against the plan's frame
		// the sound records and the staff's working packages, in the hall's plugin at fixed IDs (npcgen's tavern chatter block,
		// 0x9F40-0x9F4F; 0x9F40 is their output model, AGHallTavernSOM)
		constexpr RE::FormID                kQuietLoop = 0x009F41;  // AGHallTavernQuietSD: tier 1's room (Freesound 152663)
		constexpr RE::FormID                kBusyLoop = 0x009F42;   // AGHallTavernBusySD: tiers 2-3 (Freesound 162864)
		constexpr std::array<RE::FormID, 6> kToasts{ 0x009F43, 0x009F44, 0x009F45, 0x009F46, 0x009F47, 0x009F48 };  // AGHallToast*SD
		constexpr RE::FormID                kStaff = 0x009F49;      // AGHallStaff: the seven staff, never counted

		// The plan's frame (tools/HallGen/blender/rooms.py, the export's): x to the front, y along the hall, z up. The cell's
		// own frame is this one moved, never turned: the offset is the tavern's marker where it stands less where the plan has it.
		constexpr RE::NiPoint3 kTavernSpotPlan{ -616.0f, -720.0f, 0.0f };

		struct Box
		{
			float x0, x1, y0, y1, z0, z1;
			bool  In(const RE::NiPoint3& p) const { return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1 && p.z >= z0 && p.z <= z1; }
			float Distance(const RE::NiPoint3& p) const
			{
				const float dx = std::max({ x0 - p.x, 0.0f, p.x - x1 }), dy = std::max({ y0 - p.y, 0.0f, p.y - y1 }), dz = std::max({ z0 - p.z, 0.0f, p.z - z1 });
				return std::sqrt(dx * dx + dy * dy + dz * dz);
			}
		};
		// the tavern's floor (who counts, and where it plays at full) and the rooms it is heard in, from rooms.py
		constexpr Box                kTavernFloor{ -912, -150, -1062, -372, -30, 416 };
		constexpr std::array<Box, 6> kHeard{ {
			{ -912, -150, -1080, -404, 416, 1090 },  // the balconies over the tavern (Tavern, its upper box)
			{ -912, -150, -1460, -1062, -30, 416 },  // Kitchen
			{ -744, -260, -372, 372, -30, 416 },     // GreatHall, its ground floor only (the first floor is at 418)
			{ -260, 24, -372, 372, -30, 416 },
			{ -1100, -744, -228, 228, -30, 416 },    // (the front bay's box runs to the roof: cut at the first floor)
			{ -1100, -744, -372, -228, -30, 416 },
		} };

		struct Settings
		{
			std::array<float, 3> tierDb{ -4.0f, -3.0f, 0.0f };  // tiers 1, 2, 3 against the files (both at -32 dBFS RMS)
			float                masterDb = 0.0f;
			float                carryDb = 0.0f;           // a cut of our own at carryDistance from the tavern's floor and beyond, over
			                                               // the game's fade with distance from the tavern
			float                carryDistance = 700.0f;   // units: the great hall's far side, the kitchen's back
			std::array<float, 2> toastMinSeconds{ 90.0f, 60.0f };    // tiers 2 and 3: a toast every min-max seconds
			std::array<float, 2> toastMaxSeconds{ 150.0f, 120.0f };
			float                holdSeconds = 5.0f;       // a new count held this long before the tier changes
			float                crossfadeSeconds = 5.0f;  // tier 1 to 2 and back
			float                doorFadeSeconds = 1.0f;   // into a room it is heard in, or out of one
			float                startFloorVolume = 0.0f;  // a sound meant quieter starts at this and is turned down a beat later
			float                raiseRestartDb = 40.0f;   // louder than this over where it started: start it again (off: a playing
			                                               // sound turned up was heard louder in game 2026-12-07)
			float                height = 120.0f;          // the crowd and the toasts this far over the floor
		};

		// the handle's flags: 0x10, a sound placed in the world. CommonLib's default, 0x1A (AG's UI cues, which use a stereo
		// output model that does not fade), played our records silently though the game said they were playing (heard in
		// game 2026-12-06: the busy loop with 0x1A unheard, with 0x10 heard)
		constexpr std::uint32_t kPlacedSound = 0x10;

		constexpr auto kBeat = std::chrono::milliseconds(250);
		constexpr int  kCountEvery = 4;  // beats: the count once a second

		using Clock = std::chrono::steady_clock;

		struct Voice
		{
			RE::BSSoundHandle h;
			bool              on = false;
			bool              placed = false;  // SetPosition's answer when it started
			float             start = 0.0f;    // the volume it started at
			float             level = 0.0f;    // the volume it was last given
			float             sure = 0.0f;     // the volume it surely has: where it started, or lower if turned down (turning up may not count)
			float             step = 0.0f;     // leaving: lowered by this each beat, then stopped
		};

		// DevBench: the game's own view of a sound (is it playing, not just "we started it"), read on the game's thread
		std::string EngineView(RE::BSSoundHandle& a_h)
		{
			if (a_h.soundID == RE::BSSoundHandle::kInvalidID) return "no handle";
			return fmt::format("id {} valid {} playing {} state {} length {}", a_h.soundID, a_h.IsValid() ? "yes" : "no", a_h.IsPlaying() ? "yes" : "no",
				static_cast<std::uint32_t>(a_h.state.get()), a_h.GetDuration());
		}

		struct State
		{
			bool         inHall = false;
			RE::NiPoint3 offset{};
			int          count = 0, tier = 0, pending = -1;
			Clock::time_point pendingSince{};
			float        zone = 0.0f;  // the player's room: 1 on the tavern's floor, 0 where it is not heard
			bool         heard = false;
			const char*  room = "away";
			float        busyDb = -3.0f;  // the busy room's level, tier 2 to 3 eased
			Voice        quiet, busy, toast;
			int          lastToast = -1, toasts = 0;
			Clock::time_point nextToast{}, toastEnds{};
			int          beat = 0;
			std::string  engine;  // the game's view of the three voices, once a second (DevBench)
			std::vector<Voice> leaving;  // voices on their way out, turned down beat by beat
			int          restarts = 0;   // a voice started again louder (DevBench)
		};

		std::mutex        g_lock;  // the state is the game thread's; DevBench reads it from Papyrus's
		Settings          g_cfg;
		State             g_s;
		std::atomic<bool> g_enabled{ true };
		std::mt19937      g_rng{ std::random_device{}() };

		float Gain(float a_db) { return std::pow(10.0f, a_db / 20.0f); }

		template <class T>
		T* Hall(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kHallPlugin) ? dh->LookupForm<T>(a_local, kHallPlugin) : nullptr;
		}

		void WarnOnce(std::atomic<bool>& a_said, std::string_view a_what)
		{
			if (!a_said.exchange(true)) SKSE::log::warn("TavernChatter: {}", a_what);
		}

		void Stop(Voice& a_v)
		{
			if (a_v.on && a_v.h.IsValid()) a_v.h.Stop();
			a_v = {};
		}

		void StopAll(State& s)
		{
			Stop(s.quiet);
			Stop(s.busy);
			Stop(s.toast);
			for (auto& v : s.leaving) Stop(v);
			s.leaving.clear();
		}

		// How the volume is handled, from what was heard and recorded in game: a sound started at its volume is heard (the
		// toasts, the A/B test's loop, 2026-12-06), and a playing sound turned up or down is heard at its new volume
		// (a sound test at the tavern, 2026-12-07: 0.25 turned up to full, full turned down to 0.25). The files carry the loudest
		// level and the cuts here are small; the game's output model fades it with distance from the tavern, where
		// SetSoundPosition puts it. Every sound starts at its volume with Play (startFloorVolume can raise a quiet start);
		// raiseRestartDb (off by default) starts one again louder instead of turning it up; one that goes is turned down beat
		// by beat, then stopped.
		bool Start(Voice& a_v, RE::FormID a_local, float a_volume, const RE::NiPoint3& a_at)
		{
			a_volume = std::max(a_volume, std::min(g_cfg.startFloorVolume, 1.0f));  // the next beat turns it down to its volume
			static std::atomic<bool> said{ false };
			auto* sd = Hall<RE::BGSSoundDescriptorForm>(a_local);
			auto* am = RE::BSAudioManager::GetSingleton();
			if (!sd || !sd->soundDescriptor || !am) {
				WarnOnce(said, fmt::format("the sound record {:06X} is not in the hall's plugin: the tavern is silent", a_local));
				return false;
			}
			// the descriptor INSIDE the record, as PrismaToast plays its notices (the record itself plays something else)
			if (!am->GetSoundHandle(a_v.h, sd->soundDescriptor, kPlacedSound)) return false;
			a_v.placed = SetSoundPosition(a_v.h, a_at);
			a_v.h.SetVolume(a_volume);
			a_v.start = a_v.level = a_v.sure = a_volume;
			a_v.on = a_v.h.Play();
			return a_v.on;
		}

		// a voice to turn down over a_seconds and stop (at once if 0)
		void Leave(State& s, Voice& a_v, float a_seconds)
		{
			if (!a_v.on) {
				a_v = {};
				return;
			}
			const float beats = a_seconds / std::chrono::duration<float>(kBeat).count();
			if (beats < 1.0f) {
				Stop(a_v);
				return;
			}
			a_v.step = a_v.level / beats;
			s.leaving.push_back(a_v);
			a_v = {};
		}

		void TurnDownLeaving(State& s)
		{
			for (auto& v : s.leaving) {
				v.level -= v.step;
				if (v.level < 0.001f) Stop(v);
				else v.h.SetVolume(v.level);
			}
			std::erase_if(s.leaving, [](const Voice& v) { return !v.on; });
		}

		// A sound record at a spot at a volume: started there, kept, turned down, started again louder, or let go over
		// a_leaveSeconds. A one-shot (a_restart false) is never started again, only turned.
		void Drive(State& s, Voice& a_v, RE::FormID a_local, float a_volume, const RE::NiPoint3& a_at, float a_leaveSeconds, bool a_restart)
		{
			a_volume = std::min(a_volume, 1.0f);
			if (a_volume < 0.001f) {
				Leave(s, a_v, a_leaveSeconds);
				return;
			}
			if (!a_v.on) {
				Start(a_v, a_local, a_volume, a_at);
				return;
			}
			// raiseRestartDb louder than it surely is, or more (a tenth of a dB short counts: tier 2 to 3 is exactly 3 dB)
			if (a_restart && a_volume > a_v.sure * 1.01f && a_volume >= a_v.sure * Gain(g_cfg.raiseRestartDb - 0.1f)) {
				Leave(s, a_v, 1.0f);
				++s.restarts;
				Start(a_v, a_local, a_volume, a_at);
				return;
			}
			// down, or up by less than raiseRestartDb (if the game ignores turning up, that much short at most)
			if (std::abs(a_volume - a_v.level) > 0.005f) {
				a_v.h.SetVolume(a_volume);
				a_v.level = a_volume;
				a_v.sure = std::min(a_v.sure, a_volume);
			}
		}

		RE::TESObjectCELL* MainCell() { return Hall<RE::TESObjectCELL>(kMainCell); }

		// who sits in the tavern: anyone on its floor, alive and enabled, but the player, the staff and the player's followers
		int Count(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_offset)
		{
			static std::atomic<bool> said{ false };
			auto* staff = Hall<RE::BGSListForm>(kStaff);
			if (!staff) WarnOnce(said, "the staff list (AGHallStaff) is not in the hall's plugin: the staff count");
			int n = 0;
			a_cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				auto* a = a_ref ? a_ref->As<RE::Actor>() : nullptr;
				if (!a || a->IsPlayerRef() || a->IsPlayerTeammate() || a->IsDead() || a->IsDisabled() || a->IsDeleted()) return RE::BSContainer::ForEachResult::kContinue;
				if (!kTavernFloor.In(a->GetPosition() - a_offset)) return RE::BSContainer::ForEachResult::kContinue;
				if (auto* base = staff ? a->GetActorBase() : nullptr; base && staff->HasForm(base)) return RE::BSContainer::ForEachResult::kContinue;
				++n;
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return n;
		}

		int TierOf(int a_count) { return a_count <= 2 ? 0 : a_count <= 5 ? 1 : a_count <= 7 ? 2 : 3; }  // 3-5, 6-7, 8 or more

		// the player's room: 1 on the tavern's floor; where it is heard, less with distance from the floor to carryDb at carryDistance; else 0
		float ZoneOf(const RE::NiPoint3& p, const Settings& c, const char*& a_room)
		{
			if (kTavernFloor.In(p)) {
				a_room = "tavern";
				return 1.0f;
			}
			for (std::size_t i = 0; i < kHeard.size(); ++i)
				if (kHeard[i].In(p)) {
					a_room = i == 0 ? "balconies" : i == 1 ? "kitchen" : "great hall";
					const float t = c.carryDistance > 0.0f ? std::clamp(kTavernFloor.Distance(p) / c.carryDistance, 0.0f, 1.0f) : 1.0f;
					return Gain(c.carryDb * t);
				}
			a_room = "elsewhere";
			return 0.0f;
		}

		float Uniform(float a, float b) { return std::uniform_real_distribution<float>(std::min(a, b), std::max(a, b))(g_rng); }

		Clock::time_point NextToast(const Settings& c, int a_tier)
		{
			const std::size_t i = a_tier >= 3 ? 1 : 0;
			return Clock::now() + std::chrono::milliseconds(static_cast<int>(Uniform(c.toastMinSeconds[i], c.toastMaxSeconds[i]) * 1000.0f));
		}

		// a toast now, from a random spot on the tavern's floor, never the one before; at the busy room's level
		bool Toast(State& s, const Settings& c, float a_volume)
		{
			const int n = static_cast<int>(kToasts.size());
			int       k = std::uniform_int_distribution<int>(0, s.lastToast < 0 ? n - 1 : n - 2)(g_rng);
			if (s.lastToast >= 0 && k >= s.lastToast) ++k;  // any but the last
			const RE::NiPoint3 at{ Uniform(kTavernFloor.x0 + 120.0f, kTavernFloor.x1 - 120.0f), Uniform(kTavernFloor.y0 + 120.0f, kTavernFloor.y1 - 120.0f), c.height };
			Stop(s.toast);
			Drive(s, s.toast, kToasts[k], a_volume, at + s.offset, 0.0f, false);
			if (!s.toast.on) return false;
			s.lastToast = k;
			++s.toasts;
			s.toastEnds = Clock::now() + std::chrono::seconds(15);
			return true;
		}

		void Tick()
		{
			std::lock_guard l(g_lock);
			auto&           s = g_s;
			const Settings  c = g_cfg;
			auto*           pc = RE::PlayerCharacter::GetSingleton();
			auto*           cell = MainCell();
			if (!pc || !cell || pc->GetParentCell() != cell || !pc->Is3DLoaded()) {
				if (s.inHall) {
					StopAll(s);
					s = {};
				}
				return;
			}
			if (!s.inHall) {
				auto* spot = Hall<RE::TESObjectREFR>(kTavernSpot);
				if (!spot) {
					static std::atomic<bool> said{ false };
					WarnOnce(said, "the tavern's marker (AGHallSpotTavern) is not in the hall's plugin: no tavern chatter");
					return;
				}
				s = {};
				s.inHall = true;
				s.offset = spot->GetPosition() - kTavernSpotPlan;
				s.count = Count(cell, s.offset);
				s.tier = TierOf(s.count);  // walking in: the room as it is, at once
				s.busyDb = c.tierDb[s.tier == 3 ? 2 : 1];
				s.nextToast = NextToast(c, s.tier);
			}
			const auto now = Clock::now();
			// the count, once a second; a new tier once it has held holdSeconds
			if (++s.beat % kCountEvery == 0) {
				s.count = Count(cell, s.offset);
				const int t = TierOf(s.count);
				if (t == s.tier) s.pending = -1;
				else if (t != s.pending) s.pending = t, s.pendingSince = now;
				else if (now - s.pendingSince >= std::chrono::milliseconds(static_cast<int>(c.holdSeconds * 1000.0f))) {
					SKSE::log::info("TavernChatter: {} in the tavern: tier {} (was {})", s.count, t, s.tier);
					if (s.tier < 2 && t >= 2) s.nextToast = NextToast(c, t);
					s.tier = t;
					s.pending = -1;
				}
			}
			// the player's room; a doorway in or out goes over doorFadeSeconds, a tier change over crossfadeSeconds
			s.zone = g_enabled.load() ? ZoneOf(pc->GetPosition() - s.offset, c, s.room) : 0.0f;
			const bool  heard = s.zone > 0.0f;
			const float leave = heard != s.heard ? c.doorFadeSeconds : c.crossfadeSeconds;
			s.heard = heard;
			// tier 3 is the busy room louder: up at once (a louder start), down eased
			const float busyTo = c.tierDb[s.tier == 3 ? 2 : 1];
			s.busyDb = busyTo > s.busyDb ? busyTo : s.busyDb + (busyTo - s.busyDb) * 0.1f;
			const float        room = Gain(c.masterDb) * s.zone;
			const RE::NiPoint3 centre{ (kTavernFloor.x0 + kTavernFloor.x1) / 2.0f, (kTavernFloor.y0 + kTavernFloor.y1) / 2.0f, c.height };
			TurnDownLeaving(s);
			Drive(s, s.quiet, kQuietLoop, s.tier == 1 ? room * Gain(c.tierDb[0]) : 0.0f, centre + s.offset, leave, true);
			Drive(s, s.busy, kBusyLoop, s.tier >= 2 ? room * Gain(s.busyDb) : 0.0f, centre + s.offset, leave, true);
			// the toasts: tiers 2 and 3, one every toastMin-MaxSeconds (each tier its own); one playing follows the room down until it ends
			const float toastVolume = room * Gain(s.busyDb);
			if (s.toast.on) {
				if (now >= s.toastEnds) s.toast = {};  // done (a one-shot ends by itself)
				else Drive(s, s.toast, kToasts[s.lastToast], toastVolume, {}, c.doorFadeSeconds, false);
			}
			if (s.tier >= 2 && now >= s.nextToast) {
				if (toastVolume >= 0.001f) Toast(s, c, toastVolume);
				s.nextToast = NextToast(c, s.tier);
			}
			if (s.beat % kCountEvery == 0)
				s.engine = fmt::format("quiet [{}{}] busy [{}{}] toast [{}{}]", EngineView(s.quiet.h), s.quiet.on && !s.quiet.placed ? ", not placed" : "",
					EngineView(s.busy.h), s.busy.on && !s.busy.placed ? ", not placed" : "", EngineView(s.toast.h), s.toast.on && !s.toast.placed ? ", not placed" : "");
		}
	}

	void LoadConfig()
	{
		Settings c;
		try {
			std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/guild.json");
			if (f) {
				auto j = nlohmann::json::parse(f, nullptr, true, true);
				if (j.contains("tavernChatter")) {
					const auto& b = j.at("tavernChatter");
					if (b.contains("tierDb") && b.at("tierDb").is_array() && b.at("tierDb").size() == 3)
						for (std::size_t i = 0; i < 3; ++i) c.tierDb[i] = std::min(b.at("tierDb")[i].get<float>(), 0.0f);
					c.masterDb = std::min(b.value("masterDb", c.masterDb), 0.0f);
					c.carryDb = std::min(b.value("carryDb", c.carryDb), 0.0f);
					c.carryDistance = std::max(b.value("carryDistance", c.carryDistance), 0.0f);
					const auto readPair = [&](const char* a_key, std::array<float, 2>& a_to) {
						if (b.contains(a_key) && b.at(a_key).is_array() && b.at(a_key).size() == 2)
							for (std::size_t i = 0; i < 2; ++i) a_to[i] = b.at(a_key)[i].get<float>();
					};
					readPair("toastMinSeconds", c.toastMinSeconds);
					readPair("toastMaxSeconds", c.toastMaxSeconds);
					for (std::size_t i = 0; i < 2; ++i) {
						c.toastMinSeconds[i] = std::max(c.toastMinSeconds[i], 10.0f);
						c.toastMaxSeconds[i] = std::max(c.toastMaxSeconds[i], c.toastMinSeconds[i]);
					}
					c.holdSeconds = std::max(b.value("holdSeconds", c.holdSeconds), 0.0f);
					c.crossfadeSeconds = std::max(b.value("crossfadeSeconds", c.crossfadeSeconds), 0.0f);
					c.doorFadeSeconds = std::max(b.value("doorFadeSeconds", c.doorFadeSeconds), 0.0f);
					c.startFloorVolume = std::clamp(b.value("startFloorVolume", c.startFloorVolume), 0.0f, 1.0f);
					c.raiseRestartDb = std::max(b.value("raiseRestartDb", c.raiseRestartDb), 0.5f);
					c.height = b.value("height", c.height);
				}
			}
		} catch (const std::exception& e) {
			SKSE::log::error("TavernChatter: guild.json: {}", e.what());
		}
		std::lock_guard l(g_lock);
		g_cfg = c;
		SKSE::log::info("TavernChatter: tiers {}/{}/{} dB, master {} dB, {} dB at {} units from the tavern, a toast every {}-{} s (tier 2), {}-{} s (tier 3); sounds start at {:.2f} or more, again {} dB louder",
			c.tierDb[0], c.tierDb[1], c.tierDb[2], c.masterDb, c.carryDb, c.carryDistance, c.toastMinSeconds[0], c.toastMaxSeconds[0], c.toastMinSeconds[1], c.toastMaxSeconds[1], c.startFloorVolume, c.raiseRestartDb);
	}

	void Register()
	{
		if (!Hall<RE::TESObjectCELL>(kMainCell)) {
			SKSE::log::info("TavernChatter: no Guild Hall plugin: off");
			return;
		}
		std::thread([] {
			for (;;) {
				std::this_thread::sleep_for(kBeat);
				SKSE::GetTaskInterface()->AddTask(Tick);
			}
		}).detach();
	}

	void OnPreLoadGame()
	{
		// before a save is read, while the handles are still ours (afterwards their IDs may be another sound's)
		std::lock_guard l(g_lock);
		StopAll(g_s);
		g_s = {};
	}

	void OnGameLoaded()
	{
		// nothing of ours is kept across a load: the next beat starts from the room as it is
		std::lock_guard l(g_lock);
		g_s = {};
	}

	bool Enabled() { return g_enabled.load(); }
	void SetEnabled(bool a_on)
	{
		if (g_enabled.exchange(a_on) != a_on) SKSE::log::info("TavernChatter: {}", a_on ? "on" : "off");
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		const auto& s = g_s;
		if (!s.inHall) return fmt::format("tavern chatter {}: the player is not in the hall's main cell", g_enabled.load() ? "on" : "off");
		const auto toNext = std::chrono::duration_cast<std::chrono::seconds>(s.nextToast - Clock::now()).count();
		return fmt::format("tavern chatter {}: {} in the tavern, tier {}{}; player in the {} (volume {:.2f} of full); quiet {:.2f} of {:.2f} ({}), busy {:.2f} of {:.2f} at {:.1f} dB ({}); {} going, {} started again louder; toasts {} played, last #{}, next in {} s; the game's view: {}",
			g_enabled.load() ? "on" : "off", s.count, s.tier, s.pending >= 0 ? fmt::format(" (going to {})", s.pending) : std::string{}, s.room, s.zone,
			s.quiet.level, s.quiet.start, s.quiet.on ? "playing" : "stopped", s.busy.level, s.busy.start, s.busyDb, s.busy.on ? "playing" : "stopped",
			s.leaving.size(), s.restarts, s.toasts, s.lastToast, s.tier >= 2 ? toNext : -1, s.engine.empty() ? "not read yet" : s.engine);
	}

	std::string DebugRestart()
	{
		std::lock_guard l(g_lock);
		const bool was = g_s.inHall;
		StopAll(g_s);
		g_s = {};  // the next beat finds the player in the hall and starts the room as it is, as on walking in
		return fmt::format("stopped the chatter's sounds{}; the next beat starts them again through the chatter's own code", was ? "" : " (the player was not in the hall)");
	}

	std::string DebugToast()
	{
		std::lock_guard l(g_lock);
		if (!g_s.inHall) return "not in the hall's main cell";
		if (g_s.tier < 2) return fmt::format("tier {}: no toasts below tier 2", g_s.tier);
		g_s.nextToast = Clock::now();  // the next beat plays one, as in play
		return "a toast on the next beat";
	}
}
