// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#include "Roads.h"
#include "Visitors.h"
#include "hall/hall.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <random>
#include <vector>

namespace AG::Roads
{
	namespace
	{
		constexpr std::string_view kPlugin = "AdventurersGuild - Guild Hall.esp";
		// the hall plugin's AGHallRoadQuest (npcgen: the visiting adventurers' block, right after AGHallVisitor 0x9E0A): its
		// aliases 0 the leader, 1-3 the others, 4 where they are going
		constexpr RE::FormID    kRoadQuest = 0x009E0B, kVisitorBase = 0x009E0A, kFrontDoorOut = 0x0019C2;
		constexpr std::uint32_t kLeaderAlias = 0, kDestAlias = 4;
		// the step faction's ranks for the road (the hall's visit uses 1-8): the leader walks, the others follow, all stay there
		constexpr int kWalk = 9, kFollow = 10, kStay = 11;

		// how often: about one an hour of real time outdoors, never two within 20 minutes; counted in
		// real seconds spent travelling, so the timescale does not change it
		constexpr float kGap = 1200.0f;    // after one, this long outdoors before the next may come
		constexpr float kMean = 2400.0f;   // then a steady chance that averages one in this long
		// where they appear and when they go (skyrim-alife's numbers: 4,000-9,000 out, taken offline past 11,000)
		constexpr float kNear = 4000.0f, kFar = 9000.0f, kGone = 11000.0f;
		constexpr float kSight = 8000.0f;   // nearer than this and in the player's line of sight: seen, not taken away now
		constexpr float kCone = 70.0f;      // degrees either side of where the player and the camera face: in view
		constexpr float kArrive = 400.0f;
		// a new one is never taken away in his first seconds: his 3D is still loading (in a test: one taken away two
		// seconds after he was made, "not loaded"); skyrim-alife keeps 5 s. After kGrace one who has still not loaded is put on
		// his spot once (one who has loaded is already walking: putting him back undid his walk), and from kGrace + kRepair he
		// goes by the usual rule
		constexpr float kGrace = 10.0f, kRepair = 5.0f;

		// the inns (vanilla's LocTypeInn locations without Honeyside and the Lost Man's Reprieve, which carry the keyword and
		// are not inns), Skyrim.esm's IDs
		constexpr RE::FormID kInns[] = { 0x01CB8C, 0x01EB7C, 0x01EB96, 0x01F30E, 0x01F7CB, 0x01F86D, 0x01F883, 0x020008, 0x020054,
			0x020065, 0x0200A5, 0x0209EA, 0x0209F0, 0x020A02, 0x02247E, 0x0226AA, 0x05CA26 };
		constexpr float kHallRoads = 12288.0f;   // within three cells of the hall's front door: its roads, where some walk to it
		constexpr float kHoldKept = 8192.0f;     // the last hold read from a location holds within two cells of where it was read
		constexpr RE::FormID kTamriel = 0x00003C, kWEEnabled = 0x0B8EC1, kXMarker = 0x00003B, kCenterMarkerType = 0x01BDF1;

		struct Group
		{
			std::vector<RE::ActorHandle> who;   // [0] the leader
			RE::ObjectRefHandle          dest;
			bool                         hall = false;      // going to the Guild Hall's door (else an inn)
			bool                         arrived = false;
			bool                         checked = false;   // after the grace: are they where they were made, and loaded?
			std::chrono::steady_clock::time_point made = std::chrono::steady_clock::now();
			RE::NiPoint3                 at;
		};

		std::mutex                            g_lock;
		std::optional<Group>                  g_group;
		float                                 g_outdoors = 0.0f;   // seconds travelling since the last one came (or the game was loaded)
		bool                                  g_due = false;       // the chance came up: the next place found has one
		std::chrono::steady_clock::time_point g_last{};
		std::mt19937                          g_rng{ std::random_device{}() };

		template <class T>
		T* HallForm(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh && dh->LookupModByName(kPlugin) ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
		}
		RE::TESObjectREFR* HallRef(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* f = dh && dh->LookupModByName(kPlugin) ? dh->LookupForm(a_local, kPlugin) : nullptr;
			return f ? f->AsReference() : nullptr;
		}

