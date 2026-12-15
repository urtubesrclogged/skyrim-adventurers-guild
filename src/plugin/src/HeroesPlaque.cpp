// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "HeroesPlaque.h"

#include "Guild.h"
#include "GuildHall.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <cmath>
#include <fstream>
#include <map>
#include <mutex>

namespace AG::HeroesPlaque
{
	namespace
	{
		constexpr RE::FormID kPlaque = 0x7F48;   // AGHall2HeroesPlaque, the hall's plugin (Hall2.cs OwnFixed)
		constexpr RE::FormID kMQ305 = 0x46EF2;   // Skyrim.esm: the main quest's end (Alduin slain at Sovngarde)
		constexpr std::string_view kFallback = "DOVAHKIIN";

		// heroes.json: the plaque's frame is x right, y toward the wall (its front -y), z up from its foot
		struct Line { float z{}, ridgeX{}, ridgeY{}, slopeL{}, slopeR{}, lift{}; };
		struct Piece { RE::FormID local{}; float adv{}; };
		struct Config
		{
			bool                         ok{ false };
			float                        centreX{}, maxWidth{}, offset{}, space{};
			Line                         name, detail, honor;
			std::map<std::string, Piece> pieces;   // "A".."Z", "'", "-", "d0".."d9", "prefix", "defender", "slayer"
		};
		std::mutex g_lock;
		Config     g_cfg;

		RE::FormID g_plaque{ 0 };   // game thread: the plaque reference whose cell last attached
		std::atomic<RE::FormID> g_plaqueBase{ 0 };   // the plaque's record, looked up once (LoadConfig): every attaching reference is held to it

		// one piece of the entry, in the plaque's frame: its pen on the baseline, its turn about z (radians), its scale
		struct Want { RE::FormID base; float x, y, z, yaw, scale; };

		// ---- the name, as the pieces can carve it: upper case, accents folded to their letter, apostrophes and hyphens
		// kept, words single-spaced, anything else dropped. UTF-8 is read as such; a byte that is no part of UTF-8 is read as
		// Windows-1252 (the game's own strings)
		std::string Fold(std::uint32_t c)
		{
			static constexpr std::string_view kLatin1 = "AAAAAA#CEEEEIIIIDNOOOOO.OUUUUY##aaaaaa#ceeeeiiiidnooooo.ouuuuy#y";   // U+00C0..U+00FF
			static constexpr std::string_view kExtA =
				"AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIi##JjKkkLlLlLlLlLlNnNnNnnNnOoOoOo##RrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";   // U+0100..U+017F
			if (c < 0x80) return std::string(1, static_cast<char>(c));
			switch (c) {
			case 0x2018: case 0x2019: case 0x201B: case 0x2032: case 0xB4: case 0x60: return "'";
			case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: return "-";
			case 0xA0: return " ";
			case 0xC6: case 0xE6: return "AE";
			case 0xDE: case 0xFE: return "TH";
			case 0xDF: return "SS";
			case 0x132: case 0x133: return "IJ";
			case 0x152: case 0x153: return "OE";
			default: break;
			}
			if (c >= 0xC0 && c <= 0xFF) return std::string(1, kLatin1[c - 0xC0]);
			if (c >= 0x100 && c <= 0x17F) return std::string(1, kExtA[c - 0x100]);
			return {};
		}
		std::uint32_t Cp1252(unsigned char b)
		{
			static constexpr std::uint16_t kHigh[32] = { 0x20AC, 0, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0, 0x17D, 0,
				0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0, 0x17E, 0x178 };
			return b >= 0x80 && b < 0xA0 ? kHigh[b - 0x80] : b;
		}
		std::string CarvedName(std::string_view a_name)
		{
			std::string folded;
			for (std::size_t i = 0; i < a_name.size();) {
				const auto b = static_cast<unsigned char>(a_name[i]);
				std::uint32_t c = b; std::size_t n = 1;
				if (b >= 0xC2 && b <= 0xF4) {   // a UTF-8 sequence, if it is one
					const std::size_t len = b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
					bool ok = i + len <= a_name.size();
					std::uint32_t v = b & (len == 2 ? 0x1F : len == 3 ? 0x0F : 0x07);
					for (std::size_t k = 1; ok && k < len; ++k) {
						const auto t = static_cast<unsigned char>(a_name[i + k]);
						ok = (t & 0xC0) == 0x80; v = (v << 6) | (t & 0x3F);
					}
					if (ok) { c = v; n = len; }
					else c = Cp1252(b);
				} else if (b >= 0x80) c = Cp1252(b);
				folded += Fold(c);
				i += n;
			}
			std::string out; bool letter = false;
			for (char ch : folded) {
				const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
				if (u >= 'A' && u <= 'Z') { out += u; letter = true; }
				else if (u == '\'' || u == '-') out += u;
				else if ((u == ' ' || u == '\t' || u == '_') && !out.empty() && out.back() != ' ') out += ' ';
			}
			while (!out.empty() && out.back() == ' ') out.pop_back();
			return letter ? out : std::string(kFallback);
		}

