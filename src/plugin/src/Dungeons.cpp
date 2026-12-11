// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Diag.h"
#include "Dungeons.h"

#include "Adventurers.h"
#include "Counter.h"
#include "Fallen.h"
#include "Guild.h"
#include "GuildCard.h"
#include "GuildHall.h"
#include "hall/hall.h"
#include "Party.h"
#include "TagAlong.h"
#include "Loc.h"
#include "PluginRefs.h"
#include "PrismaToast.h"
#include "RankCore.h"

#include <array>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace AG::Dungeons
{
	namespace
	{
		std::mutex                           g_lock;
		std::unordered_map<std::string, int> g_visited;   // StableKey(location) -> threat rank at first entry
		std::unordered_set<std::string>      g_reported;  // cleared locations already paid / announced
		std::unordered_set<std::string>      g_waiting;   // of those, the ones whose report has not been handed in (hold stamps)
		RE::BGSLocation*                     g_current{ nullptr };  // not saved: just suppresses repeat notices

		// guild.json "notDungeons": places the game marks clearable that are no dungeon (Stendarr's Beacon and the Hall
		// of the Vigilant are held by the Vigilants). Keys are kept as written and looked up once the forms exist.
		std::vector<std::string>       g_notDungeonKeys;
		std::unordered_set<RE::FormID> g_notDungeons;
		bool                           g_notDungeonsResolved{ false };

		bool Excluded(const RE::BGSLocation* a_loc)
		{
			if (!g_notDungeonsResolved) {
				if (!RE::TESDataHandler::GetSingleton()) return false;
				g_notDungeons.clear();
				for (auto& k : g_notDungeonKeys)
					if (auto* f = Adventurers::FormOfKey(k)) g_notDungeons.insert(f->GetFormID());
				g_notDungeonsResolved = true;
				SKSE::log::info("Dungeons: {} of {} places listed as not dungeons were found", g_notDungeons.size(), g_notDungeonKeys.size());
			}
			return g_notDungeons.contains(a_loc->GetFormID());
		}

		bool Clearable(const RE::BGSLocation* a_loc)
		{
			// Civil War camps (LocTypeMilitaryCamp) carry LocTypeDungeon but are faction headquarters, not places to
			// clear: no dungeon notice on entry, no intel for sale.
			if (!a_loc || a_loc->HasKeywordString("LocTypeMilitaryCamp")) return false;
			if (Excluded(a_loc)) return false;
			return a_loc->HasKeywordString("LocTypeClearable") || a_loc->HasKeywordString("LocTypeDungeon");
		}

		// The dungeon the player is in: the nearest clearable location walking up from the current one
		// (e.g. Bleak Falls Sanctum -> Bleak Falls Barrow). Settlements stop the walk.
		RE::BGSLocation* DungeonOf(RE::BGSLocation* a_loc)
		{
			for (auto* l = a_loc; l; l = l->parentLoc) {
				if (l->HasKeywordString("LocTypeCity") || l->HasKeywordString("LocTypeTown") || l->HasKeywordString("LocTypeHabitation")) return nullptr;
				if (Clearable(l)) return l;
			}
			return nullptr;
		}

		std::string Name(const RE::BGSLocation* a_loc)
		{
			const char* n = a_loc ? a_loc->GetFullName() : nullptr;
			return n && *n ? n : "an unnamed ruin";
		}

		RE::BGSEncounterZone* ZoneHere()
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* cell = pc ? pc->GetParentCell() : nullptr;
			if (!cell) return nullptr;
			if (auto* ld = cell->GetRuntimeData().loadedData; ld && ld->encounterZone) return ld->encounterZone;
			return cell->extraList.GetEncounterZone();
		}

		// Level a zone runs at: its locked level once set, else the player's level clamped to the zone's range
		// (with Match PC Below Min honoured); no zone -> the player's level.
		int LevelFor(const RE::BGSEncounterZone* z)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			const int pl = pc ? pc->GetLevel() : 1;
			if (!z) return pl;
			if (z->gameData.zoneLevel > 0) return z->gameData.zoneLevel;
			int lvl = pl;
			const int lo = z->data.minLevel, hi = z->data.maxLevel;
			const bool matchBelow = z->data.flags.any(RE::ENCOUNTER_ZONE_DATA::Flag::kMatchPCBelowMinimumLevel);
			if (lo > 0 && lvl < lo && !matchBelow) lvl = lo;
			if (hi > 0 && lvl > hi) lvl = hi;
			return lvl;
		}

		int LevelHere();  // below: it needs the index of the dungeons' zones

		// ---- intel: every dungeon's encounter zone (from its interior cells) and its map marker
		std::unordered_map<const RE::BGSLocation*, RE::BGSEncounterZone*> g_zoneOf;
		std::unordered_map<const RE::BGSLocation*, std::vector<RE::TESObjectCELL*>> g_cellsOf;   // every interior cell of a dungeon
		// Markers that start switched off in the game's records (the Katariah, the Wreck of the Icerunner, a civil war
		// camp): a quest puts them on the map, the Guild does not. Noted at kDataLoaded, before a save can change them.
		std::unordered_set<RE::FormID> g_questMarkers;
		bool g_zonesBuilt{ false };

		void BuildZones()
		{
			if (g_zonesBuilt) return;
			g_zonesBuilt = true;
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!dh) return;
			for (auto* cell : dh->interiorCells) {
				if (!cell) continue;
				auto* d = DungeonOf(cell->GetLocation());
				if (!d) continue;
				g_cellsOf[d].push_back(cell);
				auto* z = cell->extraList.GetEncounterZone();
				if (z && !g_zoneOf.contains(d)) g_zoneOf[d] = z;
			}
			SKSE::log::info("Dungeons: {} dungeon encounter zones indexed for intel, {} dungeons with interior cells", g_zoneOf.size(), g_cellsOf.size());
		}

		// The level of the dungeon the player is in: the zone of the cell they stand in, and where that cell has none (an
		// outdoor part of the place, a courtyard, the spot its map marker sits on) the zone of the dungeon's own interior,
		// as Intel prices it. Only a dungeon with no zone anywhere falls back to the player's level. Without the second
		// step Bashskull Retreat, a level-40 place, was announced as rank E to a level-4 player who came in through a
		// cell with no zone (a test install, 2026-10-13).
		int LevelHere()
		{
			if (auto* z = ZoneHere()) return LevelFor(z);
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* d = DungeonOf(pc ? pc->GetCurrentLocation() : nullptr);
			if (d) {
				BuildZones();
				if (const auto it = g_zoneOf.find(d); it != g_zoneOf.end() && it->second) return LevelFor(it->second);
			}
			return LevelFor(nullptr);
		}

		// The region a counter's intel covers: the hold, or all of Solstheim for the counter in Raven Rock (the island is
		// not a hold; its dungeons sit under DLC2SolstheimLocation).
		RE::BGSLocation* HoldOf(RE::BGSLocation* a_loc)
		{
			static RE::BGSLocation* solstheim = [] {
				auto* dh = RE::TESDataHandler::GetSingleton();
				return dh ? dh->LookupForm<RE::BGSLocation>(0x016E2A, "Dragonborn.esm") : nullptr;
			}();
			for (auto* l = a_loc; l; l = l->parentLoc) {
				if (l->HasKeywordString("LocTypeHold") || (solstheim && l == solstheim)) return l;
			}
			return nullptr;
		}

		bool Under(const RE::BGSLocation* a_loc, const RE::BGSLocation* a_area)
		{
			for (auto* l = a_loc; l; l = l->parentLoc) {
				if (l == a_area) return true;
			}
			return false;
		}

		// The location's map marker (special ref of type Skyrim.esm MapMarkerRefType 0x10F63C).
		RE::TESObjectREFR* MarkerOf(const RE::BGSLocation* a_loc)
		{
			static const auto* kMapMarkerType = RE::TESForm::LookupByID(0x0010F63C);
			for (auto& sr : a_loc->specialRefs) {
				if (sr.type && sr.type == kMapMarkerType) return RE::TESForm::LookupByID<RE::TESObjectREFR>(sr.refData.refID);
			}
			return nullptr;
		}

		RE::MapMarkerData* MapData(RE::TESObjectREFR* a_marker)
		{
			auto* x = a_marker ? a_marker->extraList.GetByType<RE::ExtraMapMarker>() : nullptr;
			return x ? x->mapData : nullptr;
		}

		// What the scouts say a place is, from its location keywords: architecture (LocSet*) plus who holds it
		// (LocType*), e.g. "Cave · vampires", "Nordic ruin · draugr"; outdoor places keep their natural name
		// ("Bandit camp"). Hamvir's Rest has only LocSetNordicRuin -> "Nordic ruin".
		std::string Kind(const RE::BGSLocation* a_loc)
		{
			static const std::pair<const char*, const char*> arches[] = {
				{ "LocSetCaveIce", "Ice cave" }, { "LocSetCave", "Cave" }, { "LocSetNordicRuin", "Nordic ruin" },
				{ "LocSetDwarvenRuin", "Dwemer ruin" }, { "LocSetMilitaryFort", "Fort" },
			};
			// occupant: plural for "<architecture> · <who>", and the name used for an outdoor place
			static const std::tuple<const char*, const char*, const char*> who[] = {
				{ "LocTypeDragonPriestLair", "a dragon priest", "Dragon priest lair" }, { "LocTypeDragonLair", "a dragon", "Dragon lair" },
				{ "LocTypeDraugrCrypt", "draugr", "Draugr crypt" }, { "LocTypeFalmerHive", "Falmer", "Falmer hive" },
				{ "LocTypeDwarvenAutomatons", "automatons", "Dwemer ruin" }, { "LocTypeVampireLair", "vampires", "Vampire lair" },
				{ "LocTypeWerewolfLair", "werewolves", "Werewolf lair" }, { "LocTypeWerebearLair", "werebears", "Werebear lair" },
				{ "LocTypeWarlockLair", "warlocks", "Warlock lair" }, { "LocTypeHagravenNest", "hagravens", "Hagraven nest" },
				{ "LocTypeForswornCamp", "Forsworn", "Forsworn camp" }, { "LocTypeBanditCamp", "bandits", "Bandit camp" },
				{ "LocTypeGiantCamp", "giants", "Giant camp" }, { "LocTypeSprigganGrove", "spriggans", "Spriggan grove" },
				{ "LocTypeAnimalDen", "beasts", "Beast den" },
			};
			static const std::pair<const char*, const char*> places[] = {
				{ "LocTypeShipwreck", "Shipwreck" }, { "LocTypeMine", "Mine" }, { "LocTypeCastle", "Castle" }, { "LocTypeMilitaryFort", "Fort" },
			};
			// labels translate by keyword: $AG_Kind_<keyword> (a place or architecture), $AG_Who_<keyword> (occupants)
			auto kind = [](std::string_view kw, const char* en) { return Loc::T(std::format("$AG_Kind_{}", kw), en); };
			const char* archKw = nullptr;
			const char* arch = nullptr;
			for (auto& [kw, label] : arches) {
				if (a_loc->HasKeywordString(kw)) { archKw = kw; arch = label; break; }
			}
			for (auto& [kw, plural, name] : who) {
				if (!a_loc->HasKeywordString(kw)) continue;
				if (arch && std::string_view(arch) != name)
					return Loc::F("$AG_Kind_ArchWho", "{} · {}", kind(archKw, arch), Loc::T(std::format("$AG_Who_{}", kw), plural));
				return kind(kw, name);
			}
			if (arch) return kind(archKw, arch);
			for (auto& [kw, label] : places) {
				if (a_loc->HasKeywordString(kw)) return kind(kw, label);
			}
			return Loc::T("$AG_Kind_Unknown", "Occupants unknown");   // nothing in the game data says what holds it
		}

		// Rough direction and distance from the settlement the player is standing in (its map marker), e.g.
		// "half a day's walk northeast". Empty when there is no common worldspace to measure in.
		std::string Bearing(RE::TESObjectREFR* a_marker, bool a_fromHall = false)
		{
			// City worldspaces (WhiterunWorld, ...) sit on Tamriel's coordinates, so compare root worldspaces.
			auto root = [](RE::TESWorldSpace* w) {
				while (w && w->parentWorld) w = w->parentWorld;
				return w;
			};
			RE::TESWorldSpace* world = nullptr;
			RE::NiPoint3       start;
			if (a_fromHall) {   // the hall's cells have no location: measured from where it stands
				world = RE::TESForm::LookupByID<RE::TESWorldSpace>(0x3C);   // Tamriel
				const auto site = Hall::SitePos();   // (the installed hall's site: Riverwood's or Solitude's)
				if (!site) return {};
				start = { site->x, site->y, 0.0f };
			} else {
				auto* pc = RE::PlayerCharacter::GetSingleton();
				auto* here = pc ? pc->GetCurrentLocation() : nullptr;
				RE::TESObjectREFR* from = nullptr;
				for (auto* l = here; l && !from; l = l->parentLoc) {
					if (auto* m = MarkerOf(l)) from = m;
				}
				if (from) {
					world = root(from->GetWorldspace());
					start = from->GetPosition();
				}
			}
			if (!world || !a_marker || !a_marker->GetWorldspace() || world != root(a_marker->GetWorldspace())) return {};
			const auto d = a_marker->GetPosition() - start;
			const float dist = std::sqrt(d.x * d.x + d.y * d.y);
			static const char* dirs[] = { "east", "northeast", "north", "northwest", "west", "southwest", "south", "southeast" };
			static const char* dirKeys[] = { "$AG_Dir_E", "$AG_Dir_NE", "$AG_Dir_N", "$AG_Dir_NW", "$AG_Dir_W", "$AG_Dir_SW", "$AG_Dir_S", "$AG_Dir_SE" };
			const float deg = std::atan2(d.y, d.x) * 57.29578f;   // +x east, +y north
			const int   di = static_cast<int>(std::lround((deg < 0 ? deg + 360.0f : deg) / 45.0f)) % 8;
			const auto  dir = Loc::T(dirKeys[di], dirs[di]);
			const auto  how = dist < 15000.0f ? Loc::T("$AG_Dist_Near", "close by to the") : dist < 40000.0f ? Loc::T("$AG_Dist_Hours", "a few hours' walk")
			                  : dist < 80000.0f ? Loc::T("$AG_Dist_HalfDay", "half a day's walk") : Loc::T("$AG_Dist_Day", "a long day's walk");
			return Loc::F("$AG_Bearing", "{0} {1}", how, dir);   // {0} = distance, {1} = direction
		}

		struct IntelLead
		{
			RE::BGSLocation*   loc;
			RE::TESObjectREFR* marker;
			int                rank;
		};

		std::vector<IntelLead> Leads(bool a_everyHold)
		{
			std::vector<IntelLead> out;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* hold = a_everyHold ? nullptr : HoldOf(pc ? pc->GetCurrentLocation() : nullptr);
			auto* dh = RE::TESDataHandler::GetSingleton();
			if ((!hold && !a_everyHold) || !dh) return out;
			BuildZones();
			for (auto* l : dh->GetFormArray<RE::BGSLocation>()) {
				if (!l || DungeonOf(l) != l || l->IsCleared() || (hold && !Under(l, hold))) continue;
				auto* m = MarkerOf(l);
				auto* md = MapData(m);
				if (!md || md->flags.any(RE::MapMarkerData::Flag::kVisible)) continue;   // already on the map
				if (m->IsDisabled()) continue;   // switched off (a quest has yet to put it there): the map cannot show it
				auto z = g_zoneOf.find(l);
				out.push_back({ l, m, FromLevel(LevelFor(z != g_zoneOf.end() ? z->second : nullptr)) });
			}
			std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.rank != b.rank ? a.rank < b.rank : Name(a.loc) < Name(b.loc); });
			return out;
		}

		void Toast(std::string_view a_title, std::string_view a_sub, int a_rank, PrismaToast::Priority a_p = PrismaToast::Priority::kImportant,
			PrismaToast::Cue a_cue = PrismaToast::Cue::kNone)
		{
			PrismaToast::Show(a_title, a_sub, a_rank >= 0 ? std::format("tex/rank_{}.png", Letter(a_rank)) : std::string{}, a_p, a_cue);
		}

		// ---- the foes of a dungeon (Appraisal II): how many, and what they are
		// Read from the plugins: the game holds a cell's actors only while it is loaded, and the notice comes at the
		// door. Counted: the actors placed in every interior cell of the dungeon, as the load order leaves them (the
		// reader: PluginRefs.h, checked against xEdit by tools/DungeonCensusGate), that start alive and enabled and would
		// fight; plus the actors of its exterior part that are loaded now. Not counted: what a script brings in later.

		// kinds of foe, in the order a foe is sorted (the first that fits). Labels translate as $AG_Foe_<id> (several)
		// and $AG_Foe1_<id> (one); tools/make_translations.py reads this table.
		struct FoeKind
		{
			const char* id;
			const char* several;
			const char* one;
		};
		constexpr FoeKind kFoeKinds[] = {
			{ "Dragons", "dragons", "dragon" }, { "Vampires", "vampires", "vampire" }, { "Undead", "undead", "undead" },
			{ "Daedra", "daedra", "daedra" }, { "Automatons", "automatons", "automaton" }, { "Falmer", "Falmer", "Falmer" },
			{ "Giants", "giants", "giant" }, { "Monsters", "monsters", "monster" }, { "Beasts", "beasts", "beast" },
			{ "Bandits", "bandits", "bandit" }, { "Forsworn", "Forsworn", "Forsworn" }, { "Mages", "mages", "mage" },
			{ "People", "people", "person" },
		};
		enum FoeKindIndex : int { kDragons, kVampires, kUndead, kDaedra, kAutomatons, kFalmer, kGiants, kMonsters, kBeasts, kBandits, kForsworn, kMages, kPeople, kFoeKindCount };
		static_assert(std::size(kFoeKinds) == kFoeKindCount);

		// The record a base form takes one part of its data from: down its template while it uses the template's, and
		// from a leveled actor to its highest-level entry (a list's entries are nearly always one kind of foe).
		RE::TESNPC* Source(RE::TESForm* a_base, RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG a_part)
		{
			auto* f = a_base;
			for (int depth = 0; f && depth < 12; ++depth) {
				if (auto* lev = f->As<RE::TESLevCharacter>()) {
					RE::TESForm* best = nullptr;
					int          bestLevel = -1;
					for (auto& e : lev->entries)
						if (e.form && static_cast<int>(e.level) >= bestLevel) {
							best = e.form;
							bestLevel = e.level;
						}
					f = best;
					continue;
				}
				auto* npc = f->As<RE::TESNPC>();
				if (!npc) return nullptr;
				if (npc->baseTemplateForm && npc->actorData.templateUseFlags.any(a_part)) {
					f = npc->baseTemplateForm;
					continue;
				}
				return npc;
			}
			return nullptr;
		}

		struct KindForms
		{
			RE::TESFaction* player{ nullptr };
			RE::TESFaction *bandit{ nullptr }, *forsworn{ nullptr }, *warlock{ nullptr }, *necromancer{ nullptr };
			std::unordered_set<const RE::TESRace*> falmer, giants, ashSpawn, lurkers;
		};

		const KindForms& Forms()
		{
			static const KindForms k = [] {
				KindForms  r;
				auto*      dh = RE::TESDataHandler::GetSingleton();
				const auto race = [&](std::unordered_set<const RE::TESRace*>& a_set, RE::FormID a_id, std::string_view a_file) {
					if (auto* f = dh ? dh->LookupForm<RE::TESRace>(a_id, a_file) : nullptr) a_set.insert(f);
				};
				const auto faction = [&](RE::FormID a_id) { return dh ? dh->LookupForm<RE::TESFaction>(a_id, "Skyrim.esm") : nullptr; };
				r.player = faction(0x000DB1);   // PlayerFaction
				r.bandit = faction(0x01BCC0);
				r.forsworn = faction(0x043599);
				r.warlock = faction(0x026724);
				r.necromancer = faction(0x034B74);
				race(r.falmer, 0x0131F4, "Skyrim.esm");       // FalmerRace
				race(r.falmer, 0x01AACC, "Dawnguard.esm");    // FalmerFrozenVampRace
				race(r.giants, 0x0131F9, "Skyrim.esm");       // GiantRace (it carries no ActorTypeGiant)
				race(r.giants, 0x0CAE13, "Skyrim.esm");       // C00GiantOutsideWhiterunRace
				race(r.giants, 0x01CAD8, "Dragonborn.esm");   // DLC2GhostFrostGiantRace
				race(r.ashSpawn, 0x01B637, "Dragonborn.esm"); // DLC2AshSpawnRace: tagged ActorTypeDwarven, no machine
				race(r.lurkers, 0x014495, "Dragonborn.esm");  // DLC2LurkerRace: Hermaeus Mora's, untagged
				return r;
			}();
			return k;
		}

		bool InFaction(const RE::TESNPC* a_npc, const RE::TESFaction* a_faction)
		{
			if (!a_npc || !a_faction) return false;
			for (auto& f : a_npc->factions)
				if (f.faction == a_faction && f.rank >= 0) return true;
			return false;
		}

		// Would it fight the player on sight: Very Aggressive or worse; or it guards its ground (an aggro radius, as
		// wolves, bears and spriggans do) and is not a coward (foxes and deer have one too, and flee); or one of its
		// factions counts the player an enemy (dragons). Captives, prisoners and quest people are none of these.
		bool Hostile(RE::TESNPC* a_ai, RE::TESNPC* a_factions)
		{
			if (a_ai) {
				const auto& ai = a_ai->aiData;
				const int   aggression = static_cast<int>(ai.aggression1) | (static_cast<int>(ai.aggression2) << 1);
				const int   confidence = static_cast<int>(ai.confidence1) | (static_cast<int>(ai.confidence2) << 1) | (static_cast<int>(ai.confidence3) << 2);
				if (aggression >= static_cast<int>(RE::ACTOR_AGGRESSION::kVeryAggressive)) return true;
				if (ai.aggroRadiusBehaviour && confidence >= 2) return true;   // 2 = Average
			}
			if (const auto* player = Forms().player; a_factions && player)
				for (auto& f : a_factions->factions) {
					if (!f.faction || f.rank < 0) continue;
					for (auto* r : f.faction->reactions)
						if (r && r->form == player && r->fightReaction == RE::FIGHT_REACTION::kEnemy) return true;
				}
			return false;
		}

		// the kind of foe a base is, or -1 when it would not fight. a_race: a loaded actor's own (else the record's).
		int KindOf(RE::TESForm* a_base, RE::TESRace* a_race = nullptr)
		{
			using Part = RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG;
			auto* traits = Source(a_base, Part::kTraits);
			auto* keywords = Source(a_base, Part::kKeywords);
			auto* factions = Source(a_base, Part::kFactions);
			if (!traits || !Hostile(Source(a_base, Part::kAIData), factions)) return -1;
			auto*       race = a_race ? a_race : traits->race;
			const auto& k = Forms();
			const auto  has = [&](std::string_view a_kw) { return (race && race->HasKeywordString(a_kw)) || (keywords && keywords->HasKeywordString(a_kw)); };
			if (has("ActorTypeDragon")) return kDragons;
			if (has("Vampire")) return kVampires;
			if (k.ashSpawn.contains(race)) return kMonsters;
			if (has("ActorTypeUndead")) return kUndead;
			if (has("ActorTypeDaedra") || k.lurkers.contains(race)) return kDaedra;
			if (has("ActorTypeDwarven")) return kAutomatons;
			if (k.falmer.contains(race)) return kFalmer;
			if (k.giants.contains(race) || has("ActorTypeGiant")) return kGiants;
			if (has("ActorTypeNPC")) {
				if (InFaction(factions, k.bandit)) return kBandits;
				if (InFaction(factions, k.forsworn)) return kForsworn;
				if (InFaction(factions, k.warlock) || InFaction(factions, k.necromancer)) return kMages;
				return kPeople;
			}
			if (has("ActorTypeAnimal")) return kBeasts;
			return kMonsters;
		}

		// "Many foes: undead, bandits, beasts": the band (Single 1, Few 2-6, Handful 7-15, Many 16+) and up to three kinds,
		// the largest first. Empty when nothing would fight.
		std::string FoesLine(const std::array<int, kFoeKindCount>& a_counts)
		{
			int total = 0;
			for (int n : a_counts) total += n;
			if (total <= 0) return {};
			std::vector<int> kinds;
			for (int i = 0; i < kFoeKindCount; ++i)
				if (a_counts[i] > 0) kinds.push_back(i);
			std::stable_sort(kinds.begin(), kinds.end(), [&](int a, int b) { return a_counts[a] > a_counts[b]; });
			if (kinds.size() > 3) kinds.resize(3);
			std::vector<std::string> names;
			for (int i : kinds) {
				const auto& f = kFoeKinds[i];
				names.push_back(total == 1 ? Loc::T(std::format("$AG_Foe1_{}", f.id), f.one) : Loc::T(std::format("$AG_Foe_{}", f.id), f.several));
			}
			// the whole list is one key, so a language words and orders it as it needs
			const std::string list = names.size() == 1 ? names[0]
			                         : names.size() == 2 ? Loc::F("$AG_List2", "{}, {}", names[0], names[1])
			                                             : Loc::F("$AG_List3", "{}, {}, {}", names[0], names[1], names[2]);
			if (total == 1) return Loc::F("$AG_Toast_Foes1", "Single foe: {}", list);
			if (total <= 6) return Loc::F("$AG_Toast_FoesFew", "Few foes: {}", list);
			if (total <= 15) return Loc::F("$AG_Toast_FoesHandful", "Handful of foes: {}", list);
			return Loc::F("$AG_Toast_FoesMany", "Many foes: {}", list);
		}

		// One plugin to read for a census: the in-file IDs of the dungeon's cells it writes, and the origin of each top
		// byte of an ID written in it (its masters, then itself) as an index into the census's table of plugins.
		struct CensusFile
		{
			std::string                     name, path;
			std::unordered_set<std::uint32_t> cells;
			std::vector<std::uint32_t>      origins;
		};

		struct Census
		{
			RE::BGSLocation*                                        dungeon{ nullptr };
			std::vector<RE::TESFile*>                               table;   // origin index -> plugin
			std::vector<CensusFile>                                 files;   // in load order
			std::unordered_map<PluginRefs::Key, PluginRefs::Placed> placed;
			std::vector<std::string>                                errors;
			double                                                  ms{ 0.0 };
		};

		// On the game's thread: which plugins write the dungeon's interior cells, and the cells' IDs as each writes them.
		std::shared_ptr<Census> PlanCensus(RE::BGSLocation* a_dungeon)
		{
			auto c = std::make_shared<Census>();
			c->dungeon = a_dungeon;
			BuildZones();
			const auto it = g_cellsOf.find(a_dungeon);
			if (it == g_cellsOf.end()) return c;
			auto origin = [&](RE::TESFile* a_file) {
				const auto at = std::ranges::find(c->table, a_file);
				if (at != c->table.end()) return static_cast<std::uint32_t>(at - c->table.begin());
				c->table.push_back(a_file);
				return static_cast<std::uint32_t>(c->table.size() - 1);
			};
			std::unordered_map<RE::TESFile*, std::size_t> fileAt;
			for (auto* cell : it->second) {
				auto* own = cell->GetFile(0);
				const auto* files = cell->sourceFiles.array;
				if (!own || !files) continue;
				const std::uint32_t object = cell->GetFormID() & (own->IsLight() ? 0xFFFu : 0xFFFFFFu);
				for (std::uint32_t i = 0; i < files->size(); ++i) {
					auto* file = (*files)[i];
					if (!file) continue;
					std::uint32_t hi = file->masterCount;   // the cell is the file's own
					if (file != own) {
						hi = UINT32_MAX;
						for (std::uint32_t m = 0; m < file->masterCount && file->masterPtrs; ++m)
							if (file->masterPtrs[m] == own) hi = m;
						if (hi == UINT32_MAX) continue;
					}
					auto [slot, added] = fileAt.try_emplace(file, c->files.size());
					if (added) {
						CensusFile f;
						f.name = std::string(file->GetFilename());
						f.path = "Data\\" + f.name;
						for (std::uint32_t m = 0; m < file->masterCount; ++m) f.origins.push_back(file->masterPtrs ? origin(file->masterPtrs[m]) : 0);
						f.origins.push_back(origin(file));
						c->files.push_back(std::move(f));
					}
					c->files[slot->second].cells.insert((hi << 24) | object);
				}
			}
			// the game's load order, which the merge follows: the data handler's list of files (a light plugin's index does
			// not say where it stands among the others)
			std::unordered_map<const RE::TESFile*, int> position;
			if (auto* dh = RE::TESDataHandler::GetSingleton()) {
				int n = 0;
				for (auto* f : dh->files) position[f] = n++;
			}
			auto at = [&](const CensusFile& a_f) {
				const auto p = position.find(c->table[a_f.origins.back()]);
				return p != position.end() ? p->second : INT_MAX;
			};
			std::ranges::stable_sort(c->files, [&](const CensusFile& a, const CensusFile& b) { return at(a) < at(b); });
			return c;
		}

		// Off the game's thread: read and merge. Touches nothing of the game's.
		void ReadCensus(Census& a_c)
		{
			const auto t0 = std::chrono::steady_clock::now();
			for (auto& f : a_c.files) {
				std::vector<PluginRefs::Actor> actors;
				std::string                    error;
				if (!PluginRefs::ReadInteriorActors(f.path, f.cells, actors, error)) {
					a_c.errors.push_back(std::format("{}: {}", f.name, error));
					continue;
				}
				PluginRefs::Merge(actors, f.origins, a_c.placed);
			}
			a_c.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		}

		// On the game's thread again: what each placed actor is, whether it starts alive and enabled (the game's own state
		// for one in memory), and the loaded actors of the dungeon's exterior part.
		std::array<int, kFoeKindCount> CountFoes(const Census& a_c, int& a_compressed)
		{
			std::array<int, kFoeKindCount> counts{};
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto form = [&](PluginRefs::Key a_key) -> RE::TESForm* {
				const auto o = PluginRefs::Origin(a_key);
				return dh && o < a_c.table.size() ? dh->LookupForm(PluginRefs::Object(a_key), a_c.table[o]->GetFilename()) : nullptr;
			};
			for (const auto& [key, p] : a_c.placed) {
				if (p.flags & PluginRefs::kCompressed) {
					++a_compressed;
					continue;
				}
				if (auto* ref = form(key) ? form(key)->AsReference() : nullptr) {   // in memory: its state now
					if (ref->IsDisabled() || ref->IsDead()) continue;
				} else {
					if (p.flags & (PluginRefs::kStartsDead | PluginRefs::kInitiallyDisabled)) continue;
					if (auto* parent = p.parent && form(p.parent) ? form(p.parent)->AsReference() : nullptr)
						if (parent->IsDisabled() != p.opposite) continue;   // switched off with its enable parent
				}
				if (const int k = KindOf(p.base ? form(p.base) : nullptr); k >= 0) ++counts[k];
			}
			if (auto* tes = RE::TES::GetSingleton()) {
				tes->ForEachReference([&](RE::TESObjectREFR* a_ref) {
					auto* a = a_ref ? a_ref->As<RE::Actor>() : nullptr;
					auto* cell = a ? a->GetParentCell() : nullptr;
					if (!a || !cell || cell->IsInteriorCell() || a->IsPlayerRef() || a->IsDead() || a->IsDisabled() || a->IsPlayerTeammate())
						return RE::BSContainer::ForEachResult::kContinue;
					if (DungeonOf(a->GetEditorLocation()) != a_c.dungeon) return RE::BSContainer::ForEachResult::kContinue;
					if (const int k = KindOf(a->GetActorBase(), a->GetRace()); k >= 0) ++counts[k];
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			// a dragon lair's dragon is brought by a quest, not placed: the lair itself says one is there
			if (counts[kDragons] == 0 && a_c.dungeon->HasKeywordString("LocTypeDragonLair")) counts[kDragons] = 1;
			return counts;
		}

		void OnEntered(RE::BGSLocation* a_dungeon)
		{
			// Reading a dungeon's threat rank is Appraisal (the Guild skill bought at the counter), as it is for the ranks
			// on names and health bars: a player who has not registered, or a member without Appraisal I, is told nothing.
			// The dungeon is not marked as visited either, so its first-visit notice comes on the first visit with it.
			if (!Guild::Registered() || Guild::AppraisalLevel() < 1) return;
			const auto key = Adventurers::StableKey(a_dungeon);
			int  rank;
			bool first = false;
			{
				std::lock_guard l(g_lock);
				auto it = g_visited.find(key);
				if (it == g_visited.end()) {
					rank = FromLevel(LevelHere());
					g_visited[key] = rank;
					first = true;
				} else {
					rank = it->second;
				}
			}
			const auto name = Name(a_dungeon);
			const bool cleared = a_dungeon->IsCleared();
			const int  guild = Guild::Rank();
			if (first) {
				std::string sub = Loc::F("$AG_Toast_DungeonSub", "{} · Threat Rank {}", name, Letter(rank));
				if (guild >= 0 && rank > guild) sub += Loc::T("$AG_Toast_BeyondRank", " · beyond your guild rank");
				auto title = cleared ? Loc::T("$AG_Toast_DungeonCleared2", "DUNGEON (CLEARED)") : Loc::T("$AG_Toast_Dungeon", "DUNGEON");
				const auto key2 = key;
				const int  level = LevelHere();
				// Appraisal II also tells how many foes hold it and what they are: counted off the game's thread, then the
				// notice (a fraction of a second later than without it). A cleared dungeon has nothing left to count.
				if (Guild::AppraisalLevel() >= 2 && !cleared) {
					auto census = PlanCensus(a_dungeon);
					std::thread([census, title = std::move(title), sub = std::move(sub), rank, name, key2, level]() mutable {
						ReadCensus(*census);
						SKSE::GetTaskInterface()->AddTask([census, title = std::move(title), sub = std::move(sub), rank, name, key2, level]() {
							int        compressed = 0;
							const auto line = FoesLine(CountFoes(*census, compressed));
							for (auto& e : census->errors) SKSE::log::warn("Dungeons: {} could not be read for its foes ({}) - its notice has no count", e, name);
							std::vector<std::string> lines;
							if (!line.empty() && census->errors.empty()) lines.push_back(line);
							PrismaToast::Show(title, sub, std::format("tex/rank_{}.png", Letter(rank)), PrismaToast::Priority::kImportant, PrismaToast::Cue::kDungeonEntered, lines);
							SKSE::log::info("Dungeons: entered {} [{}] rank {} (level {}) - first visit; foes from {} plugins in {:.0f} ms: {}{}", name, key2, Letter(rank),
								level, census->files.size(), census->ms, line.empty() ? "none" : line, compressed ? std::format(" ({} compressed records not read)", compressed) : "");
						});
					}).detach();
					return;
				}
				Toast(title, sub, rank, PrismaToast::Priority::kImportant, PrismaToast::Cue::kDungeonEntered);
			} else {
				RE::SendHUDMessage::ShowHUDMessage((cleared ? Loc::F("$AG_Hud_DungeonCleared", "{} - Threat Rank {} (cleared)", name, Letter(rank))
				                                             : Loc::F("$AG_Hud_Dungeon", "{} - Threat Rank {}", name, Letter(rank))).c_str());
			}
			SKSE::log::info("Dungeons: entered {} [{}] rank {} (level {}){}", name, key, Letter(rank), LevelHere(), first ? " - first visit" : "");
		}

		std::string CounterCityOf(RE::BGSLocation* a_loc);  // below, with the hold stamps

		void OnCleared(RE::BGSLocation* a_dungeon)
		{
			if (!a_dungeon) return;
			const auto key = Adventurers::StableKey(a_dungeon);
			// asked before g_lock is taken: the Guild has a lock of its own, and code that holds it calls in here
			// (ClearedCount for the ledger, Save). Taking the two in both orders is a deadlock waiting for its moment.
			const bool member = Guild::Registered();
			int rank;
			{
				std::lock_guard l(g_lock);
				if (!g_reported.insert(key).second) return;  // paid once per save
				auto it = g_visited.find(key);
				rank = it != g_visited.end() ? it->second : FromLevel(LevelHere());
				g_visited[key] = rank;
				if (member) g_waiting.insert(key);  // the Guild counts it once the report below is handed in
			}
			const auto name = Name(a_dungeon);
			if (member) {
				// a tag-along's job (TagAlong.cpp): the clear's gold and Merit are the party's; the report pays its Reputation only
				const bool tagJob = TagAlong::JobAt(a_dungeon);
				const int  gold = tagJob ? 0 : Guild::DungeonGold(rank), merit = tagJob ? 0 : Guild::DungeonMerit(rank), rep = Guild::DungeonRep(rank);
				Guild::AddReport("dungeon", Loc::F("$AG_Report_Cleared", "Cleared {}", name), Loc::F("$AG_Report_DungeonDetail", "Threat Rank {} dungeon", Letter(rank)), gold, merit, rep, key);
				// a member is always told to report it; the rank (and its badge) only with Appraisal. A tag-along's job there
				// (TagAlong.cpp): its share on the same toast, one toast not two (2026-12-02)
				const auto share = TagAlong::ClearedLine(a_dungeon, rank);
				const std::vector<std::string> lines = share.empty() ? std::vector<std::string>{} : std::vector<std::string>{ share };
				if (Guild::AppraisalLevel() >= 1)
					PrismaToast::Show(Loc::T("$AG_Toast_Cleared", "DUNGEON CLEARED"), Loc::F("$AG_Toast_ClearedReport", "{} · Rank {} · report to the Guild for your reward", name, Letter(rank)),
						std::format("tex/rank_{}.png", Letter(rank)), PrismaToast::Priority::kImportant, PrismaToast::Cue::kComplete, lines);
				else
					PrismaToast::Show(Loc::T("$AG_Toast_Cleared", "DUNGEON CLEARED"), Loc::F("$AG_Toast_ClearedReportPlain", "{} · report to the Guild for your reward", name), {},
						PrismaToast::Priority::kImportant, PrismaToast::Cue::kComplete, lines);
				if (!share.empty()) RE::SendHUDMessage::ShowHUDMessage(share.c_str());
				Guild::Notify("AG_DungeonCleared", name, static_cast<float>(rank));
				// an outdoor camp pays the party less Renown than a dungeon: the game's own
				// location types mark them
				const bool camp = a_dungeon->HasKeywordString("LocTypeBanditCamp") || a_dungeon->HasKeywordString("LocTypeGiantCamp") ||
				                  a_dungeon->HasKeywordString("LocTypeForswornCamp");
				Party::OnDungeonCleared(rank, camp);
				if (Counter::IsOpen()) Counter::Refresh();
			}
			// not registered: no notice (1.1.0; it used to show the rank and that the Guild pays for clears)
			SKSE::log::info("Dungeons: cleared {} [{}] rank {}", name, key, Letter(rank));
		}

		// The location the "Dungeons Cleared" stat is about: the dungeon the player stands in (walking up to the
		// first one flagged cleared, since a boss chamber may be a child location), else the last one entered.
		RE::BGSLocation* ClearedHere()
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			for (auto* l = pc ? pc->GetCurrentLocation() : nullptr; l; l = l->parentLoc) {
				if (Clearable(l) && l->IsCleared()) return l;
			}
			if (auto* d = DungeonOf(pc ? pc->GetCurrentLocation() : nullptr)) return d;
			return g_current;
		}

		// The player is somewhere new (or a game was just loaded): the hold may have changed, time-based globals catch up,
		// and a dungeon entered is noted. On the game's thread.
		void Arrived()
		{
			Guild::SyncStampMarks();
			Guild::SyncGlobals();  // time-based globals (recent-promotion gossip)
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* d = DungeonOf(pc ? pc->GetCurrentLocation() : nullptr);
			if (d == g_current) return;
			g_current = d;
			if (d) {
				OnEntered(d);
				Fallen::OnDungeonEntered(d);  // now and then a fresh adventurer's body inside
			}
		}

		class Sink :
			public RE::BSTEventSink<RE::TESActorLocationChangeEvent>,
			public RE::BSTEventSink<RE::TESTrackedStatsEvent>
		{
		public:
			static Sink* Get()
			{
				static Sink s;
				return &s;
			}

			// Any actor's change of location, from the game's script event source; only the player's is kept. Until
			// 1.5.0 this listened to the player's own cell events (PlayerCharacter::AsBGSActorCellEventSource), whose
			// place in memory CommonLib puts 8 bytes wrong on Anniversary Edition builds before 1.6.629: adding a sink
			// there never returned and the game hung on its first loading screen (1.6.353, Nexus, 2026-10-16).
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActorLocationChangeEvent* a_e, RE::BSTEventSource<RE::TESActorLocationChangeEvent>*) override
			{
				if (!a_e || !a_e->actor || !a_e->actor->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
				const Diag::Timed timed("noting that the player changed location");
				SKSE::GetTaskInterface()->AddTask(Arrived);
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESTrackedStatsEvent* a_e, RE::BSTEventSource<RE::TESTrackedStatsEvent>*) override
			{
				if (a_e && a_e->stat == "Dungeons Cleared") {
					SKSE::GetTaskInterface()->AddTask([] { OnCleared(ClearedHere()); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void OnGameLoaded() { Arrived(); }

	void Install()
	{
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESActorLocationChangeEvent>(Sink::Get());
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESTrackedStatsEvent>(Sink::Get());
		SKSE::log::info("Dungeons: watching location changes and Dungeons Cleared");
		// which map markers start switched off, read now: after a save loads, a marker only says whether it is off today
		const auto t0 = std::chrono::steady_clock::now();
		g_questMarkers.clear();
		int markers = 0;
		{
			const auto& [map, lock] = RE::TESForm::GetAllForms();
			RE::BSReadLockGuard l{ lock };
			if (map)
				for (auto& [id, form] : *map) {
					auto* ref = form ? form->As<RE::TESObjectREFR>() : nullptr;
					if (!ref || !ref->extraList.HasType(RE::ExtraDataType::kMapMarker)) continue;
					++markers;
					if (ref->IsDisabled()) g_questMarkers.insert(id);
				}
		}
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		SKSE::log::info("Dungeons: {} of {} map markers start switched off (a quest puts them on the map, never sold as intel), read in {} ms",
			static_cast<int>(g_questMarkers.size()), markers, static_cast<int>(ms));
	}

	int ClearedCount()
	{
		std::lock_guard l(g_lock);
		return static_cast<int>(g_reported.size());
	}

	namespace
	{
		// the hold each counter serves: the game's own hold locations (Skyrim.esm), and Solstheim for Raven Rock
		struct CounterHold { const char* city; RE::FormID id; const char* plugin; };
		constexpr CounterHold kCounterHolds[]{ { "Whiterun", 0x016772, "Skyrim.esm" }, { "Solitude", 0x016770, "Skyrim.esm" }, { "Windhelm", 0x01676A, "Skyrim.esm" },
			{ "Riften", 0x01676C, "Skyrim.esm" }, { "Markarth", 0x016769, "Skyrim.esm" }, { "Falkreath", 0x01676F, "Skyrim.esm" }, { "Morthal", 0x01676E, "Skyrim.esm" },
			{ "Dawnstar", 0x01676D, "Skyrim.esm" }, { "Winterhold", 0x01676B, "Skyrim.esm" }, { "Raven Rock", 0x016E2A, "Dragonborn.esm" } };

		// the city whose counter serves the hold a place is in ("" when it is in none)
		std::string CounterCityOf(RE::BGSLocation* a_loc)
		{
			auto* hold = HoldOf(a_loc);
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!hold || !dh) return {};
			for (auto& h : kCounterHolds)
				if (dh->LookupForm<RE::BGSLocation>(h.id, h.plugin) == hold) return h.city;
			return {};
		}
	}

	namespace
	{
		// The cleared dungeons of a hold: the ones whose report is still waiting, or the ones the Guild has on record.
		// A dungeon whose mod is gone, or that sits in no hold, counts for none.
		int CountIn(RE::BGSLocation* a_hold, bool a_waiting)
		{
			std::vector<std::string> keys;
			{
				std::lock_guard l(g_lock);
				for (auto& k : g_reported)
					if (g_waiting.contains(k) == a_waiting) keys.push_back(k);
			}
			int n = 0;
			for (auto& k : keys) {
				auto* form = Adventurers::FormOfKey(k);
				auto* loc = form ? form->As<RE::BGSLocation>() : nullptr;
				if (loc && HoldOf(loc) == a_hold) ++n;
			}
			return n;
		}
	}

	int ClearedIn(const std::string& a_city)
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		RE::BGSLocation* hold = nullptr;
		for (auto& h : kCounterHolds)
			if (a_city == h.city && dh) hold = dh->LookupForm<RE::BGSLocation>(h.id, h.plugin);
		if (!hold) return -1;
		return CountIn(hold, false);
	}

	std::string CityOf(RE::BGSLocation* a_loc) { return CounterCityOf(a_loc); }

	const std::vector<std::pair<std::string, RE::FormID>>& CounterHolds()
	{
		static const auto holds = [] {
			std::vector<std::pair<std::string, RE::FormID>> out;
			auto* dh = RE::TESDataHandler::GetSingleton();
			for (auto& h : kCounterHolds)
				if (auto* loc = dh ? dh->LookupForm<RE::BGSLocation>(h.id, h.plugin) : nullptr) out.emplace_back(h.city, loc->GetFormID());
			return out;
		}();
		return holds;
	}

	int RankOf(const RE::BGSLocation* a_loc)
	{
		if (!a_loc) return -1;
		BuildZones();
		const auto z = g_zoneOf.find(a_loc);
		return z != g_zoneOf.end() && z->second ? FromLevel(LevelFor(z->second)) : -1;
	}

	std::string CityHere()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		return pc ? CounterCityOf(pc->GetCurrentLocation()) : std::string();
	}

	int WaitingIn(const std::string& a_city)
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		RE::BGSLocation* hold = nullptr;
		for (auto& h : kCounterHolds)
			if (a_city == h.city && dh) hold = dh->LookupForm<RE::BGSLocation>(h.id, h.plugin);
		return hold ? CountIn(hold, true) : 0;
	}

	std::vector<std::string> HandIn(const std::vector<std::string>& a_keys)
	{
		std::vector<std::string> earned;
		if (a_keys.empty()) return earned;
		const int need = Guild::StampDungeons();
		std::vector<std::pair<std::string, int>> before;
		for (auto& h : kCounterHolds) before.emplace_back(h.city, ClearedIn(h.city));
		{
			std::lock_guard l(g_lock);
			for (auto& k : a_keys) g_waiting.erase(k);
		}
		for (auto& [city, was] : before)
			if (was >= 0 && was < need && ClearedIn(city) >= need) earned.push_back(city);
		return earned;
	}

	void SetNotDungeons(std::vector<std::string> a_keys)
	{
		g_notDungeonKeys = std::move(a_keys);
		g_notDungeonsResolved = false;
	}

	nlohmann::json Save()
	{
		std::lock_guard l(g_lock);
		return { { "visited", g_visited }, { "reported", std::vector<std::string>(g_reported.begin(), g_reported.end()) },
			{ "waiting", std::vector<std::string>(g_waiting.begin(), g_waiting.end()) } };
	}

	void Load(const nlohmann::json& a_j)
	{
		std::lock_guard l(g_lock);
		g_visited.clear();
		g_reported.clear();
		g_waiting.clear();
		g_current = nullptr;
		try {
			// keys from before 1.1.0 are corrected (Adventurers::StableKey), so a dungeon keeps its record
			if (a_j.contains("visited"))
				for (auto& [k, v] : a_j.at("visited").get<std::unordered_map<std::string, int>>()) g_visited[Adventurers::CanonicalKey(k)] = v;
			for (auto& k : a_j.value("reported", nlohmann::json::array())) g_reported.insert(Adventurers::CanonicalKey(k.get<std::string>()));
			// absent in a save from before 1.5.0: then every cleared dungeon counts as reported
			for (auto& k : a_j.value("waiting", nlohmann::json::array())) g_waiting.insert(Adventurers::CanonicalKey(k.get<std::string>()));
		} catch (const std::exception& e) {
			SKSE::log::error("Dungeons: co-save parse error: {}", e.what());
		}
	}

	void Revert()
	{
		std::lock_guard l(g_lock);
		g_visited.clear();
		g_reported.clear();
		g_waiting.clear();
		g_current = nullptr;
	}

	nlohmann::json IntelServices(int a_merit, bool a_registered, bool a_everyHold)
	{
		auto rows = nlohmann::json::array();
		const int guild = Guild::WorkRank();   // like missives: only work the player may take (none before registering)
		for (auto& lead : Leads(a_everyHold)) {
			if (lead.rank > guild) continue;
			const auto city = a_everyHold ? CounterCityOf(lead.loc) : std::string();
			if (a_everyHold && city.empty()) continue;   // in no hold: no filter would find it
			const int cost = Guild::IntelMerit(lead.rank);
			std::string note = !a_registered ? Loc::T("$AG_Note_RegisterFirst", "Register first") : (a_merit < cost ? Loc::T("$AG_Note_NoMerit", "Not enough Merit") : "");
			const auto where = Bearing(lead.marker, a_everyHold);
			rows.push_back({ { "section", Loc::T("$AG_Sec_Intel", "Intel") }, { "sectionId", "Intel" }, { "id", std::format("intel:{:08X}", lead.loc->GetFormID()) },
				{ "group", "dungeon" }, { "name", Name(lead.loc) }, { "tier", std::string(1, Letter(lead.rank)) },
				{ "desc", where.empty() ? Kind(lead.loc) : Loc::F("$AG_Intel_Desc", "{} · {}", Kind(lead.loc), where) },
				{ "cost", cost }, { "available", note.empty() }, { "note", note } });
			if (a_everyHold) rows.back()["city"] = city;
		}
		return rows;
	}

	// ---------------------------------------------------------------- points of interest
	namespace
	{
		struct PoiCategory
		{
			std::string                   id, name;
			int                           merit{ 5 };
			std::unordered_set<int>       types;   // map marker icons (RE::MARKER_TYPE)
			std::vector<std::string>      placeKeys;
			std::unordered_set<RE::FormID> places;  // marker references named outright
		};
		struct Poi
		{
			RE::TESObjectREFR* marker{ nullptr };
			int                category{ -1 };
			RE::BGSLocation*   hold{ nullptr };
		};
		bool                           g_poiEnabled{ true };
		std::vector<PoiCategory>       g_poiCats;
		std::vector<std::string>       g_poiNeverKeys;
		std::vector<Poi>               g_pois;
		bool                           g_poisBuilt{ false };

		int MarkerType(std::string_view a_name)
		{
			static const std::unordered_map<std::string_view, int> m{
				{ "Camp", 5 }, { "Shipwreck", 9 }, { "Grove", 10 }, { "Landmark", 11 }, { "Farm", 13 }, { "WoodMill", 14 }, { "Mine", 15 },
				{ "Doomstone", 18 }, { "WheatMill", 19 }, { "Smelter", 20 }, { "Stable", 21 }, { "ImperialTower", 22 }, { "Clearing", 23 },
				{ "Pass", 24 }, { "Altar", 25 }, { "Rock", 26 }, { "Lighthouse", 27 }, { "OrcStronghold", 28 }, { "GiantCamp", 29 },
				{ "Shack", 30 }, { "NordicTower", 31 }, { "NordicDwelling", 32 }, { "Docks", 33 }, { "Shrine", 34 }, { "Settlement", 3 },
			};
			auto it = m.find(a_name);
			return it == m.end() ? -1 : it->second;
		}

		// Every map marker in the game (other mods' too), sorted into the categories once per session. A marker whose
		// location is a dungeon is the Dungeons tab's business. A marker with no location takes the hold of the
		// nearest marker that has one.
		void BuildPois()
		{
			if (g_poisBuilt) return;
			g_poisBuilt = true;
			g_pois.clear();
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!dh || !g_poiEnabled || g_poiCats.empty()) return;
			for (auto& c : g_poiCats) {
				c.places.clear();
				for (auto& k : c.placeKeys)
					if (auto* f = Adventurers::FormOfKey(k)) c.places.insert(f->GetFormID());
			}
			std::unordered_set<RE::FormID> never;
			for (auto& k : g_poiNeverKeys)
				if (auto* f = Adventurers::FormOfKey(k)) never.insert(f->GetFormID());
			std::unordered_map<RE::FormID, RE::BGSLocation*> locOf;   // marker reference -> its location
			for (auto* l : dh->GetFormArray<RE::BGSLocation>())
				if (l)
					if (auto* m = MarkerOf(l)) locOf.emplace(m->GetFormID(), l);

			std::vector<RE::TESObjectREFR*> markers;
			{
				const auto& [map, lock] = RE::TESForm::GetAllForms();
				RE::BSReadLockGuard l{ lock };
				if (map)
					for (auto& [id, form] : *map) {
						auto* ref = form ? form->As<RE::TESObjectREFR>() : nullptr;
						if (ref && ref->extraList.HasType(RE::ExtraDataType::kMapMarker)) markers.push_back(ref);
					}
			}
			auto root = [](RE::TESWorldSpace* w) {
				while (w && w->parentWorld) w = w->parentWorld;
				return w;
			};
			struct Anchor { RE::TESWorldSpace* world; RE::NiPoint3 pos; RE::BGSLocation* hold; };
			std::vector<Anchor> anchors;
			for (auto* m : markers) {
				auto it = locOf.find(m->GetFormID());
				if (auto* h = it != locOf.end() ? HoldOf(it->second) : nullptr) anchors.push_back({ root(m->GetWorldspace()), m->GetPosition(), h });
			}
			int quest = 0;
			for (auto* m : markers) {
				auto* md = MapData(m);
				if (!md || never.contains(m->GetFormID())) continue;
				const char* nm = md->locationName.GetFullName();
				if (!nm || !*nm) continue;
				auto  lit = locOf.find(m->GetFormID());
				auto* loc = lit != locOf.end() ? lit->second : nullptr;
				int   cat = -1;
				for (int i = 0; i < static_cast<int>(g_poiCats.size()) && cat < 0; ++i)
					if (g_poiCats[i].places.contains(m->GetFormID())) cat = i;
				const bool named = cat >= 0;
				const int  type = static_cast<int>(md->type.underlying());
				for (int i = 0; i < static_cast<int>(g_poiCats.size()) && cat < 0; ++i)
					if (g_poiCats[i].types.contains(type)) cat = i;
				if (cat < 0) continue;
				if (!named && loc && DungeonOf(loc)) continue;   // a dungeon (or inside a town): not ours
				// a place a quest unlocks: it starts switched off, or something else switches it on (an enable parent:
				// every airship mooring of Legacy of the Dragonborn). Never sold, even once the quest has run.
				if (!named && (g_questMarkers.contains(m->GetFormID()) || m->extraList.HasType(RE::ExtraDataType::kEnableStateParent))) {
					++quest;
					continue;
				}
				RE::BGSLocation* hold = loc ? HoldOf(loc) : nullptr;
				if (!hold) {
					float best = 0.0f;
					for (auto& a : anchors) {
						if (a.world != root(m->GetWorldspace())) continue;
						const auto  d = a.pos - m->GetPosition();
						const float dd = d.x * d.x + d.y * d.y;
						if (!hold || dd < best) { hold = a.hold; best = dd; }
					}
				}
				if (hold) g_pois.push_back({ m, cat, hold });
			}
			SKSE::log::info("Dungeons: {} points of interest in {} categories (of {} map markers; {} more are unlocked by quests and left out)",
				g_pois.size(), g_poiCats.size(), markers.size(), quest);
		}

		std::string PoiName(RE::TESObjectREFR* a_marker)
		{
			auto*       md = MapData(a_marker);
			const char* n = md ? md->locationName.GetFullName() : nullptr;
			return n && *n ? n : "";
		}
		std::string CategoryName(const PoiCategory& a_c) { return Loc::T("$AG_Poi_" + a_c.id, a_c.name); }
	}

	void SetPointsOfInterest(const nlohmann::json& a_cfg)
	{
		g_poiEnabled = a_cfg.value("enabled", true);
		g_poiCats.clear();
		g_poiNeverKeys = a_cfg.value("never", std::vector<std::string>{});
		for (auto& c : a_cfg.value("categories", nlohmann::json::array())) {
			PoiCategory pc;
			pc.id = c.value("id", "");
			pc.name = c.value("name", pc.id);
			pc.merit = std::max(0, c.value("merit", 5));
			for (auto& t : c.value("markers", nlohmann::json::array()))
				if (const int v = t.is_number_integer() ? t.get<int>() : MarkerType(t.get<std::string>()); v >= 0) pc.types.insert(v);
				else SKSE::log::warn("Dungeons: pointsOfInterest '{}': unknown map marker type {}", pc.id, t.dump());
			pc.placeKeys = c.value("places", std::vector<std::string>{});
			if (!pc.id.empty()) g_poiCats.push_back(std::move(pc));
		}
		g_poisBuilt = false;
	}

	nlohmann::json PoiServices(int a_merit, bool a_registered, bool a_everyHold)
	{
		auto rows = nlohmann::json::array();
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* hold = a_everyHold ? nullptr : HoldOf(pc ? pc->GetCurrentLocation() : nullptr);
		if (!hold && !a_everyHold) return rows;
		BuildPois();
		std::vector<const Poi*> here;
		for (auto& p : g_pois) {
			auto* md = MapData(p.marker);
			if ((hold && p.hold != hold) || !md || md->flags.any(RE::MapMarkerData::Flag::kVisible)) continue;   // elsewhere, or already on the map
			if (p.marker->IsDisabled()) continue;   // switched off: the map cannot show it
			here.push_back(&p);
		}
		std::sort(here.begin(), here.end(), [](auto* a, auto* b) { return a->category != b->category ? a->category < b->category : PoiName(a->marker) < PoiName(b->marker); });
		for (auto* p : here) {
			auto&      cat = g_poiCats[p->category];
			const auto note = !a_registered ? Loc::T("$AG_Note_RegisterFirst", "Register first") : (a_merit < cat.merit ? Loc::T("$AG_Note_NoMerit", "Not enough Merit") : "");
			const auto city = a_everyHold ? CounterCityOf(p->hold) : std::string();
			if (a_everyHold && city.empty()) continue;   // in no hold: no filter would find it
			const auto where = Bearing(p->marker, a_everyHold);
			rows.push_back({ { "section", Loc::T("$AG_Sec_Intel", "Intel") }, { "sectionId", "Intel" }, { "group", "poi" },
				{ "id", std::format("poi:{:08X}", p->marker->GetFormID()) }, { "name", PoiName(p->marker) },
				{ "desc", where.empty() ? CategoryName(cat) : Loc::F("$AG_Intel_Desc", "{} · {}", CategoryName(cat), where) },
				{ "cost", cat.merit }, { "available", note.empty() }, { "note", note } });
			if (a_everyHold) rows.back()["city"] = city;
		}
		return rows;
	}

	std::string BuyPoi(const std::string& a_id)
	{
		RE::FormID id = 0;
		try {
			id = static_cast<RE::FormID>(std::stoul(a_id.substr(4), nullptr, 16));
		} catch (...) {}
		BuildPois();
		const Poi* poi = nullptr;
		for (auto& p : g_pois)
			if (p.marker->GetFormID() == id) poi = &p;
		auto* md = poi ? MapData(poi->marker) : nullptr;
		if (!md) return Loc::T("$AG_Intel_Nothing", "The Guild has nothing on that place.");
		if (poi->marker->IsDisabled()) return Loc::T("$AG_Intel_Nothing", "The Guild has nothing on that place.");
		const auto name = PoiName(poi->marker);
		if (md->flags.any(RE::MapMarkerData::Flag::kVisible)) return Loc::F("$AG_Intel_Known", "{} is already on your map.", name);
		const int cost = g_poiCats[poi->category].merit;
		if (!Guild::TrySpendMerit(cost, Loc::F("$AG_Log_Poi", "Bought intel on {} for {} Merit.", name, cost)))
			return Loc::F("$AG_Intel_Cost", "Intel on {} costs {} Merit.", name, cost);
		md->SetVisible(true);
		if (auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			vm->DispatchStaticCall("AG_QuestHelper", "RevealMarker", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(poi->marker)), cb);
		}
		SKSE::log::info("Dungeons: point of interest bought - {} ({}, {} merit)", name, g_poiCats[poi->category].id, cost);
		return Loc::F("$AG_Poi_Bought", "{} is marked on your map. {} Merit spent.", name, cost);
	}

	std::string BuyIntel(const std::string& a_id)
	{
		RE::BGSLocation* loc = nullptr;
		try {
			loc = RE::TESForm::LookupByID<RE::BGSLocation>(static_cast<RE::FormID>(std::stoul(a_id.substr(6), nullptr, 16)));
		} catch (...) {}
		if (!loc) return Loc::T("$AG_Intel_Nothing", "The Guild has nothing on that place.");
		auto* marker = MarkerOf(loc);
		auto* md = MapData(marker);
		if (!md || marker->IsDisabled()) return Loc::T("$AG_Intel_Nothing", "The Guild has nothing on that place.");
		if (md->flags.any(RE::MapMarkerData::Flag::kVisible)) return Loc::F("$AG_Intel_Known", "{} is already on your map.", Name(loc));
		BuildZones();
		auto z = g_zoneOf.find(loc);
		const int rank = FromLevel(LevelFor(z != g_zoneOf.end() ? z->second : nullptr));
		if (rank > Guild::WorkRank()) return Loc::F("$AG_Intel_RankGate", "The Guild only shares Rank {0} intel with Rank {0} adventurers.", Letter(rank));
		const int cost = Guild::IntelMerit(rank);
		const auto name = Name(loc);
		if (!Guild::TrySpendMerit(cost, Loc::F("$AG_Log_Intel", "Bought intel on {} (Threat Rank {}) for {} Merit.", name, Letter(rank), cost))) {
			return Loc::F("$AG_Intel_Cost", "Intel on {} costs {} Merit.", name, cost);
		}
		md->SetVisible(true);   // at once: the counter's list refreshes before the Papyrus call below runs
		// Papyrus ObjectReference.AddToMap(false): exactly what a rumour does (visible, no fast travel)
		if (auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			vm->DispatchStaticCall("AG_QuestHelper", "RevealMarker", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(marker)), cb);
		}
		// no toast: bought on the counter, whose status line already confirms it
		SKSE::log::info("Dungeons: intel bought on {} (rank {}, {} merit)", name, Letter(rank), cost);
		Guild::Notify("AG_IntelBought", name, static_cast<float>(rank));
		return Loc::F("$AG_Intel_Bought", "{} is marked on your map (Threat Rank {}). {} Merit spent.", name, Letter(rank), cost);
	}

	std::string DebugHold()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* dh = RE::TESDataHandler::GetSingleton();
		auto* hold = HoldOf(pc ? pc->GetCurrentLocation() : nullptr);
		if (!hold || !dh) return "not in a hold";
		BuildZones();
		std::vector<RE::BGSLocationRefType*> bossTypes;
		if (auto* b = dh->LookupForm<RE::BGSLocationRefType>(0x0130F7, "Skyrim.esm")) bossTypes.push_back(b);
		if (auto* b = dh->LookupForm<RE::BGSLocationRefType>(0x0206B5, "Dragonborn.esm")) bossTypes.push_back(b);
		// the bosses of each dungeon: tagged on the dungeon itself or on a place inside it (Bleak Falls Sanctum)
		std::map<const RE::BGSLocation*, std::vector<RE::FormID>> bosses;
		for (auto* l : dh->GetFormArray<RE::BGSLocation>()) {
			auto* d = l ? DungeonOf(l) : nullptr;
			if (!d || !Under(d, hold)) continue;
			bosses[d];
			for (auto& sr : l->specialRefs)
				if (std::ranges::find(bossTypes, sr.type) != bossTypes.end()) bosses[d].push_back(sr.refData.refID);
		}
		std::string out = std::format("{} ({} dungeons), player level {}\ndungeon\tzone level\tzone rank\tcleared\tbosses (name, level, threat rank, state)\n",
			Name(hold), bosses.size(), pc->GetLevel());
		std::vector<std::string> rows;
		for (auto& [d, ids] : bosses) {
			const auto z = g_zoneOf.find(d);
			const bool zone = z != g_zoneOf.end() && z->second;
			const int  level = LevelFor(zone ? z->second : nullptr);
			std::string who;
			for (const auto id : ids) {
				auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!who.empty()) who += "; ";
				if (!a) { who += std::format("{:08X} not in memory", id); continue; }
				auto* base = a->GetActorBase();
				const char* n = a->GetDisplayFullName();
				who += std::format("{} [{:08X}, base {:08X}] level {} rank {} ({}{})", n && *n ? n : "(no name)", id, base ? base->GetFormID() : 0, a->GetLevel(),
					Letter(ThreatRank(a)), a->Is3DLoaded() ? "loaded" : "not loaded", a->IsDead() ? ", dead" : "");
			}
			rows.push_back(std::format("{}\t{}{}\t{}\t{}\t{}", Name(d), level, zone ? "" : " (no zone)", Letter(FromLevel(level)), d->IsCleared() ? "yes" : "no",
				who.empty() ? "no boss tagged" : who));
		}
		std::sort(rows.begin(), rows.end());
		for (auto& r : rows) out += r + "\n";
		SKSE::log::info("Dungeons: hold listing\n{}", out);
		return out;
	}

	std::string DebugInfo()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* loc = pc ? pc->GetCurrentLocation() : nullptr;
		auto* d = DungeonOf(loc);
		auto* z = ZoneHere();
		std::string key = d ? Adventurers::StableKey(d) : "";
		// the foes the notice would count here, whatever the Appraisal (read on this thread: a debug call may wait)
		std::string foes = "none";
		if (d) {
			auto census = PlanCensus(d);
			ReadCensus(*census);
			int        compressed = 0;
			const auto counts = CountFoes(*census, compressed);
			std::string each;
			for (int i = 0; i < kFoeKindCount; ++i)
				if (counts[i]) each += std::format("{}{} {}", each.empty() ? "" : ", ", kFoeKinds[i].id, counts[i]);
			foes = std::format("'{}' ({}; {} placed from {} plugins in {:.0f} ms{}{})", FoesLine(counts), each.empty() ? "no foes" : each, census->placed.size(),
				census->files.size(), census->ms, compressed ? std::format(", {} compressed", compressed) : "",
				census->errors.empty() ? "" : ", errors: " + census->errors.front());
		}
		std::lock_guard l(g_lock);
		return std::format("location={} dungeon={} [{}] zone={} min={} max={} zoneLevel={} level={} rank={} cleared={} visited={} reported={} foes={}",
			loc ? Name(loc) : "none", d ? Name(d) : "none", key,
			z ? std::format("{:08X}", z->GetFormID()) : "none", z ? z->data.minLevel : 0, z ? z->data.maxLevel : 0, z ? z->gameData.zoneLevel : 0,
			LevelHere(), Letter(FromLevel(LevelHere())), d && d->IsCleared(), g_visited.contains(key), g_reported.contains(key), foes);
	}

	std::string DebugClear()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		auto* d = DungeonOf(pc ? pc->GetCurrentLocation() : nullptr);
		if (!d) return "not in a dungeon";
		OnCleared(d);
		return "cleared " + Name(d);
	}
}