		RE::BGSLocation* HoldOf(RE::BGSLocation* a_loc)
		{
			for (auto* l = a_loc; l; l = l->parentLoc)
				if (l->HasKeywordString("LocTypeHold")) return l;
			return nullptr;
		}
		// in a city, town, settlement or anyone's home (their own location or one it is part of)
		bool Settled(RE::BGSLocation* a_loc)
		{
			for (auto* l = a_loc; l; l = l->parentLoc)
				if (l->HasKeywordString("LocTypeCity") || l->HasKeywordString("LocTypeTown") || l->HasKeywordString("LocTypeSettlement") ||
					l->HasKeywordString("LocTypeHabitation"))
					return true;
			return false;
		}

		// an inn's center marker (the special ref vanilla's WERoad07 travels to), or its world marker
		RE::TESObjectREFR* CenterOf(RE::BGSLocation* a_loc)
		{
			for (auto& sr : a_loc->specialRefs)
				if (sr.type && sr.type->GetFormID() == kCenterMarkerType)
					if (auto* r = RE::TESForm::LookupByID<RE::TESObjectREFR>(sr.refData.refID)) return r;
			return a_loc->worldLocMarker.get().get();
		}

		// where they are going: an inn in the hold, or, on the hall's own roads, now and then the hall's front door
		std::pair<RE::TESObjectREFR*, bool> Destination(RE::BGSLocation* a_hold, const RE::NiPoint3& a_from)
		{
			std::vector<RE::TESObjectREFR*> inns;
			for (const auto id : kInns)
				if (auto* l = RE::TESForm::LookupByID<RE::BGSLocation>(id); l && HoldOf(l) == a_hold)
					if (auto* c = CenterOf(l); c && !c->IsDisabled()) inns.push_back(c);
			RE::TESObjectREFR* hall = nullptr;
			if (Hall::Standing())
				if (auto* d = HallRef(kFrontDoorOut); d && !d->IsDisabled() && d->GetPosition().GetDistance(a_from) < kHallRoads) hall = d;
			if (hall && (inns.empty() || std::uniform_int_distribution<int>(0, 1)(g_rng) == 0)) return { hall, true };
			if (inns.empty()) return { nullptr, false };
			return { inns[std::uniform_int_distribution<std::size_t>(0, inns.size() - 1)(g_rng)], false };
		}

		// where the player is: the game's current location, or the location of the cell they stand in
		RE::BGSLocation* WhereIs(RE::PlayerCharacter* a_pc)
		{
			if (auto* loc = a_pc->GetCurrentLocation()) return loc;
			auto* cell = a_pc->GetParentCell();
			return cell ? cell->GetLocation() : nullptr;
		}

		// The hold the player is in. Most of Skyrim's wilds have no location at all (10,214 of Tamriel's 11,186 outdoor cells,
		// two thirds of its road cells; vanilla's road encounters carry their hold on each trigger instead), so: the hold of
		// the player's location when there is one; else the last hold read so, while the player is within kHoldKept of where
		// it was read (out of a town onto its road); else the hold of the nearest place that has a world marker, listed once
		// (right for 85% of the outdoor cells whose hold is known; wrong ones are at hold borders, which vanilla does not draw)
		RE::BGSLocation*       g_lastHold = nullptr;
		RE::NiPoint3           g_lastHoldAt;
		struct Mark { RE::NiPoint3 at; RE::BGSLocation* hold; };
		const std::vector<Mark>& Marks()
		{
			static const std::vector<Mark> s = [] {
				std::vector<Mark> out;
				auto*             dh = RE::TESDataHandler::GetSingleton();
				if (!dh) return out;
				for (auto* l : dh->GetFormArray<RE::BGSLocation>()) {
					auto* hold = l ? HoldOf(l) : nullptr;
					auto  m = hold ? l->worldLocMarker.get() : nullptr;
					auto* ws = m ? m->GetWorldspace() : nullptr;
					if (ws && ws->GetFormID() == kTamriel) out.push_back({ m->GetPosition(), hold });
				}
				SKSE::log::info("Roads: {} places with a world marker to tell the hold by", out.size());
				return out;
			}();
			return s;
		}
		RE::BGSLocation* HoldHere(RE::PlayerCharacter* a_pc)
		{
			const auto here = a_pc->GetPosition();
			if (auto* h = HoldOf(WhereIs(a_pc))) {
				g_lastHold = h;
				g_lastHoldAt = here;
				return h;
			}
			if (g_lastHold && here.GetDistance(g_lastHoldAt) < kHoldKept) return g_lastHold;
			RE::BGSLocation* best = nullptr;
			float            bestD = 1e30f;
			for (const auto& m : Marks())
				if (const float d = here.GetDistance(m.at); d < bestD) {
					bestD = d;
					best = m.hold;
				}
			return best;
		}