		RE::TESObjectREFR* Ref(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_id) : nullptr; }
		RE::FormID BaseOf(RE::FormID a_local)
		{
			auto* f = GuildHall::HallFormAt(a_local);
			return f ? f->GetFormID() : 0;
		}

		// the stone's face along a line, at x: its two planes either side of the ridge
		float Surface(const Line& a_l, float a_x) { return a_l.ridgeY + (a_x >= a_l.ridgeX ? a_l.slopeR : a_l.slopeL) * (a_x - a_l.ridgeX); }

		// a letter or digit: a flat piece turned to the plane it stands on, lifted by the line's lift; one across the ridge
		// stands flat at the ridge's depth
		void Flat(std::vector<Want>& a_out, const Config& a_c, const Line& a_l, const Piece& a_p, float a_x, float a_scale)
		{
			const float x1 = a_x + a_p.adv * a_scale;
			Want w{ BaseOf(a_p.local), a_x, 0.0f, a_l.z, 0.0f, a_scale };
			if (a_x <= a_l.ridgeX && a_l.ridgeX <= x1) w.y = a_l.ridgeY - a_c.offset - a_l.lift;
			else {
				const float s = a_x > a_l.ridgeX ? a_l.slopeR : a_l.slopeL;
				w.y = Surface(a_l, a_x) - a_c.offset - a_l.lift;
				w.yaw = -std::atan(s);
			}
			a_out.push_back(w);
		}

		// what the entry should hold now; empty while the player is no Hero. a_text: the entry as words (Dump)
		std::vector<Want> Layout(const Config& a_c, std::string* a_text = nullptr)
		{
			std::vector<Want> out;
			if (!a_c.ok || !Guild::IsHero()) return out;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			const std::string name = CarvedName(pc ? pc->GetName() : "");
			const std::string year = std::to_string(Guild::HeroYear());
			auto* mq = RE::TESForm::LookupByID<RE::TESQuest>(kMQ305);
			const std::string honor = mq && mq->IsCompleted() ? "slayer" : "defender";
			if (a_text) *a_text = name + " / SKYRIM - 4E " + year + " / " + honor;

			float w = 0.0f;   // the name: its width, then set smaller if it is wider than a line may be
			for (char ch : name) {
				if (ch == ' ') { w += a_c.space; continue; }
				if (auto it = a_c.pieces.find(std::string(1, ch)); it != a_c.pieces.end()) w += it->second.adv;
			}
			const float s = w > a_c.maxWidth ? a_c.maxWidth / w : 1.0f;
			float x = a_c.centreX - w * s / 2.0f;
			for (char ch : name) {
				if (ch == ' ') { x += a_c.space * s; continue; }
				auto it = a_c.pieces.find(std::string(1, ch));
				if (it == a_c.pieces.end()) continue;
				Flat(out, a_c, a_c.name, it->second, x, s);
				x += it->second.adv * s;
			}
			// "SKYRIM - 4E " (one piece, made to lie on the stone across the ridge) and the year's digits
			const auto& pre = a_c.pieces.at("prefix");
			float total = pre.adv;
			for (char d : year) total += a_c.pieces.at(std::string("d") + d).adv;
			x = a_c.centreX - total / 2.0f;
			out.push_back({ BaseOf(pre.local), x, a_c.detail.ridgeY - a_c.offset, a_c.detail.z, 0.0f, 1.0f });
			x += pre.adv;
			for (char d : year) {
				const auto& p = a_c.pieces.at(std::string("d") + d);
				Flat(out, a_c, a_c.detail, p, x, 1.0f);
				x += p.adv;
			}
			const auto& h = a_c.pieces.at(honor);   // the honor, one piece, centred
			out.push_back({ BaseOf(h.local), a_c.centreX - h.adv / 2.0f, a_c.honor.ridgeY - a_c.offset, a_c.honor.z, 0.0f, 1.0f });
			return out;
		}

