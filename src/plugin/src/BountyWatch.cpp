// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "BountyWatch.h"

#include "Counter.h"
#include "Dungeons.h"
#include "Guild.h"
#include "Loc.h"
#include "PrismaToast.h"
#include "QuestBoard.h"
#include "RankCore.h"

#include <array>
#include <map>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <unordered_map>

namespace AG::BountyWatch
{
	namespace
	{
		constexpr int kTaken = 10, kSlain = 100, kCollected = 200;

		std::mutex              g_lock;
		std::vector<RE::FormID> g_quests;  // the bounty quests, found by their aliases
		// The rank of a bounty, kept from when it was first worked out: by the time the hold pays, its target is dead and
		// may be gone. Keyed by quest and by which run of the quest this is, so a reload to another bounty is another key.
		std::unordered_map<std::uint64_t, int> g_rank;

		bool Has(RE::TESQuest* a_q, std::initializer_list<std::string_view> a_names)
		{
			for (const auto n : a_names)
				if (!QuestBoard::AliasNamed(a_q, n)) return false;
			return true;
		}

		bool Mine(RE::FormID a_id)
		{
			std::lock_guard l(g_lock);
			return std::find(g_quests.begin(), g_quests.end(), a_id) != g_quests.end();
		}

		const RE::BGSQuestInstanceText* Instance(RE::TESQuest* a_q)
		{
			for (auto* it : a_q->instanceData)
				if (it && it->id == a_q->currentInstanceID) return it;
			return nullptr;
		}

		// A location alias has no reference to ask; the form whose name fills its <Alias=...> is the location itself.
		RE::BGSLocation* LocationOf(RE::TESQuest* a_q, std::string_view a_alias)
		{
			auto* alias = QuestBoard::AliasNamed(a_q, a_alias);
			auto* inst = Instance(a_q);
			if (!alias || !inst) return nullptr;
			for (auto& sd : inst->stringData)
				if (sd.aliasID == alias->aliasID)
					if (auto* loc = RE::TESForm::LookupByID<RE::BGSLocation>(sd.fullNameFormID)) return loc;
			return nullptr;
		}

		// The counter city of the hold the bounty is for. The hold alias itself when it can be read; otherwise from where
		// the people of the bounty belong (the innkeeper who offers it, the Jarl, the steward): all of them are of the hold.
		std::string CityOf(RE::TESQuest* a_q)
		{
			if (auto* hold = LocationOf(a_q, "Hold"))
				if (auto city = Dungeons::CityOf(hold); !city.empty()) return city;
			for (const auto who : { "Innkeeper", "Jarl", "Steward" }) {
				auto* ref = QuestBoard::AliasRef(a_q, who);
				if (!ref) continue;
				auto* loc = ref->GetEditorLocation();
				if (!loc) loc = ref->GetCurrentLocation();
				if (auto city = Dungeons::CityOf(loc); !city.empty()) return city;
			}
			return {};
		}

		// The rank: the target's threat rank, or the place's own (its encounter zone, as the Guild ranks any dungeon)
		// when that is higher. A target far away is not loaded and may not have its level yet; the place does.
		int Rank(RE::TESQuest* a_q)
		{
			const auto key = (static_cast<std::uint64_t>(a_q->GetFormID()) << 32) | a_q->currentInstanceID;
			{
				std::lock_guard l(g_lock);
				if (auto it = g_rank.find(key); it != g_rank.end()) return it->second;
			}
			int   rank = -1;
			auto* ref = QuestBoard::AliasRef(a_q, "Bounty");
			auto* target = ref ? ref->As<RE::Actor>() : nullptr;
			const int byTarget = target ? ThreatRank(target) : -1;
			const int byPlace = Dungeons::RankOf(LocationOf(a_q, "BountyLocation"));
			rank = std::max(byTarget, byPlace);
			if (rank < 0) return 0;  // nothing to go on: not remembered, so it is worked out again when there is
			rank = std::min(rank, kRankCount - 1);
			if (a_q->GetCurrentStageID() < kSlain && target && !target->IsDead()) {
				std::lock_guard l(g_lock);
				// once for each bounty, as it is first ranked: which of the two set the rank, and on what
				if (g_rank.emplace(key, rank).second)
					SKSE::log::info("BountyWatch: {:08X} ranked {} (target {} level {}{}: {}; place: {})", a_q->GetFormID(), Letter(rank),
						target->GetDisplayFullName() ? target->GetDisplayFullName() : "?", target->GetLevel(), target->Is3DLoaded() ? "" : ", not loaded",
						byTarget < 0 ? '-' : Letter(byTarget), byPlace < 0 ? '-' : Letter(byPlace));
			}
			return rank;
		}

		// "Kill the bandit leader located at Halted Stream Camp": the quest's own first objective, in the player's
		// language and as whichever mod won it words it, with its place filled in.
		std::string Title(RE::TESQuest* a_q)
		{
			std::string text;
			for (auto* o : a_q->objectives)
				if (o && o->index == kTaken && o->displayText.c_str()) text = o->displayText.c_str();
			auto*       inst = Instance(a_q);
			std::string out;
			for (std::size_t i = 0; i < text.size();) {
				if (text[i] != '<') { out += text[i++]; continue; }
				const auto end = text.find('>', i);
				if (end == std::string::npos) return {};
				const auto tag = text.substr(i + 1, end - i - 1);
				const auto eq = tag.find('=');
				if (!tag.starts_with("Alias") || eq == std::string::npos) return {};
				const auto name = tag.substr(eq + 1);
				const auto filled = QuestBoard::AliasText(a_q, inst, name, tag.starts_with("Alias.BaseName"));
				if (filled.empty() || filled == name) return {};  // not filled in: no title is better than "<BountyLocation>"
				out += filled;
				i = end + 1;
			}
			return out;
		}

