// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

// The actors a plugin places in interior cells, read from the plugin file itself. The game keeps a cell's references in
// memory only while the cell is loaded, so the actors of a dungeon's other cells can only be known from its plugins.
// Plain C++ with no game types: tools/DungeonCensusGate compiles this same file to compare it with xEdit's reading.
//
// Form IDs are as written in the file: the top byte indexes the file's master list, and a value equal to the number
// of masters means the file itself. The caller maps them to the game's.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace AG::PluginRefs
{
	struct Actor
	{
		std::uint32_t cell{ 0 };     // the interior cell it stands in
		std::uint32_t id{ 0 };       // the reference
		std::uint32_t base{ 0 };     // NAME: the actor base or leveled actor it places
		std::uint32_t flags{ 0 };    // record flags: kDeleted, kStartsDead, kPersistent, kInitiallyDisabled, kCompressed
		std::uint32_t parent{ 0 };   // XESP: its enable parent (0 = none)
		bool          opposite{ false };  // XESP: enabled when the parent is disabled
	};

	inline constexpr std::uint32_t kDeleted = 0x20;
	inline constexpr std::uint32_t kStartsDead = 0x200;
	inline constexpr std::uint32_t kPersistent = 0x400;
	inline constexpr std::uint32_t kInitiallyDisabled = 0x800;
	inline constexpr std::uint32_t kCompressed = 0x40000;   // the body is zlib data: NAME and XESP are not read

	namespace detail
	{
		struct Header
		{
			char          type[4];
			std::uint32_t size;    // a record: its data; a group: the whole group, this header included
			std::uint32_t a;       // a record: its flags; a group: its label
			std::uint32_t b;       // a record: its form ID; a group: its type
			std::uint32_t c, d;
		};
		static_assert(sizeof(Header) == 24);

		inline bool Is(const Header& a_h, const char* a_type) { return std::memcmp(a_h.type, a_type, 4) == 0; }

		// group types (UESP, Mod File Format/GRUP)
		constexpr std::uint32_t kTop = 0, kInteriorBlock = 2, kInteriorSubBlock = 3, kCellChildren = 6, kPersistentChildren = 8,
								kTemporaryChildren = 9, kVisibleDistant = 10;

		inline void ParseActor(std::ifstream& a_in, std::uint32_t a_size, Actor& a_out)
		{
			std::vector<char> body(a_size);
			if (!a_in.read(body.data(), a_size)) return;
			std::size_t   at = 0;
			std::uint32_t big = 0;   // XXXX: the size of the next field, when it is larger than 64 KB
			while (at + 6 <= body.size()) {
				char          type[4];
				std::uint16_t len;
				std::memcpy(type, body.data() + at, 4);
				std::memcpy(&len, body.data() + at + 4, 2);
				at += 6;
				std::size_t n = big ? big : len;
				big = 0;
				if (at + n > body.size()) break;
				if (std::memcmp(type, "XXXX", 4) == 0 && n >= 4) {
					std::memcpy(&big, body.data() + at, 4);
				} else if (std::memcmp(type, "NAME", 4) == 0 && n >= 4) {
					std::memcpy(&a_out.base, body.data() + at, 4);
				} else if (std::memcmp(type, "XESP", 4) == 0 && n >= 8) {
					std::uint32_t f;
					std::memcpy(&a_out.parent, body.data() + at, 4);
					std::memcpy(&f, body.data() + at + 4, 4);
					a_out.opposite = (f & 1) != 0;
				}
				at += n;
			}
		}

		// The records and groups inside [a_begin, a_end). a_cell: the target cell whose children these are (0 = none).
		inline bool Walk(std::ifstream& a_in, std::uint64_t a_begin, std::uint64_t a_end, const std::unordered_set<std::uint32_t>& a_cells,
			std::uint32_t a_cell, std::vector<Actor>& a_out, bool a_all)
		{
			std::uint64_t at = a_begin;
			while (at + sizeof(Header) <= a_end) {
				Header h;
				a_in.seekg(static_cast<std::streamoff>(at));
				if (!a_in.read(reinterpret_cast<char*>(&h), sizeof h)) return false;
				if (Is(h, "GRUP")) {
					if (h.size < sizeof h || at + h.size > a_end) return false;
					const auto end = at + h.size;
					switch (h.b) {
					case kInteriorBlock:
					case kInteriorSubBlock:
						if (!Walk(a_in, at + sizeof h, end, a_cells, 0, a_out, a_all)) return false;
						break;
					case kCellChildren:
						if ((a_all || a_cells.contains(h.a)) && !Walk(a_in, at + sizeof h, end, a_cells, h.a, a_out, a_all)) return false;
						break;
					case kPersistentChildren:
					case kTemporaryChildren:
					case kVisibleDistant:
						if (a_cell && !Walk(a_in, at + sizeof h, end, a_cells, a_cell, a_out, a_all)) return false;
						break;
					default:
						break;
					}
					at = end;
					continue;
				}
				const auto next = at + sizeof h + h.size;
				if (next > a_end) return false;
				if (a_cell && Is(h, "ACHR")) {
					Actor a;
					a.cell = a_cell;
					a.id = h.b;
					a.flags = h.a;
					if (!(h.a & kCompressed) && !(h.a & kDeleted)) ParseActor(a_in, h.size, a);
					a_out.push_back(a);
				}
				at = next;
			}
			return true;
		}
	}

	// Every actor reference (ACHR) in the given interior cells of one plugin, its own and its overrides of other plugins'
	// ones, deleted ones included (kDeleted), in file order. Only the interior cells' top group is walked: everything
	// else is skipped by its size without being read. a_all reads every interior cell (the gate's survey). False, with
	// a_error set, when the file cannot be read or is cut short.
	inline bool ReadInteriorActors(const std::string& a_path, const std::unordered_set<std::uint32_t>& a_cells, std::vector<Actor>& a_out,
		std::string& a_error, bool a_all = false)
	{
		std::ifstream in(a_path, std::ios::binary);
		if (!in) {
			a_error = "cannot open";
			return false;
		}
		in.seekg(0, std::ios::end);
		const auto size = static_cast<std::uint64_t>(in.tellg());
		std::uint64_t at = 0;
		while (at + sizeof(detail::Header) <= size) {
			detail::Header h;
			in.seekg(static_cast<std::streamoff>(at));
			if (!in.read(reinterpret_cast<char*>(&h), sizeof h)) break;
			if (!detail::Is(h, "GRUP")) {   // TES4, the file header
				at += sizeof h + h.size;
				continue;
			}
			if (h.size < sizeof h) break;
			if (h.b == detail::kTop && std::memcmp(&h.a, "CELL", 4) == 0) {
				if (!detail::Walk(in, at + sizeof h, std::min<std::uint64_t>(at + h.size, size), a_cells, 0, a_out, a_all)) {
					a_error = "the interior cells' group is cut short or malformed";
					return false;
				}
				return true;   // a plugin has one interior cells' group
			}
			at += h.size;
		}
		return true;   // no interior cells in this plugin
	}

	// A form named the same way whatever file it is written in: the plugin that made it (an index into the caller's own
	// table of plugins) and its object ID.
	using Key = std::uint64_t;
	inline Key   MakeKey(std::uint32_t a_origin, std::uint32_t a_object) { return (static_cast<Key>(a_origin) << 32) | (a_object & 0xFFFFFF); }
	inline std::uint32_t Origin(Key a_key) { return static_cast<std::uint32_t>(a_key >> 32); }
	inline std::uint32_t Object(Key a_key) { return static_cast<std::uint32_t>(a_key & 0xFFFFFF); }

	struct Placed
	{
		Key           cell{ 0 }, base{ 0 }, parent{ 0 };
		std::uint32_t flags{ 0 };
		bool          opposite{ false };
	};

	// One plugin's actors laid over what the plugins before it placed (call it for each plugin in load order): the last
	// plugin to write a reference decides it, as in the game, and one that deletes it removes it. a_origins maps the
	// top byte of a form ID written in this plugin to the origin index (one entry per master, then the plugin itself).
	inline void Merge(const std::vector<Actor>& a_actors, const std::vector<std::uint32_t>& a_origins, std::unordered_map<Key, Placed>& a_placed)
	{
		auto key = [&](std::uint32_t a_id) -> Key {
			const std::uint32_t hi = a_id >> 24;
			const std::uint32_t o = hi < a_origins.size() ? a_origins[hi] : a_origins.back();   // past the masters: the plugin itself
			return MakeKey(o, a_id);
		};
		for (const auto& a : a_actors) {
			const auto k = key(a.id);
			if (a.flags & kDeleted) {
				a_placed.erase(k);
				continue;
			}
			a_placed[k] = { key(a.cell), a.base ? key(a.base) : 0, a.parent ? key(a.parent) : 0, a.flags, a.opposite };
		}
	}
}