		// the pieces in the plaque's cell now (by their records)
		std::vector<RE::TESObjectREFR*> Placed(RE::TESObjectCELL* a_cell, const Config& a_c)
		{
			std::vector<RE::FormID> bases;
			for (auto& [k, p] : a_c.pieces)
				if (p.local) bases.push_back(BaseOf(p.local));
			std::vector<RE::TESObjectREFR*> out;
			a_cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				auto* b = a_ref->GetBaseObject();
				if (b && !a_ref->IsDeleted() && std::find(bases.begin(), bases.end(), b->GetFormID()) != bases.end()) out.push_back(a_ref);
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return out;
		}

		// a piece's place in the world: the plaque's place, turned by its angle (the game's: x' = x cos + y sin, y' = -x sin + y cos)
		RE::NiPoint3 World(RE::TESObjectREFR* a_plaque, const Want& a_w)
		{
			const float t = a_plaque->GetAngleZ(), k = a_plaque->GetScale();
			const auto  p = a_plaque->GetPosition();
			return { p.x + (a_w.x * std::cos(t) + a_w.y * std::sin(t)) * k, p.y + (-a_w.x * std::sin(t) + a_w.y * std::cos(t)) * k, p.z + a_w.z * k };
		}

		// game thread: the entry carved as it should be. Kept if every piece is where it belongs, else made again
		void Carve()
		{
			auto* plaque = Ref(g_plaque);
			if (!plaque || plaque->IsDisabled() || Guild::Dormant()) return;
			auto* cell = plaque->GetParentCell();
			if (!cell || !cell->IsAttached()) return;   // (its cell is not loaded: carved when it next is)
			Config c;
			{
				std::lock_guard l(g_lock);
				c = g_cfg;
			}
			if (!c.ok) return;
			const auto want = Layout(c);
			auto       have = Placed(cell, c);
			const float t = plaque->GetAngleZ();
			std::vector<bool> used(have.size(), false);
			bool same = want.size() == have.size();
			for (std::size_t i = 0; same && i < want.size(); ++i) {
				const auto at = World(plaque, want[i]);
				bool found = false;
				for (std::size_t j = 0; j < have.size() && !found; ++j) {
					if (used[j] || have[j]->GetBaseObject()->GetFormID() != want[i].base) continue;
					const auto q = have[j]->GetPosition();
					if (at.GetDistance(q) < 0.05f && std::abs(have[j]->GetScale() - want[i].scale) < 0.001f
						&& std::abs(std::remainder(have[j]->GetAngleZ() - (t + want[i].yaw), 2.0f * RE::NI_PI)) < 0.001f)
						used[j] = found = true;
				}
				same = found;
			}
			if (same) return;
			for (auto* r : have) {   // created references of our own: taken out of the save
				r->Disable();
				r->SetDelete(true);
			}
			auto* dh = RE::TESDataHandler::GetSingleton();
			int   n = 0;
			for (const auto& w : want) {
				auto* base = w.base ? RE::TESForm::LookupByID<RE::TESBoundObject>(w.base) : nullptr;
				if (!base) continue;
				const auto h = dh->CreateReferenceAtLocation(base, World(plaque, w), RE::NiPoint3(0.0f, 0.0f, t + w.yaw), cell, nullptr, nullptr, nullptr,
					RE::ObjectRefHandle(), true, true);
				auto ref = h.get();
				if (!ref) continue;
				if (w.scale != 1.0f) ref->SetScale(w.scale);
				++n;
			}
			if (n != static_cast<int>(want.size()))
				SKSE::log::warn("HeroesPlaque: {} of the entry's {} pieces carved (a piece's record is missing, or the game made no reference)", n, want.size());
			else if (n)
				SKSE::log::info("HeroesPlaque: the player's entry carved ({} pieces)", n);
		}