		std::string TitleOr(RE::TESQuest* a_q)
		{
			auto title = Title(a_q);
			return title.empty() ? Loc::T("$AG_Title_Bounty", "Jarl's Bounty") : title;
		}

		// who pays: the steward, or the Jarl where the hold has no steward
		std::string Payer(RE::TESQuest* a_q)
		{
			for (const auto who : { "Steward", "Jarl" })
				if (auto* ref = QuestBoard::AliasRef(a_q, who))
					if (const char* n = ref->GetDisplayFullName(); n && *n) return n;
			return {};
		}

		RE::TESQuest* Find(const std::string& a_formIdHex)
		{
			try {
				const auto id = static_cast<RE::FormID>(std::stoul(a_formIdHex, nullptr, 16));
				if (Mine(id)) return RE::TESForm::LookupByID<RE::TESQuest>(id);
			} catch (...) {}
			return nullptr;
		}

		bool OnOffer(RE::TESQuest* a_q) { return QuestBoard::Running(a_q) && a_q->GetCurrentStageID() < kTaken; }

		// ---- a bounty requested at a counter (2.0): any hold's at the hall, the counter's own hold's at an inn ----
		// AdventurersGuild.esp's copies of the four (EspGen, HallBounties.cs says why copies): the quests 0xFC0-0xFC3 in the
		// game's order, their reward topics 0xFC8-0xFCB, and the keyword 0xFD0 that our Story Manager node answers.
		constexpr const char*               kPlugin = "AdventurersGuild.esp";
		constexpr RE::FormID                kHallQuest = 0xFC0, kHallTopic = 0xFC8, kHallEvent = 0xFD0;
		constexpr std::array<RE::FormID, 4> kGameQuests{ 0x095125, 0x0BD77F, 0x0BD78C, 0x0CBA9A }, kGameTopics{ 0x095121, 0x0BD68F, 0x0BD170, 0x0CBA90 };
		constexpr RE::FormID                kTakenKeyword = 0x0CBA99;  // BQActiveQuest: the game's mark on a hold with a bounty running
		// the nine holds the game posts bounties in (its nodes BQ*NodeSHARES), each with its capital: the town the event
		// names, whose center marker, Jarl and steward the quest finds as it would have on the player walking in; and the
		// city of the hold's counter, as the counters and the hall name it (Dungeons' kCounterHolds)
		struct HallHold { RE::FormID hold, town; const char* city; };
		constexpr std::array<HallHold, 9> kHallHolds{ { { 0x016772, 0x018A56, "Whiterun" }, { 0x016770, 0x018A5A, "Solitude" },
			{ 0x01676A, 0x018A57, "Windhelm" }, { 0x01676C, 0x018A58, "Riften" }, { 0x016769, 0x018A59, "Markarth" },
			{ 0x01676F, 0x018A49, "Falkreath" }, { 0x01676E, 0x018A53, "Morthal" }, { 0x01676D, 0x018A50, "Dawnstar" },
			{ 0x01676B, 0x018A51, "Winterhold" } } };
		std::atomic<bool>          g_asking{ false };  // a new bounty is being started: a second click does nothing until it is
		std::atomic<std::uint32_t> g_askRun{ 0 };      // which ask is current: a save loaded mid-ask makes its answer stale

		// Mods whose bounty changes live in the game's own quests and that a copy would skip: with one loaded, a request
		// starts only the game's own quest, and a kind the game is running is not requested again (as the game posts each
		// kind once at a time). Read at data load.
		constexpr std::array<std::string_view, 1> kGameOnlyMods{ "Headhunter - Bounties Redone.esp" };  // proof to bring back
		bool                                       g_gameOnly = false;

		RE::TESQuest* HallQuest(std::size_t a_i)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			return dh ? dh->LookupForm<RE::TESQuest>(kHallQuest + static_cast<RE::FormID>(a_i), kPlugin) : nullptr;
		}

		// ---- the game's own quest for a request ----
		// The copies are the game's records as AdventurersGuild.esp was built, so a mod's change to the game's bounties
		// (its aliases, scripts, rewards) never reaches them. A request therefore starts the game's own quest of a kind
		// whenever it is free, through the node 0xFBF that lists the four, answering only the keyword 0xFBE. For that
		// one start the game's record (whichever won the load order) is given in memory the three changes HallBounties.cs
		// makes to the copies in the file: the Script Event as its event, its town alias filled from the event's
		// location L1 instead of the new location L2, and the innkeeper optional. All three are put back as soon as the
		// Story Manager has answered (and before any save is read), so the game's own nodes find the record as it was.
		// The location alias's fill data is not mapped in CommonLib: where it sits is read off the copy and the game's
		// record at data load (the one place they differ as the file says they must), and any other layout leaves the
		// route off, the copies doing every request as before (with a kGameOnlyMods mod loaded, that kind is not requested).
		constexpr RE::FormID    kGameEvent = 0xFBE, kGameNode = 0xFBF;
		constexpr std::uint32_t kDataL1 = 0x314C, kDataL2 = 0x324C;  // the event data members "L1" and "L2", as the file writes them

		struct GameStart
		{
			RE::TESQuest*            quest = nullptr;
			RE::BGSBaseAlias*        location = nullptr;   // the town alias, filled from the start event
			std::size_t              offset = 0;           // where in it the event and its data member are
			std::array<std::byte, 8> fromScript{};         // the copy's bytes there: the Script Event, location L1
			RE::BGSBaseAlias*        innkeeper = nullptr;
		};
		std::array<std::optional<GameStart>, 4> g_gameStart;  // per kind; set at data load, read on the game thread

