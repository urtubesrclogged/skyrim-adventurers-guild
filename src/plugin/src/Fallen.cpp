// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Fallen.h"

#include "GuildHall.h"
#include "Recruit.h"
#include "Roads.h"
#include "Visitors.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <optional>
#include <random>
#include <vector>

namespace AG::Fallen
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		// the step faction's rank for a body (the hall's visit 1-8, the road's 9-11, the tag-along's 12, a party in trouble's 13):
		// no package of theirs applies, and their loads leave it to this file
		constexpr int        kStep = 14;
		constexpr RE::FormID kXMarker = 0x00003B;
		constexpr float      kGrace = 10.0f;       // the road's: none taken away in its first seconds
		constexpr float      kLoadWait = 60.0f;    // not loaded by then (killed on load): taken away unseen
		constexpr float      kGone = 11000.0f;     // the road's: farther than this, not loaded, or in another place: away
		constexpr float      kSight = 8000.0f;     // the road's: nearer than this and in the player's line of sight: seen
		// in a dungeon, as vanilla's own placed adventurers' bodies (13 of them, all in the first cell of their dungeon, 600 to
		// 4,300 from its entrance door, most 1,600-4,300): 1,500-4,500 from where the player stands in that cell
		constexpr float kInsideMin = 1500.0f, kInsideMax = 4500.0f;
		// a body in a dungeon stays until the player has been out of that dungeon this long (game hours), and it is not
		// drawn: WEScript's poll (StopQuestWhenAliasesUnload, every StopQuestPollingFrequencey = 1.0 game hour)
		constexpr float kOutHours = 1.0f;
		// the Guild Hall (its plugin's own refs): the main cell, and the front door's outside half (its way in)
		constexpr std::string_view kHallPlugin = "AdventurersGuild - Guild Hall.esp";
		constexpr RE::FormID       kHallMainCell = 0x000908, kHallDoorOut = 0x0019C2;

		struct Settings
		{
			int roadOneIn{ 12 };     // of the road's events, 1 in this many is a fallen adventurer (0: never)
			int dungeonOneIn{ 10 };  // of the dungeons entered, 1 in this many has a fresh body (0: never)
		};

		struct Body
		{
			RE::ActorHandle   actor;
			RE::BGSLocation*  dungeon = nullptr;   // in a dungeon (else by the road)
			bool              hall = false;        // in the Guild Hall
			bool              killed = false;
			Clock::time_point made = Clock::now();
			float             outSince = -1.0f;    // in a dungeon: the game hour the player was last seen out of it (-1 in it)
		};

		std::mutex        g_lock;
		Settings          g_cfg;
		std::vector<Body> g_bodies;
		RE::BGSLocation*  g_pending = nullptr;   // a dungeon entered that gets a body, once the player is inside
		std::string       g_pendingNo;           // why no place inside was found yet ("" before the player is inside)
		std::mt19937      g_rng{ std::random_device{}() };
		std::string       g_last = "none yet";

		float Secs(Clock::time_point a_since) { return std::chrono::duration<float>(Clock::now() - a_since).count(); }
		float Hours()
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? cal->GetCurrentGameTime() * 24.0f : 0.0f;
		}

		void Note(std::string a_what)
		{
			SKSE::log::info("Fallen: {}", a_what);
			g_last = std::move(a_what);
		}

		bool OneIn(int a_n) { return a_n > 0 && std::uniform_int_distribution<int>(1, a_n)(g_rng) == 1; }

		// WEAliasScript's KillOnLoad: Kill(None), through the hall's script
		void Kill(RE::Actor* a_actor)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_actor) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(static_cast<RE::Actor*>(a_actor));
			vm->DispatchStaticCall("AGAdvRescue", "Fall", args, cb);
			delete args;
		}

		bool Under(const RE::BGSLocation* a_loc, const RE::BGSLocation* a_area)
		{
			for (auto* l = a_loc; l; l = l->parentLoc)
				if (l == a_area) return true;
			return false;
		}
		RE::BGSLocation* WhereIs(RE::Actor* a_actor)
		{
			if (auto* loc = a_actor->GetCurrentLocation()) return loc;
			auto* cell = a_actor->GetParentCell();
			return cell ? cell->GetLocation() : nullptr;
		}
		// the dungeon a place belongs to (it, or a place it is part of, that is a dungeon or clearable)
		RE::BGSLocation* DungeonOf(RE::BGSLocation* a_loc)
		{
			for (auto* l = a_loc; l; l = l->parentLoc)
				if (l->HasKeywordString("LocTypeDungeon") || l->HasKeywordString("LocTypeClearable")) return l;
			return nullptr;
		}

		bool SamePlace(RE::TESObjectREFR* a_a, RE::TESObjectREFR* a_b)
		{
			auto* ca = a_a ? a_a->GetParentCell() : nullptr;
			auto* cb = a_b ? a_b->GetParentCell() : nullptr;
			if (!ca || !cb) return false;
			return ca == cb || (ca->IsExteriorCell() && cb->IsExteriorCell() && a_a->GetWorldspace() == a_b->GetWorldspace());
		}
		bool Seen(RE::PlayerCharacter* a_pc, RE::Actor* a_actor)
		{
			if (!a_actor->Is3DLoaded() || !SamePlace(a_pc, a_actor) || a_pc->GetPosition().GetDistance(a_actor->GetPosition()) > kSight) return false;
			bool unused = false;
			return a_pc->HasLineOfSight(a_actor, unused);
		}
		bool Away(RE::PlayerCharacter* a_pc, RE::Actor* a_actor)
		{
			return !a_actor->Is3DLoaded() || !SamePlace(a_pc, a_actor) || a_actor->GetPosition().GetDistance(a_pc->GetPosition()) > kGone;
		}

		// something solid between the player's eyes and the point (the road's test: a ray in the line-of-sight layer)
		bool Blocked(RE::PlayerCharacter* a_pc, const RE::NiPoint3& a_eye, const RE::NiPoint3& a_to)
		{
			auto* cell = a_pc->GetParentCell();
			auto* world = cell ? cell->GetbhkWorld() : nullptr;
			if (!world) return false;
			auto       dir = a_to - a_eye;
			const auto len = dir.Length();
			if (len < 1.0f) return false;
			dir /= len;
			const auto  from = a_eye + dir * 60.0f;
			const float s = RE::bhkWorld::GetWorldScale();
			RE::bhkPickData pd;
			pd.rayInput.from = RE::hkVector4(from.x * s, from.y * s, from.z * s, 0.0f);
			pd.rayInput.to = RE::hkVector4(a_to.x * s, a_to.y * s, a_to.z * s, 0.0f);
			pd.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
			{
				const RE::BSReadLockGuard l{ world->worldLock };
				world->PickObject(pd);
			}
			return pd.rayOutput.HasHit();
		}

		template <class T>
		T* HallForm(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kHallPlugin) ? dh->LookupForm<T>(a_local, kHallPlugin) : nullptr;
		}

		// where a body indoors is: in the Guild Hall, or in a dungeon (its place)
		void PlaceOf(Body& a_b, RE::Actor* a_actor)
		{
			auto* cell = a_actor->GetParentCell();
			if (!cell || cell->IsExteriorCell()) return;
			auto* main = HallForm<RE::TESObjectCELL>(kHallMainCell);
			a_b.hall = main && cell == main;
			if (!a_b.hall && !a_b.dungeon) a_b.dungeon = DungeonOf(cell->GetLocation());
		}

		// A body the player cannot reach soon: one outdoors, away and unseen (the road's rule); one indoors, the player in
		// neither its place nor outdoors within the road's reach (kGone) of that place's way in (the Guild Hall's front door,
		// a dungeon's world marker), and the body not drawn. a_loading: just after a load, before anything is drawn
		bool OutOfReach(RE::PlayerCharacter* a_pc, const Body& a_b, RE::Actor* a_actor, bool a_loading)
		{
			if (!a_loading && Seen(a_pc, a_actor)) return false;
			auto* cell = a_actor->GetParentCell();
			if (!cell) return true;
			if (cell->IsExteriorCell())
				return a_loading ? !(a_actor->GetWorldspace() == a_pc->GetWorldspace() && a_actor->GetPosition().GetDistance(a_pc->GetPosition()) < kGone) : Away(a_pc, a_actor);
			if (a_pc->GetParentCell() == cell) return false;
			if (a_b.hall && GuildHall::PlayerInHall()) return false;
			if (a_b.dungeon && Under(WhereIs(a_pc), a_b.dungeon)) return false;
			RE::NiPointer<RE::TESObjectREFR> way;
			if (a_b.hall) {
				if (auto* door = HallForm<RE::TESObjectREFR>(kHallDoorOut)) way = RE::NiPointer<RE::TESObjectREFR>(door);
			} else if (a_b.dungeon) {
				way = a_b.dungeon->worldLocMarker.get();
			}
			auto* pcell = a_pc->GetParentCell();
			if (way && pcell && pcell->IsExteriorCell() && a_pc->GetWorldspace() == way->GetWorldspace() && a_pc->GetPosition().GetDistance(way->GetPosition()) < kGone) return false;
			return a_loading || !a_actor->Is3DLoaded();
		}

		// A body in a dungeon (not the Guild Hall) the player has been out of for kOutHours, and not drawn. The clock starts
		// when the player is first found out of the dungeon and stops when they are back in it (or in the body's cell)
		bool DungeonGone(RE::PlayerCharacter* a_pc, Body& a_b, RE::Actor* a_actor)
		{
			if (a_pc->GetParentCell() == a_actor->GetParentCell() || Under(WhereIs(a_pc), a_b.dungeon)) {
				a_b.outSince = -1.0f;
				return false;
			}
			const float now = Hours();
			if (a_b.outSince < 0.0f) a_b.outSince = now;
			return now - a_b.outSince >= kOutHours && !a_actor->Is3DLoaded();
		}

		// g_lock held. A random adventurer made at the marker, to be killed once loaded
		std::string Make(RE::TESObjectREFR* a_marker, RE::BGSLocation* a_dungeon)
		{
			auto* a = Visitors::Make(a_marker, 4);
			if (!a) return "nobody made (no hall records)";
			Visitors::SetStepOf(a, kStep);
			Recruit::NotAsked(a);
			Body b;
			b.actor = a->GetHandle();
			b.dungeon = a_dungeon;
			g_bodies.push_back(b);
			const auto  at = a_marker->GetPosition();
			auto*       pc = RE::PlayerCharacter::GetSingleton();
			Note(fmt::format("{:08X} ({}) made to fall {} at ({:.0f}, {:.0f}, {:.0f}), {:.0f} from the player", a->GetFormID(), Visitors::Brief(a),
				a_dungeon ? fmt::format("in {}", a_dungeon->GetFullName()) : std::string("by the road"), at.x, at.y, at.z, pc ? at.GetDistance(pc->GetPosition()) : -1.0f));
			return "";
		}

		// g_lock held. A place in the player's interior cell: inside a navmesh triangle, kInsideMin-kInsideMax from the player,
		// within 1,000 in height, hidden from the player's eyes by something solid
		std::optional<RE::NiPoint3> InsideSpot(RE::PlayerCharacter* a_pc)
		{
			using Flag = RE::BSNavmeshTriangle::TriangleFlag;
			auto* cell = a_pc->GetParentCell();
			if (!cell || cell->IsExteriorCell()) return std::nullopt;
			auto& rd = cell->GetRuntimeData();
			if (!rd.navMeshes || rd.navMeshes->navMeshes.size() > 4096) return std::nullopt;
			const auto me = a_pc->GetPosition();
			auto       eye = me;
			eye.z += 120.0f;
			std::vector<RE::NiPoint3> all;
			for (auto& sp : rd.navMeshes->navMeshes) {
				auto* m = static_cast<RE::BSNavmesh*>(sp.get());
				if (!m) continue;
				const auto& V = m->vertices;
				const auto& T = m->triangles;
				if (V.size() > 200000 || T.size() > 200000 || (!V.empty() && !V.data()) || (!T.empty() && !T.data())) continue;
				for (const auto& t : T) {
					if (t.triangleFlags.any(Flag::kDeleted, Flag::kOverlapping)) continue;
					if (t.vertices[0] >= V.size() || t.vertices[1] >= V.size() || t.vertices[2] >= V.size()) continue;
					const auto  c = (V[t.vertices[0]].location + V[t.vertices[1]].location + V[t.vertices[2]].location) / 3.0f;
					const float d = c.GetDistance(me);
					if (d >= kInsideMin && d <= kInsideMax && std::abs(c.z - me.z) <= 1000.0f) all.push_back(c);
				}
			}
			std::ranges::shuffle(all, g_rng);
			if (all.size() > 80) all.resize(80);
			for (const auto& c : all)
				if (Blocked(a_pc, eye, c + RE::NiPoint3(0.0f, 0.0f, 60.0f))) return c;
			return std::nullopt;
		}

		// g_lock held. A body in the player's dungeon cell now; "" when made, else why not
		std::string PlaceInside(RE::PlayerCharacter* a_pc, RE::BGSLocation* a_dungeon)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
			auto* cell = a_pc->GetParentCell();
			if (!dh || !xmarker || !cell) return "no game";
			const auto at = InsideSpot(a_pc);
			if (!at) return fmt::format("no place on the navmesh {:.0f}-{:.0f} away out of sight in this cell", kInsideMin, kInsideMax);
			const float yaw = std::uniform_real_distribution<float>(0.0f, 6.2831853f)(g_rng);
			auto marker = dh->CreateReferenceAtLocation(xmarker, *at, RE::NiPoint3(0.0f, 0.0f, yaw), cell, nullptr, nullptr, nullptr, RE::ObjectRefHandle(), false, true).get();
			if (!marker) return "no marker made";
			const auto no = Make(marker.get(), a_dungeon);
			Visitors::Unmake(marker.get());
			return no;
		}
	}

	void LoadConfig()
	{
		Settings c;
		try {
			std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/guild.json");
			if (f) {
				auto j = nlohmann::json::parse(f, nullptr, true, true);
				if (j.contains("fallen")) {
					const auto& b = j.at("fallen");
					c.roadOneIn = std::max(0, b.value("roadOneIn", c.roadOneIn));
					c.dungeonOneIn = std::max(0, b.value("dungeonOneIn", c.dungeonOneIn));
				}
			}
		} catch (const std::exception& e) {
			SKSE::log::error("Fallen: guild.json: {}", e.what());
		}
		std::lock_guard l(g_lock);
		g_cfg = c;
		SKSE::log::info("Fallen: 1 road event in {} is a fallen adventurer, 1 dungeon entered in {} has a fresh body (0: never)", c.roadOneIn, c.dungeonOneIn);
	}

	bool RollRoad()
	{
		std::lock_guard l(g_lock);
		return OneIn(g_cfg.roadOneIn);
	}

	std::string OnRoad(RE::TESObjectREFR* a_marker)
	{
		std::lock_guard l(g_lock);
		if (!a_marker) return "no marker";
		return Make(a_marker, nullptr);
	}

	void OnDungeonEntered(RE::BGSLocation* a_dungeon)
	{
		std::lock_guard l(g_lock);
		if (!a_dungeon || Visitors::Percent() <= 0) return;   // (Random Adventurers 0%: no adventurers anywhere)
		if (!OneIn(g_cfg.dungeonOneIn)) return;
		g_pending = a_dungeon;
		g_pendingNo.clear();
		Note(fmt::format("{} entered: a fresh body once the player is inside", a_dungeon->GetFullName()));
	}

	void Beat()
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc || !pc->Is3DLoaded()) return;
		if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) return;
		auto* here = WhereIs(pc);
		std::erase_if(g_bodies, [&](Body& b) {
			auto a = b.actor.get();
			if (!a || a->IsDeleted() || a->IsDisabled()) return true;
			if (!b.killed) {
				if (a->IsDead()) {
					b.killed = true;
				} else if (a->Is3DLoaded()) {
					Kill(a.get());
					b.killed = true;
				} else if (Secs(b.made) > kLoadWait && !Seen(pc, a.get())) {
					Visitors::Unmake(a.get());
					Note(fmt::format("{:08X} never loaded: taken away", a->GetFormID()));
					return true;
				}
				return false;
			}
			if (Secs(b.made) < kGrace) return false;
			const bool gone = b.dungeon && !b.hall ? DungeonGone(pc, b, a.get()) : OutOfReach(pc, b, a.get(), false);
			if (gone) Visitors::Unmake(a.get());
			return gone;
		});
		if (!g_pending) return;
		if (!Under(here, g_pending)) {
			Note(g_pendingNo.empty() ? fmt::format("{} left before going in: no body", g_pending->GetFullName())
			                         : fmt::format("{} left: no body ({})", g_pending->GetFullName(), g_pendingNo));
			g_pending = nullptr;
			return;
		}
		// (entered by its outside part: the body waits until the player is in one of its cells)
		if (auto* cell = pc->GetParentCell(); !cell || cell->IsExteriorCell()) return;
		if (const auto no = PlaceInside(pc, g_pending); no.empty()) g_pending = nullptr;
		else if (no != g_pendingNo) {   // (tried every beat while inside: each new reason once)
			g_pendingNo = no;
			SKSE::log::debug("Fallen: not yet: {}", no);
		}
	}

	void OnGameLoaded()
	{
		std::lock_guard l(g_lock);
		g_bodies.clear();
		g_pending = nullptr;
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return;
		std::vector<RE::Actor*> found;
		{
			const auto& [map, lock] = RE::TESForm::GetAllForms();
			const RE::BSReadLockGuard rl{ lock.get() };
			if (map)
				for (auto& [id, form] : *map)
					if (id >= 0xFF000000)
						if (auto* a = form ? form->As<RE::Actor>() : nullptr; a && !a->IsDeleted() && !a->IsDisabled() && Visitors::StepOf(a) == kStep) found.push_back(a);
		}
		int kept = 0, gone = 0;
		for (auto* a : found) {
			Body b;
			b.actor = a->GetHandle();
			PlaceOf(b, a);
			// one in a dungeon: kept, its hour out of the dungeon counted from now (the co-save keeps no clock)
			if (b.dungeon && !b.hall) {
				b.outSince = Under(WhereIs(pc), b.dungeon) ? -1.0f : Hours();
			} else if (OutOfReach(pc, b, a, true)) {
				Visitors::Unmake(a);
				++gone;
				continue;
			}
			b.killed = a->IsDead();
			b.made = Clock::now() - std::chrono::seconds(60);
			g_bodies.push_back(b);
			++kept;
		}
		if (kept || gone) Note(fmt::format("from the save: {} kept (near the player, or in a dungeon until an hour out of it), {} taken away", kept, gone));
	}

	void Keep(RE::Actor* a_body)
	{
		if (!a_body || a_body->IsDeleted()) return;
		std::lock_guard l(g_lock);
		const auto h = a_body->GetHandle();
		if (std::ranges::any_of(g_bodies, [&](const Body& b) { return b.actor == h; })) return;
		Visitors::SetStepOf(a_body, kStep);
		Body b;
		b.actor = h;
		b.killed = true;
		PlaceOf(b, a_body);
		g_bodies.push_back(b);
		Note(fmt::format("{:08X} fell{}: the body stays until it is far and unseen", a_body->GetFormID(),
			b.hall ? " in the Guild Hall" : b.dungeon ? fmt::format(" in {}", b.dungeon->GetFullName()) : std::string()));
	}

	std::string DebugRoad()
	{
		SKSE::GetTaskInterface()->AddTask([] {
			const auto no = Roads::PlaceFallen();
			std::lock_guard l(g_lock);
			if (!no.empty()) Note("DevBench: none by the road: " + no);
		});
		return "queued: a fallen adventurer by the road ahead; DebugAdvFallenDescribe for the result";
	}

	std::string DebugDungeon()
	{
		SKSE::GetTaskInterface()->AddTask([] {
			std::lock_guard l(g_lock);
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* cell = pc ? pc->GetParentCell() : nullptr;
			if (!pc || !cell || cell->IsExteriorCell()) return Note("DevBench: not inside: a body goes in the dungeon cell the player is in");
			if (const auto no = PlaceInside(pc, DungeonOf(WhereIs(pc))); !no.empty()) Note("DevBench: none inside: " + no);
		});
		return "queued: a fresh body in this cell; DebugAdvFallenDescribe for the result";
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		auto*       pc = RE::PlayerCharacter::GetSingleton();
		std::string out = fmt::format("fallen: 1 road event in {}, 1 dungeon in {}; pending {}; {} body(ies); last: {}", g_cfg.roadOneIn, g_cfg.dungeonOneIn,
			g_pending ? g_pending->GetFullName() : "none", g_bodies.size(), g_last);
		for (auto& b : g_bodies)
			if (auto a = b.actor.get())
				out += fmt::format("\n  {:08X} {} {} {}, {:.0f} from the player", a->GetFormID(), a->GetDisplayFullName(), a->IsDead() ? "dead" : "alive",
					b.hall ? std::string("in the Guild Hall") : b.dungeon ? fmt::format("in {}", b.dungeon->GetFullName()) : std::string("outdoors"),
					pc && SamePlace(a.get(), pc) ? a->GetPosition().GetDistance(pc->GetPosition()) : -1.0f);
		return out;
	}
}