		// out in Skyrim's wilds: outdoors in Tamriel, in a hold, not in a town or a settlement, not fighting, not seated (a
		// carriage's seat), and not where vanilla has its own road encounters turned off (WEEnabled 0: a carriage ride)

		bool Travelling(RE::PlayerCharacter* a_pc)
		{
			auto* cell = a_pc->GetParentCell();
			auto* ws = a_pc->GetWorldspace();
			if (!cell || !cell->IsExteriorCell() || !ws || ws->GetFormID() != kTamriel) return false;
			if (a_pc->IsInCombat() || a_pc->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) return false;
			if (auto* g = RE::TESForm::LookupByID<RE::TESGlobal>(kWEEnabled); g && g->value == 0.0f) return false;
			return HoldHere(a_pc) && !Settled(WhereIs(a_pc));
		}

		// the player sees them: near, and in line of sight
		bool Seen(RE::PlayerCharacter* a_pc, RE::Actor* a_actor)
		{
			if (!a_actor->Is3DLoaded() || a_actor->GetWorldspace() != a_pc->GetWorldspace()) return false;
			if (a_pc->GetPosition().GetDistance(a_actor->GetPosition()) > kSight) return false;
			bool unused = false;
			return a_pc->HasLineOfSight(a_actor, unused);
		}

		// degrees between a facing (a_fx, a_fy) and the way from a_from to a_to, on the ground
		float Off(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, float a_fx, float a_fy)
		{
			const float dx = a_to.x - a_from.x, dy = a_to.y - a_from.y;
			const float d = std::hypot(dx, dy), f = std::hypot(a_fx, a_fy);
			if (d < 1.0f || f < 1e-3f) return 0.0f;
			return std::acos(std::clamp((dx * a_fx + dy * a_fy) / (d * f), -1.0f, 1.0f)) * 57.29578f;
		}