		struct Applied
		{
			const GameStart*         start = nullptr;
			std::array<std::byte, 8> before{};
			RE::QuestEvent           eventBefore = RE::QuestEvent::kNone;
			bool                     innOptionalBefore = false;
		};
		std::vector<Applied> g_applied;  // game thread only: the records changed for the start being asked

		std::uint32_t U32(const RE::BGSBaseAlias* a_alias, std::size_t a_off)
		{
			std::uint32_t v;
			std::memcpy(&v, reinterpret_cast<const std::byte*>(a_alias) + a_off, sizeof v);
			return v;
		}

		// an event as the engine may keep it: its index, or its four letters
		bool IsEvent(std::uint32_t a_v, RE::QuestEvent a_e, const char (&a_code)[5])
		{
			return a_v == static_cast<std::uint32_t>(a_e) || std::memcmp(&a_v, a_code, 4) == 0;
		}

		// an event data member as the engine may keep it: its number (the game's records load "L2" as 2), or as the file has it
		bool IsMember(std::uint32_t a_v, std::uint32_t a_number, std::uint32_t a_code) { return a_v == a_number || (a_v & 0xFFFF) == a_code; }

		std::string Bytes(const RE::BGSBaseAlias* a_alias)
		{
			std::string out;
			for (std::size_t o = 0x20; o < 0x58; o += 4) out += std::format("{}{:08X}", out.empty() ? "" : " ", U32(a_alias, o));
			return out;
		}

		Applied Apply(const GameStart& a_s)
		{
			Applied a{ &a_s };
			auto*   at = reinterpret_cast<std::byte*>(a_s.location) + a_s.offset;
			std::memcpy(a.before.data(), at, a.before.size());
			std::memcpy(at, a_s.fromScript.data(), a_s.fromScript.size());
			a.eventBefore = a_s.quest->eventID;
			a_s.quest->eventID = RE::QuestEvent::kScript;
			a.innOptionalBefore = a_s.innkeeper->flags.any(RE::BGSBaseAlias::FLAGS::kOptional);
			a_s.innkeeper->flags.set(RE::BGSBaseAlias::FLAGS::kOptional);
			return a;
		}

		void RestoreAll()
		{
			for (const auto& a : g_applied) {
				std::memcpy(reinterpret_cast<std::byte*>(a.start->location) + a.start->offset, a.before.data(), a.before.size());
				a.start->quest->eventID = a.eventBefore;
				if (!a.innOptionalBefore) a.start->innkeeper->flags.reset(RE::BGSBaseAlias::FLAGS::kOptional);
			}
			g_applied.clear();
		}

		// the game's quest of a kind can be requested: the route is on for it and the game is not running it
		bool GameIdle(std::size_t a_i) { return g_gameStart[a_i] && !QuestBoard::Running(g_gameStart[a_i]->quest); }

		std::string PrepareKind(std::size_t a_i, RE::BGSStoryManagerQuestNode* a_node)
		{
			auto* game = RE::TESForm::LookupByID<RE::TESQuest>(kGameQuests[a_i]);
			auto* copy = HallQuest(a_i);
			if (!game || !copy) return "missing";
			if (!Mine(game->GetFormID())) return "not a bounty quest by its aliases";
			if (std::find(a_node->quests.begin(), a_node->quests.end(), game) == a_node->quests.end()) return std::format("not in the node {:03X}", kGameNode);
			if (game->eventID != RE::QuestEvent::kChangeLocation) return std::format("starts on event {}, not on a change of location", static_cast<std::int32_t>(game->eventID));
			if (copy->eventID != RE::QuestEvent::kScript) return "the Guild's copy does not start on the Script Event";
			auto* loc = QuestBoard::AliasNamed(game, "Location");
			auto* copyLoc = QuestBoard::AliasNamed(copy, "Location");
			auto* inn = QuestBoard::AliasNamed(game, "Innkeeper");
			if (!loc || !copyLoc || !inn) return "no Location or Innkeeper alias";
			if (loc->GetVMTypeID() != RE::BGSLocAlias::VMTYPEID || copyLoc->GetVMTypeID() != RE::BGSLocAlias::VMTYPEID) return "its Location alias is not a location alias";
			if (loc->fillType.underlying() != copyLoc->fillType.underlying()) return "its Location alias is not filled as the copy's is";
			std::optional<std::size_t> at;
			int                        found = 0;
			for (std::size_t o = 0x28; o + 8 <= 0x58; o += 4) {
				const auto gameData = U32(loc, o + 4), copyData = U32(copyLoc, o + 4);
				if (IsMember(gameData, 2, kDataL2) && IsMember(copyData, 1, kDataL1) &&
					IsEvent(U32(loc, o), RE::QuestEvent::kChangeLocation, "CLOC") && IsEvent(U32(copyLoc, o), RE::QuestEvent::kScript, "SCPT")) {
					at = o;
					++found;
				}
			}
			if (found != 1) return std::format("its Location alias's event was not found where expected (game: {}; copy: {})", Bytes(loc), Bytes(copyLoc));
			GameStart s{ game, loc, *at, {}, inn };
			std::memcpy(s.fromScript.data(), reinterpret_cast<const std::byte*>(copyLoc) + *at, s.fromScript.size());
			g_gameStart[a_i] = s;
			return {};
		}