		// the entry changes only with the player's name, the year they were named and the honor: it is carved when the plaque's
		// cell comes in (the hall entered, or a save loaded there), when the player is named Hero (Refresh) and when the main
		// quest ends (MQ305's stages). A name changed elsewhere is carved the next time the hall comes in
		class Sink : public RE::BSTEventSink<RE::TESCellAttachDetachEvent>, public RE::BSTEventSink<RE::TESQuestStageEvent>
		{
		public:
			static Sink* Get()
			{
				static Sink s;
				return &s;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESCellAttachDetachEvent* a_e, RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override
			{
				if (!a_e || !a_e->attached || !a_e->reference) return RE::BSEventNotifyControl::kContinue;
				auto* base = a_e->reference->GetBaseObject();
				const auto want = g_plaqueBase.load();
				if (!want || !base || base->GetFormID() != want) return RE::BSEventNotifyControl::kContinue;
				const auto id = a_e->reference->GetFormID();
				SKSE::GetTaskInterface()->AddTask([id] {   // (references made and removed from inside the attach event: deferred)
					g_plaque = id;
					Carve();
				});
				return RE::BSEventNotifyControl::kContinue;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_e, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
			{
				if (a_e && a_e->formID == kMQ305) Refresh();
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void LoadConfig()
	{
		Config c;
		try {
			std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/heroes.json");
			if (!f) {
				SKSE::log::error("HeroesPlaque: no heroes.json: the player's entry is not carved");
				return;
			}
			const auto j = nlohmann::json::parse(f);
			c.centreX = j.at("centre_x").get<float>();
			c.maxWidth = j.at("max_width").get<float>();
			c.offset = j.at("offset").get<float>();
			auto line = [&](const char* a_k) {
				const auto& l = j.at("lines").at(a_k);
				return Line{ l.at("z").get<float>(), l.at("ridge_x").get<float>(), l.at("ridge_y").get<float>(), l.at("slope_left").get<float>(),
					l.at("slope_right").get<float>(), l.value("lift", 0.0f) };
			};
			c.name = line("name");
			c.detail = line("detail");
			c.honor = line("honor");
			for (auto& [k, v] : j.at("pieces").items()) {
				if (k == "space") { c.space = v.at("adv").get<float>(); continue; }
				c.pieces[k] = { v.at("id").get<RE::FormID>(), v.at("adv").get<float>() };
			}
			for (const char* k : { "prefix", "defender", "slayer", "d0", "d9", "A", "Z" })
				if (!c.pieces.contains(k)) throw std::runtime_error(std::string("no piece ") + k);
			c.ok = true;
		} catch (const std::exception& e) {
			SKSE::log::error("HeroesPlaque: heroes.json: {}", e.what());
			return;
		}
		g_plaqueBase = BaseOf(kPlaque);
		if (GuildHall::Loaded()) {   // (the hall's plaque and pieces must be found in its plugin)
			int missing = g_plaqueBase.load() ? 0 : 1;
			for (auto& [k, p] : c.pieces) missing += p.local && !BaseOf(p.local);
			if (missing) SKSE::log::error("HeroesPlaque: {} of the plaque's records not found in the hall's plugin: the player's entry is not carved", missing);
		}
		std::lock_guard l(g_lock);
		g_cfg = std::move(c);
	}

	void Install()
	{
		if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
			events->AddEventSink<RE::TESCellAttachDetachEvent>(Sink::Get());
			events->AddEventSink<RE::TESQuestStageEvent>(Sink::Get());
		}
	}

	void Refresh()
	{
		SKSE::GetTaskInterface()->AddTask([] { Carve(); });
	}

	std::string Dump()
	{
		Config c;
		{
			std::lock_guard l(g_lock);
			c = g_cfg;
		}
		std::string text = "(none: not a Hero)";
		const auto  want = Layout(c, &text);
		std::string s = std::format("config {}; entry: {}; {} pieces wanted", c.ok ? "loaded" : "MISSING", text, want.size());
		auto* plaque = Ref(g_plaque);
		if (!plaque) return s + "; the plaque's cell has not come in this session";
		auto* cell = plaque->GetParentCell();
		const auto have = cell ? Placed(cell, c).size() : 0;
		return s + std::format("; plaque {:08X}, its cell {}, {} pieces in it", g_plaque, cell && cell->IsAttached() ? "loaded" : "not loaded", have);
	}
}