		// something solid between the player's eyes and the point (a hill, a rock, a bend's trees): a ray in the line-of-sight
		// layer through the loaded world's Havok
		bool Blocked(RE::PlayerCharacter* a_pc, const RE::NiPoint3& a_eye, const RE::NiPoint3& a_to)
		{
			auto* cell = a_pc->GetParentCell();
			auto* world = cell ? cell->GetbhkWorld() : nullptr;
			if (!world) return false;
			auto       dir = a_to - a_eye;
			const auto len = dir.Length();
			if (len < 1.0f) return false;
			dir /= len;
			const auto  from = a_eye + dir * 60.0f;   // clear of the player's own body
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

		struct Spot
		{
			RE::NiPoint3       at;
			RE::TESObjectCELL* cell = nullptr;
		};

		// a place on the road: inside a navmesh triangle vanilla flags Preferred (its road pathing), in the loaded wilds,
		// 4,000-9,000 out, above any water, never in the player's view: ahead of them only where something hides it, else to
		// the side or behind, the nearest to ahead
		std::optional<Spot> FindSpot(RE::PlayerCharacter* a_pc)
		{
			using Flag = RE::BSNavmeshTriangle::TriangleFlag;
			const auto  me = a_pc->GetPosition();
			auto        eye = me;
			eye.z += 120.0f;
			const float h = a_pc->GetAngleZ();
			const float bx = std::sin(h), by = std::cos(h);
			float       cx = 0.0f, cy = 0.0f;
			if (auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->cameraRoot) {
				const auto& r = cam->cameraRoot->world.rotate;
				cx = r.entry[0][1];
				cy = r.entry[1][1];
			}
			std::vector<Spot> all;
			auto*             tes = RE::TES::GetSingleton();
			auto*             grid = tes ? tes->gridCells : nullptr;
			if (!grid || !grid->cells || grid->length >= 64) return std::nullopt;
			for (std::uint32_t gx = 0; gx < grid->length; ++gx)
				for (std::uint32_t gy = 0; gy < grid->length; ++gy) {
					auto* cell = grid->GetCell(gx, gy);
					if (!cell || !cell->IsExteriorCell() || !cell->IsAttached()) continue;
					auto& rd = cell->GetRuntimeData();
					if (!rd.navMeshes || rd.navMeshes->navMeshes.size() > 4096) continue;
					if (Settled(cell->GetLocation())) continue;
					const float water = cell->GetExteriorWaterHeight();
					for (auto& sp : rd.navMeshes->navMeshes) {
						auto* m = static_cast<RE::BSNavmesh*>(sp.get());
						if (!m) continue;
						const auto& V = m->vertices;
						const auto& T = m->triangles;
						if (V.size() > 200000 || T.size() > 200000 || (!V.empty() && !V.data()) || (!T.empty() && !T.data())) continue;
						for (const auto& t : T) {
							if (!t.triangleFlags.all(Flag::kPreferred) || t.triangleFlags.any(Flag::kDeleted, Flag::kOverlapping)) continue;
							if (t.vertices[0] >= V.size() || t.vertices[1] >= V.size() || t.vertices[2] >= V.size()) continue;
							const auto c = (V[t.vertices[0]].location + V[t.vertices[1]].location + V[t.vertices[2]].location) / 3.0f;
							const float d = std::hypot(c.x - me.x, c.y - me.y);
							if (d < kNear || d > kFar || std::abs(c.z - me.z) > 2000.0f || c.z < water + 20.0f) continue;
							all.push_back({ c, cell });
						}
					}
				}
			if (all.empty()) return std::nullopt;
			std::ranges::shuffle(all, g_rng);
			if (all.size() > 80) all.resize(80);
			std::optional<Spot> best;
			float               bestScore = 1e9f;
			for (const auto& s : all) {
				const float ob = Off(me, s.at, bx, by);
				const float oc = (cx != 0.0f || cy != 0.0f) ? Off(me, s.at, cx, cy) : ob;
				float       score;
				if (ob < kCone || oc < kCone) {
					if (!Blocked(a_pc, eye, s.at + RE::NiPoint3(0.0f, 0.0f, 100.0f))) continue;   // in view, and nothing hides it
					score = ob;                                                                   // ahead and hidden: the best
				} else {
					score = 100.0f + ob;   // out of view: the nearer to ahead the better
				}
				if (score < bestScore) {
					bestScore = score;
					best = s;
				}
			}
			return best;
		}

		// how many come: one, or rarely (one in eight) a party of two to four, as at the hall
		int Size()
		{
			return std::uniform_int_distribution<int>(1, 8)(g_rng) == 1 ? std::uniform_int_distribution<int>(2, 4)(g_rng) : 1;
		}

		// g_lock held. One (or a party) on the road; the count made
		int MakeGroup(int a_count, RE::PlayerCharacter* a_pc)
		{
			auto* quest = HallForm<RE::TESQuest>(kRoadQuest);
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
			if (!quest || !dh || !xmarker || !HallForm<RE::TESNPC>(kVisitorBase)) return 0;
			auto* hold = HoldHere(a_pc);
			auto [dest, hall] = Destination(hold, a_pc->GetPosition());
			if (!dest) return 0;
			const auto spot = FindSpot(a_pc);
			if (!spot) return 0;
			// placed from a marker made in the cell that holds the point, as alife does (an actor's own position set at once
			// does not hold; the hall's first visitor). Not persistent: a persistent marker lives in the
			// worldspace's persistent cell, and so did the one made at it (in a test: in "Wilderness", no package)
			auto marker = dh->CreateReferenceAtLocation(xmarker, spot->at, RE::NiPoint3(), spot->cell, spot->cell->GetRuntimeData().worldSpace,
				nullptr, nullptr, RE::ObjectRefHandle(), false, true).get();
			if (!marker) return 0;
			quest->ForceRefIntoAlias(kDestAlias, dest);
			Group g;
			g.dest = dest->GetHandle();
			g.hall = hall;
			g.at = spot->at;
			for (int i = 0; i < std::clamp(a_count, 1, 4); ++i) {
				auto* a = Visitors::Make(marker.get());
				if (!a) break;
				quest->ForceRefIntoAlias(static_cast<std::uint32_t>(i), a);
				Visitors::SetStepOf(a, i == 0 ? kWalk : kFollow);
				g.who.push_back(a->GetHandle());
			}
			Visitors::Unmake(marker.get());
			if (g.who.empty()) return 0;
			const auto n = static_cast<int>(g.who.size());
			SKSE::log::info("Roads: {} on the road at ({:.0f}, {:.0f}, {:.0f}), {:.0f} from the player, going to {:08X} ({})", n == 1 ? "an adventurer" : fmt::format("a party of {}", n),
				spot->at.x, spot->at.y, spot->at.z, spot->at.GetDistance(a_pc->GetPosition()), dest->GetFormID(), hall ? "the Guild Hall" : "an inn");
			g_group = std::move(g);
			return n;
		}

		// g_lock held. The group on the road: put right a beat after they were made, a new leader if theirs is gone, arrived,
		// or taken away once out of sight and out of the loaded area
		void Update(RE::PlayerCharacter* a_pc)
		{
			if (!g_group) return;
			auto& g = *g_group;
			auto*       quest = HallForm<RE::TESQuest>(kRoadQuest);
			const float age = std::chrono::duration<float>(std::chrono::steady_clock::now() - g.made).count();
			if (age < kGrace) return;
			const bool repair = !g.checked;
			for (auto& h : g.who) {
				auto a = h.get();
				if (!a || a->IsDeleted()) {
					h = {};
					continue;
				}
				// (alife's check) one who has not loaded, or did not come where he was made, is put there once, while nobody sees
				if (repair && !a->Is3DLoaded() && !Seen(a_pc, a.get())) {
					SKSE::log::info("Roads: {:08X} put on his spot (not loaded)", a->GetFormID());
					a->SetPosition(g.at, true);
					a->EvaluatePackage(true, false);
				}
				if (age < kGrace + kRepair) continue;
				const bool away = !a->Is3DLoaded() || a->GetWorldspace() != a_pc->GetWorldspace() || a->GetParentCell() == nullptr ||
				                 a->GetPosition().GetDistance(a_pc->GetPosition()) > kGone;
				if (away && !Seen(a_pc, a.get())) {
					Visitors::Unmake(a.get());
					h = {};
				}
			}
			g.checked = true;
			if (age < kGrace + kRepair) return;
			std::erase_if(g.who, [](const RE::ActorHandle& h) { return !h; });
			if (g.who.empty()) {
				SKSE::log::info("Roads: the road's adventurers gone");
				g_group.reset();
				return;
			}
			// the leader dead or gone: the first of the others living leads on
			const auto alive = std::ranges::find_if(g.who, [](const RE::ActorHandle& h) { auto a = h.get(); return a && !a->IsDead(); });
			if (alive == g.who.end()) return;   // only bodies left: they go when out of sight
			if (alive != g.who.begin()) {
				std::iter_swap(g.who.begin(), alive);
				if (auto a = g.who.front().get(); a && quest) {
					quest->ForceRefIntoAlias(kLeaderAlias, a.get());
					Visitors::SetStepOf(a.get(), g.arrived ? kStay : kWalk);
					for (auto& o : g.who)
						if (auto b = o.get(); b && b != a && !b->IsDead()) b->EvaluatePackage(true, false);
				}
			}
			auto leader = g.who.front().get();
			auto dest = g.dest.get();
			if (g.arrived || !leader || !dest) return;
			auto* lc = leader->GetParentCell();
			auto* dc = dest->GetParentCell();
			const bool there = lc && dc && (lc == dc || (lc->IsExteriorCell() && dc->IsExteriorCell() && leader->GetWorldspace() == dest->GetWorldspace())) &&
			                   leader->GetPosition().GetDistance(dest->GetPosition()) < kArrive;
			if (!there) return;
			if (g.hall) {
				// at the hall's door: in they go, with the door's sound (the hall's own visitors are made inside, at its door)
				if (auto* door = dest->GetBaseObject() ? dest->GetBaseObject()->As<RE::TESObjectDOOR>() : nullptr; door && door->openSound)
					if (auto* m = RE::BSAudioManager::GetSingleton()) {
						RE::BSSoundHandle s;
						if (m->GetSoundHandle(s, door->openSound)) {
							s.SetPosition(dest->GetPosition());
							s.Play();
						}
					}
				for (auto& h : g.who)
					if (auto a = h.get()) Visitors::Unmake(a.get());
				SKSE::log::info("Roads: the road's adventurers went in at the Guild Hall's door");
				g_group.reset();
				return;
			}
			g.arrived = true;
			for (auto& h : g.who)
				if (auto a = h.get(); a && !a->IsDead()) Visitors::SetStepOf(a.get(), kStay);
			SKSE::log::info("Roads: the road's adventurers reached the inn ({:08X})", dest->GetFormID());
		}
	}