		// the kinds a request starts the game's own quest of, for the load's one "watching" line
		std::string PrepareGameStarts()
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* node = dh ? dh->LookupForm<RE::BGSStoryManagerQuestNode>(kGameNode, kPlugin) : nullptr;
			auto* event = dh ? dh->LookupForm<RE::BGSKeyword>(kGameEvent, kPlugin) : nullptr;
			if (!node || !event) {
				SKSE::log::warn("BountyWatch: the node {:03X} or keyword {:03X} of {} is missing - a requested bounty is always one of the Guild's copies", kGameNode, kGameEvent, kPlugin);
				return {};
			}
			std::string on, off;
			for (std::size_t i = 0; i < kGameQuests.size(); ++i) {
				if (const auto why = PrepareKind(i, node); why.empty())
					on += std::format("{}{:08X}", on.empty() ? "" : ", ", kGameQuests[i]);
				else
					off += std::format("{}{:08X} ({})", off.empty() ? "" : "; ", kGameQuests[i], why);
			}
			if (!off.empty()) SKSE::log::warn("BountyWatch: a requested bounty of these kinds is always the Guild's copy: {}", off);
			return on;
		}

		bool HoldTaken(const RE::BGSLocation* a_hold)
		{
			for (auto& kd : a_hold->keywordData)
				if (kd.keyword && kd.keyword->GetFormID() == kTakenKeyword) return kd.data > 0.0f;
			return false;
		}

		// one of the Guild's four copies not running: each kind runs once at a time, so with all four out (taken, or slain
		// and not yet collected) the player has a bounty of every kind and no other can start
		bool CopyIdle()
		{
			for (std::size_t i = 0; i < kGameQuests.size(); ++i)
				if (auto* q = HallQuest(i); q && !QuestBoard::Running(q)) return true;
			return false;
		}

		// a kind can still be requested: the game's own quest of it is free, or the Guild's copy is (not with g_gameOnly)
		bool KindIdle()
		{
			for (std::size_t i = 0; i < kGameQuests.size(); ++i)
				if (GameIdle(i)) return true;
			return !g_gameOnly && CopyIdle();
		}

		// the hold whose counter is in a_city, when it is one of the nine and has no bounty running
		const HallHold* FreeHold(const std::string& a_city)
		{
			for (auto& h : kHallHolds)
				if (a_city == h.city)
					if (auto* hold = RE::TESForm::LookupByID<RE::BGSLocation>(h.hold); hold && !HoldTaken(hold)) return &h;
			return nullptr;
		}

		// ---- which holds a request can find a target in ----
		// Each kind's quest takes its target from its alias "BountyLocation": a location sharing the town's hold (the
		// nearest location up its parents with the hold keyword), with the kind's keyword (a bandit camp, a giant camp...)
		// and a reference of the boss type, which the alias "Bounty" then takes. A hold with no such location still open
		// cannot start that kind, and the request would come back empty. So the rule is read off the game's record as
		// loaded (whichever plugin won it), the locations it can pick are listed once at data load, and a hold is offered
		// only while one of the kinds still free has one there: not cleared (unless the alias allows cleared ones), its
		// boss neither disabled nor dead (unless the alias "Bounty" allows those), and in or out of any form list the
		// alias names (HeadHunter adds "not in vf_RadiantExclusion", a list mods fill at run time, so it is read at each
		// check). A kind whose rule reads otherwise (another condition, an OR) is not judged: every free hold counts for
		// it, as before.
		struct TargetRule
		{
			RE::BGSKeyword*                                     kind = nullptr;      // LocationHasKeyword
			RE::BGSLocationRefType*                             boss = nullptr;      // LocationHasRefType
			RE::BGSKeyword*                                     holdType = nullptr;  // HasSameEditorLocAsRefAlias's keyword
			bool                                                allowCleared = false, allowDead = false, allowDisabled = false;
			std::vector<std::pair<RE::BGSListForm*, bool>>      lists;               // GetInCurrentLocFormList: (list, in it)
			std::vector<std::pair<RE::FormID, RE::BGSLocation*>> places;            // (the hold it is in, the location)
		};
		std::array<std::optional<TargetRule>, 4> g_rule;  // per kind; set at data load

		// a condition's form parameter, only if it is one of the forms of that type (found by address, never read through)
		template <class T>
		T* FormParam(void* a_param)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!dh || !a_param) return nullptr;
			for (auto* f : dh->GetFormArray<T>())
				if (static_cast<void*>(f) == a_param) return f;
			return nullptr;
		}

		std::string ReadRule(std::size_t a_i)
		{
			auto* q = RE::TESForm::LookupByID<RE::TESQuest>(kGameQuests[a_i]);
			auto* la = q ? QuestBoard::AliasNamed(q, "BountyLocation") : nullptr;
			auto* ba = q ? QuestBoard::AliasNamed(q, "Bounty") : nullptr;
			if (!la || !ba) return "no BountyLocation or Bounty alias";
			if (la->GetVMTypeID() != RE::BGSLocAlias::VMTYPEID) return "its BountyLocation alias is not a location alias";
			auto* conds = static_cast<RE::BGSLocAlias*>(la)->conditions;
			if (!conds) return "its BountyLocation alias has no conditions";
			TargetRule r;
			for (auto* c = conds->head; c; c = c->next) {
				if (c->data.flags.isOR) return "its BountyLocation alias has an OR";
				const auto fn = c->data.functionData.function.get();
				if (fn == RE::FUNCTION_DATA::FunctionID::kLocationHasKeyword) r.kind = FormParam<RE::BGSKeyword>(c->data.functionData.params[0]);
				else if (fn == RE::FUNCTION_DATA::FunctionID::kLocationHasRefType) r.boss = FormParam<RE::BGSLocationRefType>(c->data.functionData.params[0]);
				else if (fn == RE::FUNCTION_DATA::FunctionID::kHasSameEditorLocAsRefAlias) r.holdType = FormParam<RE::BGSKeyword>(c->data.functionData.params[1]);
				else if (fn == RE::FUNCTION_DATA::FunctionID::kGetInCurrentLocFormList) {
					auto*      list = FormParam<RE::BGSListForm>(c->data.functionData.params[0]);
					const auto op = c->data.flags.opCode;
					if (!list || c->data.flags.global || (op != RE::CONDITION_ITEM_DATA::OpCode::kEqualTo && op != RE::CONDITION_ITEM_DATA::OpCode::kNotEqualTo))
						return "its BountyLocation alias has a form-list condition other than == or != a number";
					const bool one = c->data.comparisonValue.f != 0.0f;
					r.lists.emplace_back(list, op == RE::CONDITION_ITEM_DATA::OpCode::kEqualTo ? one : !one);
				} else return std::format("its BountyLocation alias has another condition (function {})", static_cast<int>(fn));
			}
			if (!r.kind || !r.boss || !r.holdType) return "its BountyLocation alias names no location keyword, boss type or hold";
			r.allowCleared = la->flags.any(RE::BGSBaseAlias::FLAGS::kAllowCleared);
			r.allowDead = ba->flags.any(RE::BGSBaseAlias::FLAGS::kAllowDead);
			r.allowDisabled = ba->flags.any(RE::BGSBaseAlias::FLAGS::kAllowDisabled);
			for (auto* loc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
				if (!loc || !loc->HasKeyword(r.kind)) continue;
				if (std::none_of(loc->specialRefs.begin(), loc->specialRefs.end(), [&](const RE::SpecialRefData& a_sr) { return a_sr.type == r.boss; })) continue;
				for (auto* l = loc; l; l = l->parentLoc)
					if (l->HasKeyword(r.holdType)) {
						r.places.emplace_back(l->GetFormID(), loc);
						break;
					}
			}
			const auto n = r.places.size();
			g_rule[a_i] = std::move(r);
			SKSE::log::info("BountyWatch: {:08X} finds its target in {} locations", kGameQuests[a_i], n);
			return {};
		}

		// a kind can still start: the game's own quest is free, or (without a kGameOnlyMods mod) the Guild's copy is
		bool KindFree(std::size_t a_i)
		{
			if (GameIdle(a_i)) return true;
			auto* copy = g_gameOnly ? nullptr : HallQuest(a_i);
			return copy && !QuestBoard::Running(copy);
		}

		std::uint32_t FreeKinds()
		{
			std::uint32_t m = 0;
			for (std::size_t i = 0; i < kGameQuests.size(); ++i)
				if (KindFree(i)) m |= 1u << i;
			return m;
		}

		// the location, or one it lies in, is in the list (as GetInCurrentLocFormList asks of a location)
		bool InList(const RE::BGSListForm* a_list, const RE::BGSLocation* a_loc)
		{
			for (auto* l = a_loc; l; l = l->parentLoc)
				if (a_list->HasForm(l)) return true;
			return false;
		}

		// the hold has a location the kind's quest can take its target from, as things stand now
		bool HasTarget(std::size_t a_i, RE::FormID a_hold)
		{
			if (!g_rule[a_i]) return true;  // not judged
			const auto& r = *g_rule[a_i];
			for (const auto& [hold, loc] : r.places) {
				if (hold != a_hold || (!r.allowCleared && loc->IsCleared())) continue;
				if (std::any_of(r.lists.begin(), r.lists.end(), [&](const auto& a_l) { return InList(a_l.first, loc) != a_l.second; })) continue;
				for (const auto& sr : loc->specialRefs) {
					if (sr.type != r.boss) continue;
					auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(sr.refData.refID);
					if (!ref) return true;  // not in memory: the engine loads it to fill the alias
					if ((!r.allowDisabled && ref->IsDisabled()) || (!r.allowDead && ref->IsDead())) continue;
					return true;
				}
			}
			return false;
		}

		// A hold the game still answered with nothing (the rule above missed a reason): not offered again while no
		// other kind is free than were then, on the same day (a cleared camp fills again in time).
		struct NoTarget { std::uint32_t freeKinds; int day; };
		std::map<RE::FormID, NoTarget> g_noTarget;  // game thread

		int Today()
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? static_cast<int>(cal->GetDaysPassed()) : 0;
		}

		bool HoldHasOne(RE::FormID a_hold)
		{
			const auto free = FreeKinds();
			if (auto it = g_noTarget.find(a_hold); it != g_noTarget.end()) {
				if ((free & ~it->second.freeKinds) == 0 && it->second.day == Today()) return false;
				g_noTarget.erase(it);
			}
			for (std::size_t i = 0; i < kGameQuests.size(); ++i)
				if ((free & (1u << i)) && HasTarget(i, a_hold)) return true;
			return false;
		}

		struct Asking
		{
			RE::FormID                              hold = 0;
			std::uint32_t                           freeKinds = 0;  // FreeKinds() when asked
			RE::BGSLocation*                        town = nullptr;
			std::string                             none;  // what the page says when the hold had nothing to post
			std::function<void(const std::string&)> done;
			std::array<bool, 4>                     onOfferBefore{};      // the copies already on offer when the Jarl was asked: not the one started
			std::array<bool, 4>                     gameRunningBefore{};  // the game's own quests running then: not the one started
			bool                                    viaGame = false;      // asking the game's own quests (the copies are asked after, if none starts)
			std::uint32_t                           run = 0;              // g_askRun when asked
		};

		void Finish(const std::shared_ptr<Asking>& a_ask, const std::string& a_msg)
		{
			g_asking = false;
			if (a_ask->done) a_ask->done(a_msg);
		}

		// a quest started for the town: the hall's copy now on offer at stage 0, taken at once as the steward's line takes it. Only a
		// copy that was not on offer before the ask: one left on offer for another hold (posted and not taken) is not this one.
		void Started(const std::shared_ptr<Asking>& a_ask)
		{
			const char* town = a_ask->town->GetName();
			for (std::size_t i = 0; i < kGameQuests.size(); ++i)
				if (auto* q = HallQuest(i); q && !a_ask->onOfferBefore[i] && OnOffer(q)) {
					SKSE::log::info("BountyWatch: requested {:08X} for {}", q->GetFormID(), town);
					Finish(a_ask, Accept(std::format("{:08X}", q->GetFormID())));
					return;
				}
			SKSE::log::warn("BountyWatch: the Story Manager started a quest for {}, but none of the Guild's copies is on offer", town);
			Finish(a_ask, a_ask->none);
		}

		// the same for the game's own quest: one of those that were free, now on offer at stage 0
		void StartedGame(const std::shared_ptr<Asking>& a_ask)
		{
			const char* town = a_ask->town->GetName();
			for (std::size_t i = 0; i < kGameQuests.size(); ++i)
				if (g_gameStart[i] && !a_ask->gameRunningBefore[i] && OnOffer(g_gameStart[i]->quest)) {
					SKSE::log::info("BountyWatch: requested the game's {:08X} for {}", kGameQuests[i], town);
					Finish(a_ask, Accept(std::format("{:08X}", kGameQuests[i])));
					return;
				}
			SKSE::log::warn("BountyWatch: the Story Manager started a quest for {}, but none of the game's free bounty quests is on offer", town);
			Finish(a_ask, a_ask->none);
		}

		void Ask(std::shared_ptr<Asking> a_ask);

		class Answered : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit Answered(std::shared_ptr<Asking> a_ask) : _ask(std::move(a_ask)) {}
			void operator()(RE::BSScript::Variable a_result) override
			{
				const bool started = a_result.IsBool() && a_result.GetBool();
				SKSE::GetTaskInterface()->AddTask([ask = _ask, started] {
					RestoreAll();  // the game's records as they were, before anything else runs
					if (ask->run != g_askRun.load()) return;  // a save was loaded since: that game is gone
					if (ask->viaGame) {
						if (started) {
							StartedGame(ask);
							return;
						}
						// no free kind of the game's has a target here: a copy of a kind the game is running may have one
						ask->viaGame = false;
						if (!g_gameOnly && CopyIdle()) {
							Ask(ask);
							return;
						}
					}
					if (started) Started(ask);
					else {
						// the hold had no target left for any kind that may still start (or its Jarl or steward is gone)
						SKSE::log::info("BountyWatch: no bounty could start for {} - not offered again until another kind is free or tomorrow", ask->town->GetName());
						g_noTarget[ask->hold] = { ask->freeKinds, Today() };
						Finish(ask, ask->none);
					}
				});
			}
			bool CanSave() const override { return false; }
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::shared_ptr<Asking> _ask;
		};

		// the Story Manager asked for the hold's capital, as the game's own node is when the player walks in
		void Ask(std::shared_ptr<Asking> a_ask)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto* dh = RE::TESDataHandler::GetSingleton();
			const auto eventId = a_ask->viaGame ? kGameEvent : kHallEvent;
			auto*      event = dh ? dh->LookupForm<RE::BGSKeyword>(eventId, kPlugin) : nullptr;
			if (!vm || !event) {
				SKSE::log::warn("BountyWatch: no bounty can be requested (the Story Manager event {:03X} of {} is missing)", eventId, kPlugin);
				Finish(a_ask, a_ask->none);
				return;
			}
			RestoreAll();
			if (a_ask->viaGame)
				for (std::size_t i = 0; i < kGameQuests.size(); ++i)
					if (GameIdle(i)) g_applied.push_back(Apply(*g_gameStart[i]));
			auto* town = a_ask->town;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb(new Answered(a_ask));
			if (!vm->DispatchStaticCall("AG_QuestHelper", "StartHallBounty", RE::MakeFunctionArguments(static_cast<RE::BGSKeyword*>(event), static_cast<RE::BGSLocation*>(town)), cb)) {
				RestoreAll();
				SKSE::log::warn("BountyWatch: AG_QuestHelper.StartHallBounty could not be called - no bounty requested for {}", town->GetName());
				Finish(a_ask, a_ask->none);
			}
		}

		// The copies were written with the game's English: they take the text of the game's records as loaded (the
		// player's language, and whatever a mod changed it to).
		void TranslateHallQuests()
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!dh) return;
			for (std::size_t i = 0; i < kGameQuests.size(); ++i) {
				auto* mine = HallQuest(i);
				auto* game = RE::TESForm::LookupByID<RE::TESQuest>(kGameQuests[i]);
				if (mine && game) {
					mine->fullName = game->fullName;
					for (auto* o : mine->objectives)
						for (auto* g : game->objectives)
							if (o && g && o->index == g->index) o->displayText = g->displayText;
				}
				auto* myTopic = dh->LookupForm<RE::TESTopic>(kHallTopic + static_cast<RE::FormID>(i), kPlugin);
				auto* gameTopic = RE::TESForm::LookupByID<RE::TESTopic>(kGameTopics[i]);
				if (myTopic && gameTopic) myTopic->fullName = gameTopic->fullName;
			}
		}

		class Sink : public RE::BSTEventSink<RE::TESQuestStageEvent>
		{
		public:
			static Sink* Get()
			{
				static Sink s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_event, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
			{
				if (!a_event || !Mine(a_event->formID)) return RE::BSEventNotifyControl::kContinue;
				const auto id = a_event->formID;
				const int  stage = a_event->stage;
				auto*      q = RE::TESForm::LookupByID<RE::TESQuest>(id);
				if (!q) return RE::BSEventNotifyControl::kContinue;
				// Read now: the script of stage 200 stops the quest, and a stopped quest has no target and no place.
				const int  rank = Rank(q);
				const auto title = TitleOr(q);
				const auto key = (static_cast<std::uint64_t>(id) << 32) | q->currentInstanceID;
				SKSE::GetTaskInterface()->AddTask([id, stage, rank, title, key] {
					if (Counter::IsOpen()) Counter::Refresh();  // taken, slain, collected: the counter's tab follows
					if (stage == kCollected) {
						std::lock_guard l(g_lock);
						g_rank.erase(key);
					}
					if (!Guild::Registered() || Guild::Dormant()) return;  // the game's own quest: nothing of ours for a non-member
					if (stage == kTaken) {
						RE::SendHUDMessage::ShowHUDMessage(Loc::F("$AG_Hud_BountyTaken", "The Guild ranks this bounty {}.", Letter(rank)).c_str());
						SKSE::log::info("BountyWatch: {:08X} taken (rank {}): {}", id, Letter(rank), title);
					} else if (stage == kCollected) {
						PrismaToast::Show(Loc::T("$AG_Toast_Bounty", "BOUNTY COLLECTED"), Loc::T("$AG_Toast_MissiveSub", "Submit your report at any guild counter"), {},
							PrismaToast::Priority::kImportant, PrismaToast::Cue::kComplete);
						Guild::OnBountyCompleted(rank, title);
						SKSE::log::info("BountyWatch: {:08X} collected (rank {}): {}", id, Letter(rank), title);
					}
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void Register()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh) return;
		std::string found;
		{
			std::lock_guard l(g_lock);
			for (auto* q : dh->GetFormArray<RE::TESQuest>()) {
				if (!q || !Has(q, { "Bounty", "BountyLocation", "Letter", "Hold", "Jarl", "Steward", "Innkeeper" })) continue;
				g_quests.push_back(q->GetFormID());
				found += std::format("{}{:08X}", found.empty() ? "" : ", ", q->GetFormID());
			}
		}
		if (found.empty()) {
			SKSE::log::warn("BountyWatch: no bounty quest found (the game's own have aliases named Bounty, BountyLocation, Letter, Hold, Jarl, Steward and Innkeeper) - the Bounties tab stays empty");
			return;
		}
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESQuestStageEvent>(Sink::Get());
		TranslateHallQuests();
		for (const auto name : kGameOnlyMods)
			if (dh->LookupLoadedModByName(name) || dh->LookupLoadedLightModByName(name)) {
				g_gameOnly = true;
				SKSE::log::info("BountyWatch: {} is loaded - a request starts only the game's own bounty quests, never the Guild's copies", name);
			}
		const auto own = PrepareGameStarts();
		for (std::size_t i = 0; i < kGameQuests.size(); ++i)
			if (const auto why = ReadRule(i); !why.empty())
				SKSE::log::warn("BountyWatch: {:08X}'s targets are not judged, every hold is offered for it: {}", kGameQuests[i], why);
		SKSE::log::info("BountyWatch: watching {}{}", found, own.empty() ? std::string() : "; a request starts the game's own " + own + " while free");
	}

	nlohmann::json Posting(const std::string& a_city)
	{
		if (a_city.empty()) return nullptr;
		std::vector<RE::FormID> quests;
		{
			std::lock_guard l(g_lock);
			quests = g_quests;
		}
		for (const auto id : quests) {
			auto* q = RE::TESForm::LookupByID<RE::TESQuest>(id);
			if (!q || !QuestBoard::Running(q)) continue;
			const int stage = q->GetCurrentStageID();
			if (stage >= kCollected || CityOf(q) != a_city) continue;
			return { { "id", std::format("{:08X}", id) }, { "tier", LetterStr(Rank(q)) }, { "title", TitleOr(q) },
				{ "state", stage < kTaken ? "offer" : stage < kSlain ? "taken" : "slain" }, { "payer", Payer(q) } };
		}
		return nullptr;
	}

	nlohmann::json All()
	{
		auto out = nlohmann::json::array();
		std::vector<RE::FormID> quests;
		{
			std::lock_guard l(g_lock);
			quests = g_quests;
		}
		for (const auto id : quests) {
			auto* q = RE::TESForm::LookupByID<RE::TESQuest>(id);
			if (!q || !QuestBoard::Running(q)) continue;
			const int stage = q->GetCurrentStageID();
			const auto city = CityOf(q);
			if (stage >= kCollected || city.empty()) continue;
			out.push_back({ { "id", std::format("{:08X}", id) }, { "tier", LetterStr(Rank(q)) }, { "title", TitleOr(q) },
				{ "state", stage < kTaken ? "offer" : stage < kSlain ? "taken" : "slain" }, { "payer", Payer(q) }, { "city", city } });
		}
		return out;
	}

	int InProgress()
	{
		std::vector<RE::FormID> quests;
		{
			std::lock_guard l(g_lock);
			quests = g_quests;
		}
		int n = 0;
		for (const auto id : quests) {
			auto* q = RE::TESForm::LookupByID<RE::TESQuest>(id);
			if (q && QuestBoard::Running(q) && q->GetCurrentStageID() >= kTaken && q->GetCurrentStageID() < kCollected) ++n;
		}
		return n;
	}

	bool Owns(const std::string& a_formIdHex) { return Find(a_formIdHex) != nullptr; }

	nlohmann::json Details(const std::string& a_formIdHex)
	{
		nlohmann::json out{ { "id", a_formIdHex }, { "kind", "bounty" } };
		auto*          q = Find(a_formIdHex);
		if (!q) return out;
		out["tier"] = LetterStr(Rank(q));
		out["title"] = TitleOr(q);
		out["posted"] = OnOffer(q);
		out["text"] = QuestBoard::NoteText(q, "Letter");
		return out;
	}

	std::string Accept(const std::string& a_formIdHex)
	{
		auto* q = Find(a_formIdHex);
		if (!q || !OnOffer(q)) return Loc::T("$AG_Bounty_Gone", "That bounty is no longer posted.");
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) return "";
		const auto title = TitleOr(q);
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		vm->DispatchStaticCall("AG_QuestHelper", "AcceptBounty", RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(q)), cb);
		SKSE::log::info("BountyWatch: accepted {:08X} ({}) from the counter", q->GetFormID(), title);
		return Loc::F("$AG_Bounty_Taken", "Bounty taken: {}", title);
	}

	std::vector<std::string> RequestCities()
	{
		if (!Guild::Registered() || Guild::Dormant() || g_asking.load() || !KindIdle()) return {};
		std::vector<std::string> out;
		for (auto& h : kHallHolds)
			if (FreeHold(h.city) && HoldHasOne(h.hold)) out.emplace_back(h.city);
		return out;
	}

	bool AllKindsHeld() { return Guild::Registered() && !Guild::Dormant() && HallQuest(0) && !KindIdle(); }

	bool Requestable() { return Guild::Registered() && !Guild::Dormant() && HallQuest(0) && !g_asking.load() && KindIdle(); }

	void NewBounty(const std::string& a_city, const std::string& a_holdName, std::function<void(const std::string&)> a_done)
	{
		const auto* h = FreeHold(a_city);
		auto*       town = h ? RE::TESForm::LookupByID<RE::BGSLocation>(h->town) : nullptr;
		const auto  none = Loc::F("$AG_Bounty_NoneToPost", "{} has no bounty to post right now.", a_holdName);
		if (!Guild::Registered() || Guild::Dormant() || !town) {
			if (a_done) a_done(none);
			return;
		}
		if (!KindIdle()) {
			if (a_done) a_done(Loc::T("$AG_Bounty_NoneLeft", "You already have a bounty of every kind the Jarls post, or they have none left to offer. Complete one or come back later."));
			return;
		}
		if (!HoldHasOne(h->hold)) {  // the list was older than the last change: nothing there can start now
			if (a_done) a_done(none);
			return;
		}
		if (g_asking.exchange(true)) return;  // a second click while the first is being answered
		auto ask = std::make_shared<Asking>();
		ask->hold = h->hold;
		ask->freeKinds = FreeKinds();
		ask->town = town;
		ask->none = none;
		ask->done = std::move(a_done);
		for (std::size_t i = 0; i < kGameQuests.size(); ++i)
			if (auto* q = HallQuest(i)) ask->onOfferBefore[i] = OnOffer(q);
		for (std::size_t i = 0; i < kGameQuests.size(); ++i) {
			ask->gameRunningBefore[i] = g_gameStart[i] && QuestBoard::Running(g_gameStart[i]->quest);
			ask->viaGame = ask->viaGame || g_gameOnly || GameIdle(i);
		}
		ask->run = g_askRun.load();
		Ask(std::move(ask));
	}

	void OnPreLoadGame()
	{
		// a save read while the Story Manager was being asked: the game's records back as they were, and the ask's
		// answer, if it ever comes, is for a game that is gone
		RestoreAll();
		++g_askRun;
		g_asking = false;
		g_noTarget.clear();  // another game: its holds are asked afresh
	}

	void OnGameLoaded()
	{
		// With a kGameOnlyMods mod loaded, a Guild copy still posted from before (never taken, stage 0) is taken down and
		// its hold freed, as stage 200 frees it, so the copy is not taken from a board. One already taken goes on to its end.
		if (!g_gameOnly) return;
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		auto* taken = RE::TESForm::LookupByID<RE::BGSKeyword>(kTakenKeyword);
		if (!vm || !taken) return;
		for (std::size_t i = 0; i < kGameQuests.size(); ++i) {
			auto* q = HallQuest(i);
			if (!q || !OnOffer(q)) continue;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			vm->DispatchStaticCall("AG_QuestHelper", "StopHallBounty", RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(q), static_cast<RE::BGSKeyword*>(taken)), cb);
			SKSE::log::info("BountyWatch: the Guild's copy {:08X}, posted and never taken, is taken down and its hold freed", q->GetFormID());
		}
	}

	void StopHallBounties()
	{
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		auto* taken = RE::TESForm::LookupByID<RE::BGSKeyword>(kTakenKeyword);
		if (!vm || !taken) return;
		for (std::size_t i = 0; i < kGameQuests.size(); ++i) {
			auto* q = HallQuest(i);
			if (!q || !QuestBoard::Running(q)) continue;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			vm->DispatchStaticCall("AG_QuestHelper", "StopHallBounty", RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(q), static_cast<RE::BGSKeyword*>(taken)), cb);
			SKSE::log::info("BountyWatch: Prepare to Uninstall stops the hall's bounty {:08X} and frees its hold", q->GetFormID());
		}
	}
}
