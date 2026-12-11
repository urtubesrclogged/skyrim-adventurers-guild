// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#include "Walk.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <queue>
#include <unordered_map>
#include <utility>
#include <vector>

namespace AG::Walk
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using Flag = RE::BSNavmeshTriangle::TriangleFlag;
		using Link = RE::EDGE_EXTRA_INFO_TYPE;

		// the triangle flag xEdit names Water (bit 9; CommonLib names the flags up to Preferred, bit 6 only)
		constexpr std::uint16_t kWaterBit = 1u << 9;
		// a point on the navmesh: inside a triangle (seen from above) within kOnZ of it, else the nearest triangle's centre
		// within kNearCentre
		constexpr float kOnZ = 512.0f, kNearCentre = 768.0f;
		constexpr float kKeepSecs = 2.0f, kKeepMoved = 256.0f;

		struct Node
		{
			RE::NiPoint3  v[3];
			RE::NiPoint3  centre;
			bool          water = false;
			std::uint32_t first = 0, count = 0;   // its edges in g.edges
		};

		struct Graph
		{
			std::vector<Node>                            nodes;
			std::vector<std::pair<std::uint32_t, float>> edges;   // (to, cost)
			std::unordered_map<std::uint64_t, std::uint32_t> index;   // (mesh FormID << 16 | triangle) -> node
			std::vector<float>                           dist;
			RE::NiPoint3                                 from;
			Clock::time_point                            at{};
			bool                                         valid = false;
			bool                                         off = false;   // (the player off the loaded navmesh when last built)
		};
		Graph g;

		std::uint64_t Key(RE::FormID a_mesh, std::uint32_t a_tri) { return (static_cast<std::uint64_t>(a_mesh) << 16) | (a_tri & 0xFFFF); }

		// every loaded exterior navmesh (the attached cells of the grid), as Roads' Triangles reads them
		template <class F>
		void Meshes(F&& a_f)
		{
			auto* tes = RE::TES::GetSingleton();
			auto* grid = tes ? tes->gridCells : nullptr;
			if (!grid || !grid->cells || grid->length >= 64) return;
			for (std::uint32_t gx = 0; gx < grid->length; ++gx)
				for (std::uint32_t gy = 0; gy < grid->length; ++gy) {
					auto* cell = grid->GetCell(gx, gy);
					if (!cell || !cell->IsExteriorCell() || !cell->IsAttached()) continue;
					auto& rd = cell->GetRuntimeData();
					if (!rd.navMeshes || rd.navMeshes->navMeshes.size() > 4096) continue;
					for (auto& sp : rd.navMeshes->navMeshes) {
						auto* nm = sp.get();
						if (!nm) continue;
						auto*       m = static_cast<RE::BSNavmesh*>(nm);
						const auto& V = m->vertices;
						const auto& T = m->triangles;
						if (V.size() > 200000 || T.size() > 0xFFFF || (!V.empty() && !V.data()) || (!T.empty() && !T.data())) continue;
						a_f(nm->GetFormID(), m);
					}
				}
		}

		void Build()
		{
			g.nodes.clear();
			g.edges.clear();
			g.index.clear();
			std::vector<std::pair<RE::FormID, RE::BSNavmesh*>> meshes;
			Meshes([&](RE::FormID a_id, RE::BSNavmesh* a_m) {
				meshes.emplace_back(a_id, a_m);
				const auto& V = a_m->vertices;
				const auto& T = a_m->triangles;
				for (std::uint32_t i = 0; i < T.size(); ++i) {
					const auto& t = T[i];
					if (t.triangleFlags.any(Flag::kDeleted)) continue;
					if (t.vertices[0] >= V.size() || t.vertices[1] >= V.size() || t.vertices[2] >= V.size()) continue;
					Node n;
					for (int k = 0; k < 3; ++k) n.v[k] = V[t.vertices[k]].location;
					n.centre = (n.v[0] + n.v[1] + n.v[2]) / 3.0f;
					n.water = (t.triangleFlags.underlying() & kWaterBit) != 0;
					g.index.emplace(Key(a_id, i), static_cast<std::uint32_t>(g.nodes.size()));
					g.nodes.push_back(n);
				}
			});
			// the edges, now every loaded triangle has its node: its neighbours in its own mesh, and its links to another
			// (a portal both ways, as the other side holds its own; a ledge down one way; an enable/disable portal, a gate
			// that may be shut, never)
			std::vector<std::vector<std::uint32_t>> out(g.nodes.size());
			for (auto [id, m] : meshes) {
				const auto& T = m->triangles;
				const auto& X = m->extraEdgeInfo;
				for (std::uint32_t i = 0; i < T.size(); ++i) {
					const auto self = g.index.find(Key(id, i));
					if (self == g.index.end()) continue;
					const auto& t = T[i];
					for (int e = 0; e < 3; ++e) {
						const std::uint32_t v = t.triangles[e];
						if (t.triangleFlags.underlying() & (1u << e)) {
							if (v >= X.size()) continue;
							const auto& x = X[v];
							const auto  type = x.type.get();
							if (type != Link::kPortal && type != Link::kLedgeDown) continue;
							const auto other = g.index.find(Key(x.portal.otherMeshID, x.portal.triangle));
							if (other == g.index.end()) continue;
							out[self->second].push_back(other->second);
							if (type == Link::kPortal) out[other->second].push_back(self->second);
						} else if (v < T.size()) {
							if (const auto o = g.index.find(Key(id, v)); o != g.index.end()) out[self->second].push_back(o->second);
						}
					}
				}
			}
			for (std::uint32_t u = 0; u < out.size(); ++u) {
				auto& list = out[u];
				std::ranges::sort(list);
				list.erase(std::unique(list.begin(), list.end()), list.end());
				g.nodes[u].first = static_cast<std::uint32_t>(g.edges.size());
				g.nodes[u].count = static_cast<std::uint32_t>(list.size());
				for (const auto w : list) {
					const float len = g.nodes[u].centre.GetDistance(g.nodes[w].centre);
					g.edges.emplace_back(w, len * (g.nodes[w].water ? kWaterCost : 1.0f));
				}
			}
		}

		bool Inside(const RE::NiPoint3& p, const Node& n)
		{
			auto s = [](const RE::NiPoint3& a, const RE::NiPoint3& b, const RE::NiPoint3& c) { return (a.x - c.x) * (b.y - c.y) - (b.x - c.x) * (a.y - c.y); };
			const float d1 = s(p, n.v[0], n.v[1]), d2 = s(p, n.v[1], n.v[2]), d3 = s(p, n.v[2], n.v[0]);
			return !((d1 < 0 || d2 < 0 || d3 < 0) && (d1 > 0 || d2 > 0 || d3 > 0));
		}

		// the node a point stands on; -1 when it is off the loaded navmesh
		std::int64_t Locate(const RE::NiPoint3& p)
		{
			std::int64_t best = -1;
			float        bestZ = kOnZ;
			for (std::uint32_t i = 0; i < g.nodes.size(); ++i) {
				const auto& n = g.nodes[i];
				if (const float dz = std::abs(n.centre.z - p.z); dz < bestZ && Inside(p, n)) {
					bestZ = dz;
					best = i;
				}
			}
			if (best >= 0) return best;
			float bestD = kNearCentre;
			for (std::uint32_t i = 0; i < g.nodes.size(); ++i)
				if (const float d = g.nodes[i].centre.GetDistance(p); d < bestD) {
					bestD = d;
					best = i;
				}
			return best;
		}

		void Search(std::uint32_t a_from)
		{
			g.dist.assign(g.nodes.size(), kNone);
			using Item = std::pair<float, std::uint32_t>;
			std::priority_queue<Item, std::vector<Item>, std::greater<Item>> q;
			g.dist[a_from] = 0.0f;
			q.emplace(0.0f, a_from);
			while (!q.empty()) {
				const auto [du, u] = q.top();
				q.pop();
				if (du > g.dist[u]) continue;
				const auto& n = g.nodes[u];
				for (std::uint32_t k = n.first; k < n.first + n.count; ++k) {
					const auto [w, c] = g.edges[k];
					if (du + c < g.dist[w]) {
						g.dist[w] = du + c;
						q.emplace(g.dist[w], w);
					}
				}
			}
		}

		// the search from the player, kept for kKeepSecs while they stay within kKeepMoved; false when the player is off
		// the loaded navmesh (indoors, or in the air)
		bool Ready()
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (!pc || !pc->GetParentCell() || pc->GetParentCell()->IsInteriorCell()) return false;
			const auto me = pc->GetPosition();
			// (a miss is kept as long as a search: a caller asks once per spot, hundreds in one beat, and each rebuild is
			// every loaded triangle)
			if ((g.valid || g.off) && std::chrono::duration<float>(Clock::now() - g.at).count() < kKeepSecs && g.from.GetDistance(me) < kKeepMoved) return g.valid;
			g.valid = false;
			g.off = false;
			Build();
			const auto s = Locate(me);
			g.from = me;
			g.at = Clock::now();
			if (s < 0) {
				g.off = true;
				return false;
			}
			Search(static_cast<std::uint32_t>(s));
			g.valid = true;
			return true;
		}
	}

	float FromPlayer(const RE::NiPoint3& a_at)
	{
		if (!Ready()) return kNone;
		const auto n = Locate(a_at);
		return n < 0 ? kNone : g.dist[static_cast<std::size_t>(n)];
	}

	float FromPlayer(RE::FormID a_mesh, std::uint32_t a_triangle)
	{
		if (!Ready()) return kNone;
		const auto n = g.index.find(Key(a_mesh, a_triangle));
		return n == g.index.end() ? kNone : g.dist[n->second];
	}

	bool Within(const RE::NiPoint3& a_at, float a_walk)
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (a_walk == kNone || !pc) return false;
		const auto  me = pc->GetPosition();
		const float straight = std::max(512.0f, std::hypot(a_at.x - me.x, a_at.y - me.y));
		return a_walk <= kDetour * straight;
	}

	bool Reachable(const RE::NiPoint3& a_at, float* a_walk)
	{
		const float walk = FromPlayer(a_at);
		if (a_walk) *a_walk = walk;
		return Within(a_at, walk);
	}
}