	void Tick()
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc || !pc->Is3DLoaded() || !HallForm<RE::TESQuest>(kRoadQuest)) return;
		const auto now = std::chrono::steady_clock::now();
		float      dt = g_last == std::chrono::steady_clock::time_point{} ? 0.0f : std::chrono::duration<float>(now - g_last).count();
		g_last = now;
		dt = std::min(dt, 10.0f);
		if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) dt = 0.0f;
		Update(pc);
		if (g_group || !Travelling(pc)) return;
		g_outdoors += dt;
		if (g_outdoors < kGap) return;
		if (!g_due && std::uniform_real_distribution<float>(0.0f, 1.0f)(g_rng) >= dt / kMean) return;
		g_due = true;   // from here, the first beat with a place on the road and somewhere to go
		if (MakeGroup(Size(), pc) > 0) {
			g_due = false;
			g_outdoors = 0.0f;
		}
	}

	void OnGameLoaded()
	{
		std::lock_guard l(g_lock);
		g_group.reset();
		g_outdoors = 0.0f;
		g_due = false;
		g_lastHold = nullptr;   // not carried across a load
		auto* visitor = HallForm<RE::TESFaction>(0x009E00);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!visitor || !pc) return;
		std::vector<RE::Actor*> found;
		{
			const auto& [map, lock] = RE::TESForm::GetAllForms();
			const RE::BSReadLockGuard g{ lock.get() };
			if (map)
				for (auto& [id, form] : *map)
					if (id >= 0xFF000000)
						// (a disabled one was taken away before the save: Visitors::OnGameLoaded deletes it)
						if (auto* a = form ? form->As<RE::Actor>() : nullptr; a && !a->IsDeleted() && !a->IsDisabled() && a->GetFactionRank(visitor, false) >= 0) {
							const int step = Visitors::StepOf(a);
							if (step >= kWalk && step <= kStay) found.push_back(a);
						}
		}
		// those near the player go on with their walk (the quest's aliases are in the save); the rest are taken away
		Group g;
		for (auto* a : found) {
			const bool close = a->GetWorldspace() == pc->GetWorldspace() && a->GetPosition().GetDistance(pc->GetPosition()) < kGone;
			if (!close) {
				Visitors::Unmake(a);
				continue;
			}
			if (Visitors::StepOf(a) == kFollow) g.who.push_back(a->GetHandle());
			else g.who.insert(g.who.begin(), a->GetHandle());
			if (Visitors::StepOf(a) == kStay) g.arrived = true;
		}
		if (g.who.empty()) return;
		if (auto* quest = HallForm<RE::TESQuest>(kRoadQuest); quest && kDestAlias < quest->aliases.size())
			if (auto* ra = skyrim_cast<RE::BGSRefAlias*>(quest->aliases[kDestAlias]))
				if (auto* d = ra->GetReference()) {
					g.dest = d->GetHandle();
					g.hall = d == HallRef(kFrontDoorOut);
				}
		g.checked = true;
		if (auto a = g.who.front().get()) g.at = a->GetPosition();
		SKSE::log::info("Roads: {} road adventurer(s) taken up again from the save", g.who.size());
		g_group = std::move(g);
	}

	int Meet(int a_count)
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc || g_group) return 0;
		return MakeGroup(a_count, pc);
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		std::string out = fmt::format("travelling {}, outdoors {:.0f}s of {:.0f}, due {}", pc && Travelling(pc), g_outdoors, kGap, g_due);
		if (!g_group) return out + "; nobody on the road";
		const auto& g = *g_group;
		out += fmt::format("; {} on the road, going to {:08X} ({}), {}", g.who.size(), g.dest.get() ? g.dest.get()->GetFormID() : 0u,
			g.hall ? "the hall" : "an inn", g.arrived ? "arrived" : "walking");
		for (auto& h : g.who)
			if (auto a = h.get())
				out += fmt::format("; {:08X} {} step {} at {:.0f} from the player", a->GetFormID(), a->GetDisplayFullName(), Visitors::StepOf(a.get()),
					pc ? a->GetPosition().GetDistance(pc->GetPosition()) : 0.0f);
		return out;
	}
}
