// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#include "Roads.h"
#include "Fallen.h"
#include "NamedParties.h"
#include "RankCore.h"
#include "Rescue.h"
#include "SoundPosition.h"
#include "TagAlong.h"
#include "Visitors.h"
#include "Walk.h"
#include "hall/hall.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>
#include <random>
#include <set>
#include <vector>

// CommonLib(VR) only declares the trigger-enter event; its layout as CommonLibSSE-NG defines it: the trigger, then the one
// who walked into it
namespace RE
{
	struct TESTriggerEnterEvent
	{
		NiPointer<TESObjectREFR> caster;  // 00 the trigger
		NiPointer<TESObjectREFR> target;  // 08 the one entering
	};
	static_assert(sizeof(TESTriggerEnterEvent) == 0x10);
}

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

		// how often, two ways, one group at a time. A roll every 30 seconds of real time travelling the wilds, its chance 3%
		// for each minute since the last one came (one in about five minutes on average: few in the first minutes, most by
		// the eighth; counted in real seconds, so the timescale does not change it; a load does not start it again). And
		// vanilla's own road encounters' triggers: walking into one (WETrigger, a road one) brings ours one time in four
		constexpr float kRollEvery = 30.0f;
		constexpr float kPercentPerMinute = 3.0f;
		constexpr float kTriggerPercent = 25.0f;
		constexpr RE::FormID kWETrigger = 0x04A5EE;   // Skyrim.esm WETrigger (WETriggerScript; RoadEncounter on the road's)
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
		constexpr int   kDoorWait = 24;   // beats (about two minutes) a group waits at the hall's door before the wait is logged, once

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
			bool                         entering = false;  // the leader at the hall's door: all go in together, once nothing holds any
			int                          waited = 0;        // beats they have waited at the door since
			std::chrono::steady_clock::time_point made = std::chrono::steady_clock::now();
			RE::NiPoint3                 at;
			// the walk's headway: where the leader last moved kHeadway on from, and when; said once when it stalls
			RE::NiPoint3                          movedFrom;
			std::chrono::steady_clock::time_point movedAt = std::chrono::steady_clock::now();
			bool                                  stallSaid = false;
		};
		constexpr float kHeadway = 256.0f;
		constexpr auto  kStall = std::chrono::seconds(120);   // loaded and no headway for this long: said once in the log

		// ForceRefIntoAlias, read back (the engine's call returns nothing): a ref not in its alias has no package from the quest
		void ForceAlias(RE::TESQuest* a_quest, std::uint32_t a_alias, RE::TESObjectREFR* a_ref)
		{
			a_quest->ForceRefIntoAlias(a_alias, a_ref);
			if (a_quest->GetAliasedRef(a_alias).get().get() != a_ref)
				SKSE::log::warn("Roads: {:08X} not in alias {} of {:08X} after ForceRefIntoAlias (the quest {}running)", a_ref ? a_ref->GetFormID() : 0u, a_alias,
					a_quest->GetFormID(), a_quest->IsRunning() ? "" : "not ");
		}

		// for the log: each one made, "FF001234 level 30 rank C, Arrogant, trades C's wares; ..."
		std::string Who(const std::vector<RE::Actor*>& a_made)
		{
			std::string out;
			for (auto* a : a_made) out += fmt::format("{}{:08X} {}", out.empty() ? "" : "; ", a->GetFormID(), Visitors::Brief(a));
			return out;
		}

		std::mutex                            g_lock;
		std::optional<Group>                  g_group;
		float                                 g_outdoors = 0.0f;   // seconds travelling since the last one came (kept across a load)
		float                                 g_sinceRoll = 0.0f;  // seconds travelling since the last roll
		bool                                  g_due = false;       // a roll or a trigger's chance came up: the next place found has one
		bool                                  g_dueFallen = false; // ... and it is a fallen adventurer by the road, not a group
		std::set<std::string>                 g_dueWhy;            // why the one due has not come yet, each said once in the log (each beat tries again)
		// what comes when one is due: first offered to the named parties (NamedParties::Tick, on the same beat, after this
		// one), then, declined or unanswered, a fallen adventurer or a group
		enum class Offer { kNone, kAsked, kDecided };
		Offer                                 g_offer = Offer::kNone;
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

		// every navmesh triangle of the loaded wilds (exterior, attached, not in a town or a settlement), above any water and
		// not deleted or overlapping, handed to a_f with its centre, its cell, whether vanilla flags it Preferred (its road
		// pathing), and its walking distance from the player (Walk; Walk::kNone when there is no way there)
		template <class F>
		void Triangles(F&& a_f)
		{
			using Flag = RE::BSNavmeshTriangle::TriangleFlag;
			auto* tes = RE::TES::GetSingleton();
			auto* grid = tes ? tes->gridCells : nullptr;
			if (!grid || !grid->cells || grid->length >= 64) return;
			for (std::uint32_t gx = 0; gx < grid->length; ++gx)
				for (std::uint32_t gy = 0; gy < grid->length; ++gy) {
					auto* cell = grid->GetCell(gx, gy);
					if (!cell || !cell->IsExteriorCell() || !cell->IsAttached()) continue;
					auto& rd = cell->GetRuntimeData();
					if (!rd.navMeshes || rd.navMeshes->navMeshes.size() > 4096) continue;
					if (Settled(cell->GetLocation())) continue;
					const float water = cell->GetExteriorWaterHeight();
					for (auto& sp : rd.navMeshes->navMeshes) {
						if (!sp) continue;
						auto*       m = static_cast<RE::BSNavmesh*>(sp.get());
						const auto  id = sp->GetFormID();
						const auto& V = m->vertices;
						const auto& T = m->triangles;
						if (V.size() > 200000 || T.size() > 200000 || (!V.empty() && !V.data()) || (!T.empty() && !T.data())) continue;
						for (std::uint32_t i = 0; i < T.size(); ++i) {
							const auto& t = T[i];
							if (t.triangleFlags.any(Flag::kDeleted, Flag::kOverlapping)) continue;
							if (t.vertices[0] >= V.size() || t.vertices[1] >= V.size() || t.vertices[2] >= V.size()) continue;
							const auto c = (V[t.vertices[0]].location + V[t.vertices[1]].location + V[t.vertices[2]].location) / 3.0f;
							if (c.z < water + 20.0f) continue;
							a_f(c, cell, t.triangleFlags.all(Flag::kPreferred), [id, i] { return Walk::FromPlayer(id, i); });
						}
					}
				}
		}

		// of the places given, one never in the player's view: ahead of them only where something hides it, else to the side
		// or behind, the nearest to ahead
		std::optional<Spot> OutOfView(RE::PlayerCharacter* a_pc, std::vector<Spot> a_all)
		{
			if (a_all.empty()) return std::nullopt;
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
			auto& all = a_all;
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

		// a place on the road: inside a navmesh triangle vanilla flags Preferred (its road pathing), in the loaded wilds,
		// 4,000-9,000 out on foot (or a_min-a_max) and no long way round (Walk::Within), never in the player's view. By the
		// walk, not the straight line: a road across a river and up a cliff was picked by the straight line (Walk.h)
		std::optional<Spot> FindSpot(RE::PlayerCharacter* a_pc, float a_min = kNear, float a_max = kFar)
		{
			const auto        me = a_pc->GetPosition();
			std::vector<Spot> all;
			Triangles([&](const RE::NiPoint3& c, RE::TESObjectCELL* cell, bool preferred, auto&& walk) {
				if (!preferred || std::hypot(c.x - me.x, c.y - me.y) > a_max || std::abs(c.z - me.z) > 2000.0f) return;
				if (const float w = walk(); w >= a_min && w <= a_max && Walk::Within(c, w)) all.push_back({ c, cell });
			});
			return OutOfView(a_pc, std::move(all));
		}

		// near a place found, on the ground: a_min to a_max from it, within 1,000 in height; on the road (Preferred) or off it;
		// no long way round from the player on foot (Walk::Within). Out of the player's view as FindSpot's
		std::optional<Spot> NearSpot(RE::PlayerCharacter* a_pc, const Spot& a_from, float a_min, float a_max, bool a_road)
		{
			std::vector<Spot> all;
			Triangles([&](const RE::NiPoint3& c, RE::TESObjectCELL* cell, bool preferred, auto&& walk) {
				const float d = std::hypot(c.x - a_from.at.x, c.y - a_from.at.y);
				if (preferred == a_road && d >= a_min && d <= a_max && std::abs(c.z - a_from.at.z) <= 1000.0f && Walk::Within(c, walk())) all.push_back({ c, cell });
			});
			return OutOfView(a_pc, std::move(all));
		}
		// a party in trouble's attackers: on the same road, 400-800 from the group, the two sides facing each other (a standoff)
		constexpr float kFoesMin = 400.0f, kFoesMax = 800.0f;
		// a fallen adventurer by the road: off the road's own triangles, 250-700 from a place on it. Vanilla's WE100 lays its
		// body at its SceneCenterMarker (ref type 04A5FE); Tamriel's such markers with a road within 3072 lie from the nearest
		// preferred-path triangle's centre p25 277, median 572, p75 704 (n=85): the middle half, 277 read as about 250 since
		// a centre overstates by up to half a triangle
		constexpr float kRoadsideMin = 250.0f, kRoadsideMax = 700.0f;

		// how many come: one, or (the same share as at the hall) a party of two to four
		int Size()
		{
			return std::uniform_int_distribution<int>(0, 99)(g_rng) < Visitors::PartyPercent() ? std::uniform_int_distribution<int>(2, 4)(g_rng) : 1;
		}

		// g_lock held. One (or a party) on the road; the count made. A party whose leader is Friendly or Coin-minded may be on
		// its way to a dungeon nearby instead (TagAlong's setting): then TagAlong takes them. a_tag (DevBench, MeetTag): a
		// party made for the tag-along, its leader's temperament a_tag (0, 1; -1 as rolled, Friendly when neither), no inn
		// needed; a_why says why none was made. Before any of that, a group may be in trouble (Rescue.cpp, its setting): rolled
		// before the group is made, so a group in trouble is never more than one rank above the player (by the player's
		// level, the scale the group's ranks are drawn on); its attackers placed near it on the road, and Rescue takes them
		// all. a_trouble (DevBench, MeetTrouble): this group is in trouble, its attackers of that kind (-1 any); a_rank: its
		// leader at that rank (-1 drawn as above)
		// a_challenge (DevBench, MeetChallenger): a group for a challenge, never in trouble or for the tag-along, its leader
		// at a_rank (-1 drawn). DevBench's party in trouble (a_trouble set) is placed at the near end of the road's own
		// distances (kNear-kTestFar), so its standoff runs as for any; DevBench's challenger nearer (kChallengeMin-
		// kChallengeMax), out of sight but within reach of the meeting before its road takes it away (at kNear and beyond
		// one walking off to its inn was taken away unmet)
		constexpr int   kNoTag = -2, kRollTrouble = -3;
		constexpr float kTestFar = kNear + 2000.0f, kChallengeMin = 1500.0f, kChallengeMax = 3500.0f;
		int MakeGroup(int a_count, RE::PlayerCharacter* a_pc, int a_tag = kNoTag, std::string* a_why = nullptr, int a_trouble = kRollTrouble, int a_rank = -1,
			bool a_challenge = false)
		{
			auto why = [&](std::string_view a_w) {
				if (a_why) *a_why = a_w;
				return 0;
			};
			auto* quest = HallForm<RE::TESQuest>(kRoadQuest);
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
			if (!quest || !dh || !xmarker || !HallForm<RE::TESNPC>(kVisitorBase)) return why("no road records in the hall's plugin");
			const bool tag = a_tag != kNoTag;
			const bool forcedTrouble = a_trouble != kRollTrouble;
			auto* hold = HoldHere(a_pc);
			if (tag && !hold) return why("not in a hold");
			auto [dest, hall] = tag ? std::pair<RE::TESObjectREFR*, bool>{ nullptr, false } : Destination(hold, a_pc->GetPosition());
			if (!dest && !tag) return why("no inn to go to");
			const auto spot = a_challenge ? FindSpot(a_pc, kChallengeMin, kChallengeMax) : forcedTrouble ? FindSpot(a_pc, kNear, kTestFar) : FindSpot(a_pc);
			if (!spot) return why("no place on a road out of sight and in reach on foot (outdoors, in the loaded wilds)");
			// placed from a marker made in the cell that holds the point, as alife does (an actor's own position set at once
			// does not hold; the hall's first visitor). Not persistent: a persistent marker lives in the
			// worldspace's persistent cell, and so did the one made at it (in a test: in "Wilderness", no package)
			auto marker = dh->CreateReferenceAtLocation(xmarker, spot->at, RE::NiPoint3(), spot->cell, spot->cell->GetRuntimeData().worldSpace,
				nullptr, nullptr, RE::ObjectRefHandle(), false, true).get();
			if (!marker) return why("no marker made");
			std::vector<RE::Actor*> made;
			std::string noTrouble = tag ? "a tag-along's party" : a_challenge ? "a challenger" : "", noTag;
			const bool trouble = !tag && !a_challenge && (forcedTrouble || Rescue::Roll(&noTrouble));
			// the leader from the whole rank band (in trouble: at most one rank above the player; DevBench: at a_rank); the
			// crew at or below the leader's rank
			int cap = trouble ? std::min(4, std::max(0, FromLevel(a_pc->GetLevel())) + 1) : 4;
			int low = 0;
			if ((trouble || a_challenge) && a_rank >= 0) cap = low = std::clamp(a_rank, 0, 4);
			for (int i = 0; i < std::clamp(a_count, tag ? 2 : 1, 4); ++i) {
				auto* a = Visitors::Make(marker.get(), cap, i == 0 ? low : 0);
				if (!a) break;
				if (i == 0) cap = FromLevel(a->GetLevel());
				made.push_back(a);
			}
			Visitors::Unmake(marker.get());
			if (made.empty()) return why("nobody made");
			Visitors::NameParty(made);   // (a party of two or more: on the road, in trouble or for the tag-along alike)
			const auto n = static_cast<int>(made.size());
			if (trouble) {
				// the attackers' marker: on the road near the group, facing them; the group turned to face it
				std::string no = "no place for the attackers on the road near them, out of sight";
				if (const auto foes = NearSpot(a_pc, *spot, kFoesMin, kFoesMax, true)) {
					const float yaw = std::atan2(foes->at.x - spot->at.x, foes->at.y - spot->at.y);
					auto foeMarker = dh->CreateReferenceAtLocation(xmarker, foes->at, RE::NiPoint3(0.0f, 0.0f, yaw + 3.14159265f), foes->cell,
						foes->cell->GetRuntimeData().worldSpace, nullptr, nullptr, RE::ObjectRefHandle(), false, true).get();
					if (foeMarker) {
						for (auto* a : made) a->SetAngle(RE::NiPoint3(0.0f, 0.0f, yaw));
						// (Rescue keeps the marker until its attackers are placed there, then takes it away)
						no = Rescue::Take(made, hold, foeMarker.get(), forcedTrouble ? a_trouble : -1);
						if (!no.empty()) Visitors::Unmake(foeMarker.get());
					} else {
						no = "no marker made for the attackers";
					}
				}
				if (no.empty()) {
					SKSE::log::info("Roads: {} in trouble on the road at ({:.0f}, {:.0f}, {:.0f}), {:.0f} from the player: {}", n == 1 ? "an adventurer" : fmt::format("a party of {}", n),
						spot->at.x, spot->at.y, spot->at.z, spot->at.GetDistance(a_pc->GetPosition()), Who(made));
					return n;
				}
				if (forcedTrouble || !dest) {
					for (auto* a : made) Visitors::Unmake(a);
					return why(no);
				}
				SKSE::log::info("Roads: a group in trouble, but {}: they go on as any", no);
				noTrouble = no;
			}
			if (tag && n >= 2) {
				int t = a_tag;
				if (t != 0 && t != 1) t = Visitors::Temper(made.front());
				Visitors::DebugSetTemper(made.front(), t == 0 || t == 1 ? t : 0);
			}
			if (n < 2) noTag = "alone";
			else if (a_challenge) noTag = "a challenger";
			if (n >= 2 && (tag || (!a_challenge && TagAlong::Roll(made.front(), &noTag)))) {
				const auto no = TagAlong::Take(made, hold);
				if (no.empty()) {
					SKSE::log::info("Roads: a party of {} on the road at ({:.0f}, {:.0f}, {:.0f}), {:.0f} from the player, on its way to a dungeon (tag along): {}", n,
						spot->at.x, spot->at.y, spot->at.z, spot->at.GetDistance(a_pc->GetPosition()), Who(made));
					return n;
				}
				if (tag) {
					for (auto* a : made) Visitors::Unmake(a);
					return why(no);
				}
				SKSE::log::info("Roads: a party for the tag-along, but {}: they go to an inn", no);
				noTag = no;
			}
			if (tag) {
				for (auto* a : made) Visitors::Unmake(a);
				return why("only one made");
			}
			ForceAlias(quest, kDestAlias, dest);
			Group g;
			g.dest = dest->GetHandle();
			g.hall = hall;
			g.at = spot->at;
			for (std::size_t i = 0; i < made.size(); ++i) {
				ForceAlias(quest, static_cast<std::uint32_t>(i), made[i]);
				Visitors::SetStepOf(made[i], i == 0 ? kWalk : kFollow);
				g.who.push_back(made[i]->GetHandle());
			}
			SKSE::log::info("Roads: {} on the road at ({:.0f}, {:.0f}, {:.0f}), {:.0f} from the player, going to {:08X} ({}); no trouble: {}; no tag-along: {}: {}",
				n == 1 ? "an adventurer" : fmt::format("a party of {}", n), spot->at.x, spot->at.y, spot->at.z, spot->at.GetDistance(a_pc->GetPosition()), dest->GetFormID(),
				hall ? "the Guild Hall" : "an inn", noTrouble.empty() ? "-" : noTrouble, noTag.empty() ? "-" : noTag, Who(made));
			g_group = std::move(g);
			return n;
		}

		// g_lock held. A fallen adventurer by the road (Fallen.cpp), as vanilla's WE100 lays its dead treasure hunter at a scene
		// marker by the road: beside a place on the road found as a group's is (ahead, out of sight), else on it; "" when made,
		// else why not
		std::string MakeFallen(RE::PlayerCharacter* a_pc)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
			if (!dh || !xmarker || !HallForm<RE::TESNPC>(kVisitorBase)) return "no road records in the hall's plugin";
			const auto road = FindSpot(a_pc);
			if (!road) return "no place on a road out of sight (outdoors, in the loaded wilds)";
			const auto at = NearSpot(a_pc, *road, kRoadsideMin, kRoadsideMax, false).value_or(*road);
			const float yaw = std::uniform_real_distribution<float>(0.0f, 6.2831853f)(g_rng);
			auto marker = dh->CreateReferenceAtLocation(xmarker, at.at, RE::NiPoint3(0.0f, 0.0f, yaw), at.cell, at.cell->GetRuntimeData().worldSpace, nullptr, nullptr,
				RE::ObjectRefHandle(), false, true).get();
			if (!marker) return "no marker made";
			const auto no = Fallen::OnRoad(marker.get());
			Visitors::Unmake(marker.get());
			if (no.empty())   // (Fallen's own line says who and where)
				SKSE::log::debug("Roads: a fallen adventurer by the road at ({:.0f}, {:.0f}, {:.0f}), {:.0f} from the player{}", at.at.x, at.at.y, at.at.z,
					at.at.GetDistance(a_pc->GetPosition()), at.at == road->at ? " (on the road: no place beside it)" : "");
			return no;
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
			int        put = 0;   // (one line for the group, below)
			// the leader as the beat found them: one dead or gone is dropped below, so the lead is passed on by this, not by
			// where the first living stands (as Rescue and TagAlong do)
			const RE::ActorHandle wasLead = g.who.empty() ? RE::ActorHandle{} : g.who.front();
			for (auto& h : g.who) {
				auto a = h.get();
				if (!a || a->IsDeleted()) {
					h = {};
					continue;
				}
				if (a->IsDead()) {   // a body: lootable until it is far and unseen (Fallen.cpp)
					Fallen::Keep(a.get());
					h = {};
					continue;
				}
				// (alife's check) one who has not loaded, or did not come where he was made, is put there once, while nobody sees
				if (repair && !a->Is3DLoaded() && !Seen(a_pc, a.get())) {
					++put;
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
			if (put) SKSE::log::info("Roads: {} of the road's adventurers put on their spot (not loaded)", put);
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
			if (alive == g.who.end()) return;   // (none living: a body is Fallen.cpp's)
			if (alive != g.who.begin() || g.who.front() != wasLead) {
				std::iter_swap(g.who.begin(), alive);
				SKSE::log::info("Roads: the road's leader dead or gone: {:08X} leads on", g.who.front().get() ? g.who.front().get()->GetFormID() : 0u);
				if (auto a = g.who.front().get(); a) Visitors::LeadParty(a.get());   // (the party's own lead and its title too, on a death)
				if (auto a = g.who.front().get(); a && quest) {
					ForceAlias(quest, kLeaderAlias, a.get());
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
			if (!there && !g.entering) {
				// the walk: one stalled while loaded (a package with nowhere to go, a door or a cliff in the way) is said once
				const auto now = std::chrono::steady_clock::now();
				if (!leader->Is3DLoaded() || leader->GetPosition().GetDistance(g.movedFrom) >= kHeadway) {
					g.movedFrom = leader->GetPosition();
					g.movedAt = now;
				} else if (!g.stallSaid && now - g.movedAt >= kStall) {
					g.stallSaid = true;
					const auto* pkg = leader->GetCurrentPackage();
					SKSE::log::warn("Roads: the road's adventurers have made no headway for {} s: the leader {:08X} at ({:.0f}, {:.0f}, {:.0f}) in {:08X}, {:.0f} from {:08X}, package {:08X}{}",
						kStall.count(), leader->GetFormID(), leader->GetPositionX(), leader->GetPositionY(), leader->GetPositionZ(),
						leader->GetParentCell() ? leader->GetParentCell()->GetFormID() : 0u, leader->GetPosition().GetDistance(dest->GetPosition()), dest->GetFormID(),
						pkg ? pkg->GetFormID() : 0u, leader->IsInCombat() ? " (in combat)" : "");
				}
				return;
			}
			if (g.hall) {
				// at the hall's door: in they go together, with the door's sound (the hall's own visitors are made inside, at its
				// door). The others stop following first and stand about the door (kStay; their slots have no walk, and with no
				// package the game's default walks them back to where they were made): a follow package aimed at the leader holds
				// him (Visitors::WaitsOn), which left him alone at the door a beat after them. All go on the first beat that
				// nothing holds any of them
				if (!g.entering) {
					g.entering = true;
					bool others = false;   // (one alone goes in now, as before, if nothing holds him)
					for (auto& h : g.who)
						if (auto a = h.get(); a && a.get() != leader.get()) {
							Visitors::SetStepOf(a.get(), kStay);
							others = true;
						}
					if (others) return;
				}
				for (auto& h : g.who)
					if (auto a = h.get())
						if (const auto on = Visitors::WaitsOn(a.get()); !on.empty()) {
							if (++g.waited == kDoorWait)
								SKSE::log::warn("Roads: the road's adventurers have waited {} beats at the Guild Hall's door: {:08X} {}", g.waited, a->GetFormID(), on);
							return;
						}
				if (auto* door = dest->GetBaseObject() ? dest->GetBaseObject()->As<RE::TESObjectDOOR>() : nullptr; door && door->openSound)
					if (auto* m = RE::BSAudioManager::GetSingleton()) {
						RE::BSSoundHandle s;
						if (m->GetSoundHandle(s, door->openSound)) {
							SetSoundPosition(s, dest->GetPosition());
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

	namespace
	{
		// vanilla's road encounter triggers: the player walking into one (TESTriggerEnterEvent, on the game thread) is kept,
		// and the next beat decides (under the road's lock)
		std::atomic<std::uint32_t> g_triggerHit{ 0 };   // the trigger's FormID, 0 none

		struct TriggerSink : RE::BSTEventSink<RE::TESTriggerEnterEvent>
		{
			static TriggerSink* Get() { static TriggerSink s; return &s; }
			RE::BSEventNotifyControl ProcessEvent(const RE::TESTriggerEnterEvent* a_e, RE::BSTEventSource<RE::TESTriggerEnterEvent>*) override
			{
				if (!a_e || !a_e->caster || !a_e->target || !a_e->target->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
				auto* base = a_e->caster->GetBaseObject();
				if (base && base->GetFormID() == kWETrigger) g_triggerHit = a_e->caster->GetFormID();
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// a WETrigger that is a road encounter's (its WETriggerScript's RoadEncounter, set on the placed trigger)
		bool RoadTrigger(RE::TESObjectREFR* a_trigger)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!policy || !a_trigger) return false;
			const auto handle = policy->GetHandleForObject(a_trigger->GetFormType(), a_trigger);
			RE::BSTSmartPointer<RE::BSScript::Object> obj;
			if (handle == policy->EmptyHandle() || !vm->FindBoundObject(handle, "WETriggerScript", obj) || !obj) return false;
			const auto* v = obj->GetProperty("RoadEncounter");
			return v && v->IsBool() && v->GetBool();
		}

	// g_lock held. One is due: offered first to the named parties
	void Due()
	{
		g_due = true;
		g_offer = Offer::kAsked;
		g_dueFallen = false;
		g_dueWhy.clear();
	}

	// g_lock held. One came (a group, a fallen adventurer or a named party): the odds start low again
	void Came()
	{
		g_due = false;
		g_offer = Offer::kNone;
		g_dueFallen = false;
		g_outdoors = 0.0f;
		g_sinceRoll = 0.0f;
	}

	// g_lock held. Not a named party this time: a fallen adventurer or a group, decided once
	void Decide()
	{
		g_offer = Offer::kDecided;
		g_dueFallen = Fallen::RollRoad();
	}

	// g_lock held. A road trigger walked into: one time in four (scaled by Random Adventurers) ours come, unless a group of
	// ours is out already
	void WatchTriggers()
	{
		static bool sink = [] {
			if (auto* h = RE::ScriptEventSourceHolder::GetSingleton()) { h->AddEventSink<RE::TESTriggerEnterEvent>(TriggerSink::Get()); return true; }
			return false;
		}();
		(void)sink;
		const auto id = g_triggerHit.exchange(0);
		if (!id || g_group || g_due) return;
		auto* t = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
		if (!t || !RoadTrigger(t)) return;
		const float chance = std::min(100.0f, kTriggerPercent * static_cast<float>(Visitors::Percent()) / 100.0f);
		const bool  come = std::uniform_real_distribution<float>(0.0f, 100.0f)(g_rng) < chance;
		SKSE::log::info("Roads: a road encounter's trigger ({:08X}) walked into: {}", id, come ? "ours come" : "not ours this time");
		if (come) Due();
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
		WatchTriggers();
		// MCM Random Adventurers: 0 none on the road; otherwise the chance scales with it. The time runs from the last
		// one's coming, while the player travels the wilds
		const int  pct = Visitors::Percent();
		const bool travelling = Travelling(pc);
		if (pct <= 0) {
			g_due = false;
			g_offer = Offer::kNone;
			return;
		}
		if (travelling) {
			g_outdoors += dt;
			g_sinceRoll += dt;
		}
		if (g_group || !travelling) return;
		if (!g_due) {
			if (g_sinceRoll < kRollEvery) return;
			g_sinceRoll -= kRollEvery;
			const float chance = std::min(100.0f, kPercentPerMinute * g_outdoors / 60.0f * static_cast<float>(pct) / 100.0f);
			if (std::uniform_real_distribution<float>(0.0f, 100.0f)(g_rng) >= chance) return;
			SKSE::log::info("Roads: the road's roll came up ({:.1f}% after {:.0f}s)", chance, g_outdoors);
			Due();
			return;   // the named parties answer on this beat
		}
		// the named parties had their beat and did not take it
		if (g_offer == Offer::kAsked) Decide();
		// from here, the first beat with a place on the road (and, for a group, somewhere to go). A road event is now and then
		// a fallen adventurer by the road instead of a group (Fallen.cpp's setting)
		std::string why;
		if (g_dueFallen ? (why = MakeFallen(pc)).empty() : MakeGroup(Size(), pc, kNoTag, &why) > 0) Came();
		else if (!why.empty() && g_dueWhy.insert(why).second) {   // (said once for each reason while it waits: it is tried every beat)
			SKSE::log::info("Roads: the road's {} is due but not placed yet: {}", g_dueFallen ? "fallen adventurer" : "group", why);
		}
	}

	bool NamedAsked()
	{
		std::lock_guard l(g_lock);
		return g_due && g_offer == Offer::kAsked;
	}

	void NamedAnswer(bool a_met)
	{
		std::lock_guard l(g_lock);
		if (!g_due || g_offer != Offer::kAsked) return;
		if (a_met)
			Came();
		else
			Decide();
	}

	void OnGameLoaded()
	{
		std::lock_guard l(g_lock);
		g_group.reset();   // (g_outdoors kept: the time runs from the last one's coming, not from a load)
		g_due = false;
		g_dueFallen = false;
		g_offer = Offer::kNone;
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
						if (auto* a = form ? form->As<RE::Actor>() : nullptr; a && !a->IsDeleted() && !a->IsDisabled() && a->GetFactionRank(visitor, false) >= 0 &&
							!NamedParties::IsNamed(a)) {   // (a named party's are NamedParties.cpp's)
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
		if (g.hall && g.arrived) {   // (at the hall's door, the others standing about it: they go in together, Update)
			g.arrived = false;
			g.entering = true;
		}
		g.checked = true;
		if (auto a = g.who.front().get()) g.at = a->GetPosition();
		SKSE::log::info("Roads: {} road adventurer(s) taken up again from the save", g.who.size());
		g_group = std::move(g);
	}

	RE::TESObjectREFR* MarkerOnRoad()
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* dh = RE::TESDataHandler::GetSingleton();
		auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
		if (!pc || !dh || !xmarker) return nullptr;
		const auto spot = FindSpot(pc);
		if (!spot) return nullptr;
		return dh->CreateReferenceAtLocation(xmarker, spot->at, RE::NiPoint3(), spot->cell, spot->cell->GetRuntimeData().worldSpace, nullptr, nullptr,
			RE::ObjectRefHandle(), false, true).get().get();
	}

	int Meet(int a_count)
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc || g_group) return 0;
		return MakeGroup(a_count, pc);
	}

	std::string MeetTag(int a_count, int a_temper)
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return "no player";
		std::string why;
		return MakeGroup(a_count, pc, a_temper, &why) > 0 ? "" : why;
	}

	std::string MeetTrouble(int a_count, int a_kind, int a_rank)
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return "no player";
		std::string why;
		return MakeGroup(std::clamp(a_count, 1, 4), pc, kNoTag, &why, std::clamp(a_kind, -1, 4), std::clamp(a_rank, -1, 4)) > 0 ? "" : why;
	}

	std::string MeetChallenger(int a_count, int a_rank, std::vector<RE::Actor*>& a_made)
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return "no player";
		// the road's group before them taken away (one group on the road at a time)
		if (g_group) {
			for (auto& h : g_group->who)
				if (auto a = h.get(); a && !a->IsDead()) Visitors::Unmake(a.get());
			g_group.reset();
			SKSE::log::info("Roads: DevBench: the road's adventurers taken away for a challenger");
		}
		std::string why;
		if (MakeGroup(std::clamp(a_count, 1, 4), pc, kNoTag, &why, kRollTrouble, std::clamp(a_rank, -1, 4), true) <= 0) return why.empty() ? "nobody made" : why;
		if (!g_group) return "made, but not on the road";
		for (auto& h : g_group->who)
			if (auto a = h.get()) a_made.push_back(a.get());
		return a_made.empty() ? "nobody made" : "";
	}

	std::string PlaceFallen()
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return "no player";
		return MakeFallen(pc);
	}

	RE::BGSLocation* HoldOfPlayer()
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		return pc ? HoldHere(pc) : nullptr;
	}

	RE::TESObjectREFR* InnIn(RE::BGSLocation* a_hold)
	{
		// (no lock: TagAlong asks from under its own; its own generator)
		thread_local std::mt19937 rng{ std::random_device{}() };
		std::vector<RE::TESObjectREFR*> inns;
		for (const auto id : kInns)
			if (auto* l = RE::TESForm::LookupByID<RE::BGSLocation>(id); l && a_hold && HoldOf(l) == a_hold)
				if (auto* c = CenterOf(l); c && !c->IsDisabled()) inns.push_back(c);
		return inns.empty() ? nullptr : inns[std::uniform_int_distribution<std::size_t>(0, inns.size() - 1)(rng)];
	}

	std::vector<RE::Actor*> GroupOf(RE::Actor* a_actor)
	{
		std::vector<RE::Actor*> out;
		std::lock_guard l(g_lock);
		if (!a_actor || !g_group || std::ranges::find(g_group->who, a_actor->GetHandle()) == g_group->who.end()) return out;
		for (auto& h : g_group->who)
			if (auto a = h.get(); a && !a->IsDeleted()) out.push_back(a.get());
		return out;
	}

	void Forget(RE::Actor* a_actor)
	{
		std::lock_guard l(g_lock);
		if (!a_actor || !g_group) return;
		std::erase(g_group->who, a_actor->GetHandle());
		// (only a lone one is recruited: the group goes with them)
		if (g_group->who.empty()) {
			SKSE::log::info("Roads: the road's adventurer joined the player");
			g_group.reset();
		}
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		const int   pct = Visitors::Percent();
		std::string out = fmt::format("travelling {}, outdoors {:.0f}s since the last, next roll in {:.0f}s at {:.1f}%, due {}{}, Random Adventurers {}%, parties {}%",
			pc && Travelling(pc), g_outdoors, std::max(0.0f, kRollEvery - g_sinceRoll),
			std::min(100.0f, kPercentPerMinute * (g_outdoors + std::max(0.0f, kRollEvery - g_sinceRoll)) / 60.0f * static_cast<float>(pct) / 100.0f), g_due,
			!g_due ? "" : g_offer == Offer::kAsked ? " (offered to the named parties)" : g_dueFallen ? " (a fallen adventurer)" : " (a group)", pct,
			Visitors::PartyPercent());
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
