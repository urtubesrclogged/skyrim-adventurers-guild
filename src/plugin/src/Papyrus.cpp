// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Papyrus.h"

#include "Adventurers.h"
#include "Counter.h"
#include "Diag.h"
#include "Dungeons.h"
#include "MemberCards.h"
#include "Guild.h"
#include "GuildCard.h"
#include "GuildBoard.h"
#include "LeaderBoard.h"
#include "GuildHall.h"
#include "hall/hall.h"
#include "Loc.h"
#include "Party.h"
#include "Kills.h"
#include "LevelDisplay.h"
#include "MissiveWatch.h"
#include "NameHook.h"
#include "NoticeWatch.h"
#include "PrismaToast.h"
#include "RankCore.h"
#include "Shop.h"
#include "Visitors.h"
#include "Roads.h"
#include "Wares.h"

namespace AG
{
	namespace
	{
		constexpr auto kClass = "AG_Native";
		using Tag = RE::StaticFunctionTag;

		// ---- guild / ranks ----
		std::int32_t GetGuildRank(Tag*) { return Guild::Rank(); }
		bool         IsRegistered(Tag*) { return Guild::Registered(); }
		std::int32_t GetMerit(Tag*) { return Guild::Merit(); }
		std::int32_t GetReputation(Tag*) { return Guild::Reputation(); }
		bool         IsPromotionReady(Tag*) { return Guild::PromotionReady(); }
		std::int32_t GetThreatRank(Tag*, RE::Actor* a_actor) { return ThreatRank(a_actor); }
		std::string  GetRankLetter(Tag*, std::int32_t a_rank) { return LetterStr(a_rank); }
		std::int32_t GetRankFromLevel(Tag*, std::int32_t a_level) { return FromLevel(a_level); }

		// the calendar's day of the week, 0 Sundas ... 6 Loredas (the Guild Hall's contracts away, 2026-11-07: the
		// followers leave on set weekdays); -1 before the calendar exists
		std::int32_t DayOfWeek(Tag*)
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? static_cast<std::int32_t>(cal->GetDayOfWeek()) : -1;
		}

		// Guild rank of any actor: the player's earned rank, an NPC adventurer's rank, or -1.
		// Hidden memberships (assassins) report -1: the secret is kept from other mods too.
		std::int32_t GetActorGuildRank(Tag*, RE::Actor* a_actor)
		{
			if (!a_actor) return -1;
			if (a_actor->IsPlayerRef()) return Guild::Rank();
			const auto info = Adventurers::Of(a_actor);
			return (info.kind == Adventurers::Kind::kMember || info.kind == Adventurers::Kind::kRetired) ? info.rank : -1;
		}
		std::string GetActorGuildStatus(Tag*, RE::Actor* a_actor)  // "member" / "retired" / "none" (hidden reads as none)
		{
			if (!a_actor) return "none";
			if (a_actor->IsPlayerRef()) return Guild::Registered() ? "member" : "none";
			const auto k = Adventurers::Of(a_actor).kind;
			return k == Adventurers::Kind::kHidden ? "none" : Adventurers::KindName(k);
		}

		bool IsGuildLiaison(Tag*, RE::Actor* a_actor) { return Adventurers::IsLiaison(a_actor); }

		// A trainer of several skills (Marius trains One-handed and Block to 75, Two-handed, Light
		// and Heavy Armor to 50). Vanilla's trainer teaches one skill, the one his class names (CLAS DATA: teaches and
		// maximumTrainingLevel); the hall gives him a class of his own, and his dialogue sets the skill picked here, then
		// opens vanilla's training menu (Game.ShowTrainingMenu), so prices and the cap stay vanilla's. Only a class from the
		// hall's plugin is changed, never a vanilla one another NPC shares. The change is in memory only, set before each menu.
		bool SetTrainerSkill(Tag*, RE::Actor* a_trainer, std::int32_t a_skill, std::int32_t a_max)
		{
			auto* base = a_trainer ? a_trainer->GetActorBase() : nullptr;
			auto* cls = base ? base->npcClass : nullptr;
			auto* file = cls ? cls->GetFile(0) : nullptr;
			if (!file || file->GetFilename() != "AdventurersGuild - Guild Hall.esp" || a_skill < 0 || a_skill > 17 || a_max < 0 || a_max > 100)
				return false;
			cls->data.teaches = static_cast<RE::CLASS_DATA::Skill>(a_skill);
			cls->data.maximumTrainingLevel = static_cast<std::uint8_t>(a_max);
			return true;
		}
		std::string GetActorGuildNote(Tag*, RE::Actor* a_actor) { return Adventurers::Note(a_actor); }

		void ReloadConfig(Tag*)
		{
			LoadConfig();
			Guild::LoadConfig();
			// on the game thread, like the party's 5 s evaluation that reads the same tables (no overlap)
			SKSE::GetTaskInterface()->AddTask([] { Party::LoadConfig(); });
			LeaderBoard::LoadConfig();
			Adventurers::Load();
			Shop::Load();
		}

		// ---- MCM: uninstall ----
		bool        IsPreparedForUninstall(Tag*) { return Guild::Dormant(); }
		std::string PrepareUninstall(Tag*) { return Guild::PrepareUninstall(); }
		std::string RankResetText(Tag*) { return Guild::RankResetText(); }
		std::string RecalculateRank(Tag*) { return Guild::RecalculateRank(); }
		// the level of rank S (MCM): one table for the player's promotions, threats, dungeons and adventurers
		std::int32_t SLevelGet(Tag*) { return AG::GetSLevel(); }
		std::int32_t GetDefaultSLevel(Tag*) { return AG::DefaultSLevel(); }
		void         SLevelSet(Tag*, std::int32_t a_level) { AG::SetSLevel(a_level); Guild::OnBandsChanged(); }
		std::int32_t GetRankLevel(Tag*, std::int32_t a_rank) { return AG::MinLevel(a_rank); }
		void         NoticeRankLevelsKept(Tag*) { Guild::NoticeRankLevelsKept(); }
		bool         IsSaveFromBefore140(Tag*) { return Guild::SaveKeepsOldRankLevels(); }
		// MCM > System > Reputation for ranks (1.6.3): percent of guild.json's promotion Reputation, per save
		std::int32_t GetRepScale(Tag*) { return Guild::RepScale(); }
		std::int32_t GetDefaultRepScale(Tag*) { return Guild::RepScaleDefault(); }
		void         SetRepScale(Tag*, std::int32_t a_percent) { Guild::SetRepScale(a_percent); Guild::OnBandsChanged(); }
		std::int32_t GetRankReputation(Tag*, std::int32_t a_rank) { return Guild::ReputationFor(a_rank); }
		// MCM > System > Work one rank above (1.6.3), per save
		bool         GetWorkAbove(Tag*) { return Guild::WorkAbove(); }
		bool         GetDefaultWorkAbove(Tag*) { return Guild::WorkAboveDefault(); }
		void         SetWorkAbove(Tag*, bool a_on) { Guild::SetWorkAbove(a_on); }
		std::int32_t GetNoticeRefreshDays(Tag*) { return NoticeWatch::RefreshDays(); }
		void         SetNoticeRefreshDays(Tag*, std::int32_t a_days) { NoticeWatch::SetRefreshDays(a_days); }
		bool         GetNoticeBoardActive(Tag*) { return NoticeWatch::Active(); }
		std::string CancelUninstall(Tag*) { return Guild::CancelUninstall(); }
		std::string UninstallText(Tag*, std::int32_t a_which)
		{
			switch (a_which) {
			case 0:
				return Loc::T("$AG_Uninstall_Confirm", "Prepare Adventurers Guild for removal? This takes back every Guild ability and party bonus "
					"from you and your companions and removes Guild items, so no stat changes stay in your save. Your Guild record is kept, "
					"so Cancel Uninstall can restore it.");
			case 1:
				return Loc::T("$AG_Uninstall_Already", "Already prepared for uninstall. Save, quit, and remove the mod, or use Cancel Uninstall.");
			default:
				return Loc::T("$AG_Uninstall_NotPrepared", "Adventurers Guild is not prepared for uninstall, so there is nothing to cancel.");
			}
		}

		// ---- MCM ----
		bool GetShowGuildRank(Tag*) { return Names::ShowGuild(); }
		void SetShowGuildRank(Tag*, bool a_on) { Names::SetShowGuild(a_on); }
		bool GetShowThreatRank(Tag*) { return Names::ShowThreat(); }
		void SetShowThreatRank(Tag*, bool a_on) { Names::SetShowThreat(a_on); }
		bool GetShowLevelSuffix(Tag*) { return LevelDisplay::Enabled(); }
		void SetShowLevelSuffix(Tag*, bool a_on) { LevelDisplay::SetEnabled(a_on); }
		void SetCardHotkey(Tag*, std::int32_t a_key) { GuildCard::SetHotkey(a_key); }
		void ToggleGuildCard(Tag*) { GuildCard::Toggle(); }
		// The MCM's text: SkyUI only reads the translation file of the game's language, with no English fallback, so a
		// game in a language we ship no file for showed raw "$AG_MCM_..." keys (Nexus 2026-10-21). Loc lays the player's
		// language over English key by key, so the menu asks it instead.
		RE::BSFixedString Tr(Tag*, RE::BSFixedString a_key)
		{
			const std::string key = a_key.c_str();
			return Loc::T(key, key);
		}
		RE::BSFixedString CardKeyConflictText(Tag*, RE::BSFixedString a_other)
		{
			return Loc::F("$AG_MCM_CardKeyConflict", "This key is already used by:\n{}\n\nUse it for the Guild Card anyway?", a_other.c_str());
		}
		// MCM Debug page: detected mods, as two arrays of the same length
		void SetSkyrimNetReady(Tag*, bool a_ready) { Diag::SetSkyrimNetReady(a_ready); }
		std::vector<std::string> GetIntegrationNames(Tag*)
		{
			std::vector<std::string> out;
			for (auto& [name, state] : Diag::Integrations()) out.push_back(name);
			return out;
		}
		std::vector<std::string> GetIntegrationStates(Tag*)
		{
			std::vector<std::string> out;
			for (auto& [name, state] : Diag::Integrations()) out.push_back(state);
			return out;
		}
		bool GetDetailedLog(Tag*) { return Diag::DetailedLog(); }
		void SetDetailedLog(Tag*, bool a_on) { Diag::SetDetailedLog(a_on); }
		bool GetShowRankUpToast(Tag*) { return PrismaToast::Enabled(); }
		void SetShowRankUpToast(Tag*, bool a_on) { PrismaToast::SetEnabled(a_on); }
		// MCM > Audio: 1 NPC greetings, 2 NPC interactions, 3 the representatives' own lines, 4 follower comments. Each is
		// a global of AdventurersGuild.esp that the lines themselves ask about, so the game does the switching.
		RE::TESGlobal* AudioGlobal(std::int32_t a_which)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			constexpr RE::FormID kId[] = { 0, 0xC88, 0xC89, 0xC8A, 0xCE3 };
			return dh && a_which >= 1 && a_which <= 4 ? dh->LookupForm<RE::TESGlobal>(kId[a_which], "AdventurersGuild.esp") : nullptr;
		}
		bool GetAudioOption(Tag*, std::int32_t a_which)
		{
			auto* g = AudioGlobal(a_which);
			return !g || g->value != 0.0f;
		}
		void SetAudioOption(Tag*, std::int32_t a_which, bool a_on)
		{
			auto* g = AudioGlobal(a_which);
			if (!g) {
				SKSE::log::warn("Papyrus: audio option {} has no global (AdventurersGuild.esp) - the MCM switch does nothing", a_which);
				return;
			}
			const float v = a_on ? 1.0f : 0.0f;
			if (g->value == v) return;
			g->value = v;
			SKSE::log::info("Papyrus: audio option {} ({}) {}", a_which, a_which == 1 ? "NPC greetings" : a_which == 2 ? "NPC interactions" : a_which == 3 ? "representatives' lines" : "follower comments", a_on ? "on" : "off");
		}
		// MCM > Guild Hall (2.0): what only the hall does, by GuildHall::Only (0 registration, 1 promotion, 2 training, 3 Guild
		// Boxes, 4 library, 5 spell tomes, 6 augments, 7 the party registry), and followers registered by hand
		void SetHallOnly(Tag*, std::int32_t a_which, bool a_on)
		{
			if (a_which >= 0 && a_which < static_cast<std::int32_t>(GuildHall::Only::kCount)) GuildHall::SetOnly(static_cast<GuildHall::Only>(a_which), a_on);
		}
		bool GetGuildHallLoaded(Tag*) { return GuildHall::Loaded(); }
		void SetFollowersByHand(Tag*, bool a_on) { GuildHall::SetFollowersByHand(a_on); }
		// MCM > Guild Hall > Promotion Trials (2.0): on by default; without the hall's trial quests it changes nothing
		void SetPromotionTrials(Tag*, bool a_on) { GuildHall::SetTrials(a_on); }
		void SetVisitingAdventurers(Tag*, bool a_on) { Visitors::SetEnabled(a_on); }
		bool GetPromotionTrialsLoaded(Tag*) { return GuildHall::TrialQuest(1) != nullptr; }
		// the promotion trial's last stage (AGHallTrialQuestScript.Promoted): the Guild Master passed the player, no fee
		void TrialPromote(Tag*) { Guild::TrialPromote(); }
		// Hero of the Guild (the hall's quest "Guild Secrets"): the flag, naming the player Hero (idempotent), and the hold
		// stamps on the card in hand by hold (bit i: 0 Whiterun ... 8 Winterhold, GuildCard::HoldIndex)
		bool         IsHero(Tag*) { return Guild::IsHero(); }
		void         MakeHero(Tag*) { Guild::MakeHero(); }
		std::int32_t HoldStampMask(Tag*) { return GuildCard::HoldStampMask(); }
		// MCM > Audio > Notification sounds: 0 the Guild Drums, 1 the game's own, 2 none
		std::int32_t GetNoticeSoundSet(Tag*) { return static_cast<std::int32_t>(PrismaToast::Sounds()); }
		void         SetNoticeSoundSet(Tag*, std::int32_t a_set) { PrismaToast::SetSounds(static_cast<PrismaToast::SoundSet>(std::clamp(a_set, 0, 2))); }
		std::int32_t GetNoticeVolume(Tag*) { return PrismaToast::Volume(); }
		void         SetNoticeVolume(Tag*, std::int32_t a_step) { PrismaToast::SetVolume(a_step); }
		// the on/off of the first 1.5.0 builds, kept for any script still asking it
		bool  GetNoticeSounds(Tag*) { return PrismaToast::Sounds() != PrismaToast::SoundSet::kNone; }
		void  SetNoticeSounds(Tag*, bool a_on) { PrismaToast::SetSounds(a_on ? PrismaToast::SoundSet::kDrums : PrismaToast::SoundSet::kNone); }
		bool  DebugCue(Tag*, std::int32_t a_cue) { return PrismaToast::Play(static_cast<PrismaToast::Cue>(a_cue), true); }
		bool  DebugCueReplaced(Tag*, std::int32_t a_cue) { return PrismaToast::Replaced(static_cast<PrismaToast::Cue>(a_cue)); }
		bool  GetSkyrimSoundsReplaced(Tag*) { return PrismaToast::AnySkyrimReplaced(); }
		float GetToastSeconds(Tag*) { return PrismaToast::HoldSeconds(); }
		void  SetToastSeconds(Tag*, float a_s) { PrismaToast::SetHoldSeconds(a_s); }
		float GetMinorToastSeconds(Tag*) { return PrismaToast::MinorHoldSeconds(); }
		void  SetMinorToastSeconds(Tag*, float a_s) { PrismaToast::SetMinorHoldSeconds(a_s); }
		std::string GetPlayerLedger(Tag*) { return Guild::LedgerJson(); }  // SkyrimNet: ag_player()
		std::string GetPartyInfo(Tag*, RE::Actor* a_actor) { return Party::SkyrimNetJson(a_actor); }  // SkyrimNet: ag_party()
		std::string GetPartyName(Tag*) { return Party::Name(); }
		// SkyrimNet actions (AG_SkyrimNetActions)
		std::string ActionOpenCounter(Tag*, RE::Actor* a_liaison)
		{
			if (!Adventurers::IsLiaison(a_liaison) || !Guild::Registered()) return "refused";
			Counter::OpenAfterDialogue(Adventurers::LiaisonCity(a_liaison));
			return "opened";
		}
		std::string ActionRegister(Tag*, RE::Actor* a_liaison) { return Guild::ActionRegister(a_liaison); }
		std::string ActionPromote(Tag*, RE::Actor* a_liaison) { return Guild::ActionPromote(a_liaison); }
		std::string ActionReports(Tag*, RE::Actor* a_liaison) { return Guild::ActionReports(a_liaison); }
		std::string ActionReplaceCard(Tag*, RE::Actor* a_liaison) { return Guild::ActionReplaceCard(a_liaison); }
		std::string ActionJoinGuild(Tag*, RE::Actor* a_actor) { return Adventurers::Join(a_actor); }
		std::string JoinGuildByQuest(Tag*, RE::Actor* a_actor) { return Adventurers::JoinByQuest(a_actor); }
		std::string ActionShowCard(Tag*, RE::Actor* a_actor) { return MemberCards::ShowCardOf(a_actor); }
		std::string GetJoinStatus(Tag*, RE::Actor* a_actor) { return Adventurers::JoinStatus(a_actor); }
		// CHIM actions (AGChim, 1.6.0): the same seven, by their code in CHIM/adventurersguild_actions.csv; "" for a code that
		// is not ours, so CHIM can pass it on
		std::string ChimAction(Tag* a_tag, RE::Actor* a_actor, std::string a_command)
		{
			if (const auto at = a_command.find('@'); at != std::string::npos) a_command.resize(at);
			constexpr std::string_view prefix = "ExtCmdAGChim_";
			if (!a_command.starts_with(prefix)) return {};
			const auto what = a_command.substr(prefix.size());
			if (what != "OpenCounter" && what != "Register" && what != "Promote" && what != "Reports" && what != "ReplaceCard" && what != "ShowCard" && what != "Join") return {};
			std::string result;
			if (!a_actor) result = "no one by that name is here";
			else if (what == "OpenCounter") result = ActionOpenCounter(a_tag, a_actor);
			else if (what == "Register") result = ActionRegister(a_tag, a_actor);
			else if (what == "Promote") result = ActionPromote(a_tag, a_actor);
			else if (what == "Reports") result = ActionReports(a_tag, a_actor);
			else if (what == "ReplaceCard") result = ActionReplaceCard(a_tag, a_actor);
			else if (what == "ShowCard") result = ActionShowCard(a_tag, a_actor);
			else result = ActionJoinGuild(a_tag, a_actor);
			if (result.empty()) result = "done";
			SKSE::log::info("CHIM action {} by {}: {}", what, a_actor ? a_actor->GetDisplayFullName() : "(no one)", result);
			return result;
		}

		// ---- dev / test (DevBench) ----
		// A spike (2026-10-30, the hall's map marker): can a map marker exist with no edit of the vanilla world, before the
		// hall is placed (it stands only once the player has been near)? A persistent MapMarker ref at x, y, z in the player's
		// worldspace, wherever the player is, its ExtraMapMarker's data copied from a vanilla marker (it holds a game vtable,
		// so it cannot be made from nothing) and named, added to the player's list of the world's markers. Returns the ref's
		// FormID, or why not.
		std::string DebugMapMarker(Tag*, float a_x, float a_y, float a_z, float a_angle, std::string a_name, std::int32_t a_type)
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* ws = pc ? pc->GetWorldspace() : nullptr;
			auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(0x10);  // MapMarker
			if (!ws || !ws->persistentCell || !dh || !base) return "no worldspace";
			auto& markers = REL::Module::IsVR() ? pc->GetVRPlayerRuntimeData()->currentMapMarkers : pc->GetPlayerRuntimeData().currentMapMarkers;  // (VR keeps it in its own block)
			RE::MapMarkerData* from = nullptr;
			for (auto& h : markers) {
				const auto r = h.get();
				const auto* x = r ? r->extraList.GetByType<RE::ExtraMapMarker>() : nullptr;
				if (x && x->mapData) {
					from = x->mapData;
					break;
				}
			}
			if (!from) return std::format("no vanilla marker to copy ({} in the list)", markers.size());
			const auto ref = dh->CreateReferenceAtLocation(base, RE::NiPoint3(a_x, a_y, a_z), RE::NiPoint3(0.0f, 0.0f, a_angle * 3.14159265f / 180.0f),
				ws->persistentCell, ws, nullptr, nullptr, RE::ObjectRefHandle(), true, true).get();
			if (!ref) return "not created";
			auto* data = RE::malloc<RE::MapMarkerData>();
			std::memcpy(static_cast<void*>(data), from, sizeof(RE::MapMarkerData));
			new (&data->locationName.fullName) RE::BSFixedString(a_name.c_str());
			data->flags = RE::MapMarkerData::Flag::kVisible;
			data->flags.set(RE::MapMarkerData::Flag::kCanTravelTo);
			data->type = static_cast<RE::MARKER_TYPE>(a_type);
			auto* extra = RE::BSExtraData::Create<RE::ExtraMapMarker>();
			extra->mapData = data;
			ref->extraList.Add(extra);
			markers.push_back(ref->GetHandle());
			SKSE::log::info("DebugMapMarker: {:08X} '{}' at ({:.0f}, {:.0f}, {:.0f}), {} markers", ref->GetFormID(), a_name, a_x, a_y, a_z, markers.size());
			return std::format("{:08X}", ref->GetFormID());
		}
		// the Guild Hall's map marker (AG_QuestHelper.MarkRegistrationHall): None without the hall, or before a game is loaded
		RE::TESObjectREFR* HallMapMarker(Tag*) { return Hall::MapMarker(); }
		// Caralion's quest (2026-11-04, plans/caralion-quest.md in the hall's notes): a persistent reference of a_base at x, y, z
		// in Tamriel (angle in game degrees, 0 north, clockwise), made in the worldspace's persistent cell, so it exists while
		// its cell is unloaded and an actor can MoveTo it there, as vanilla moves actors to persistent markers. The quest's
		// spots (Vohd's lair, the ambush) are made this way, never as records in a vanilla cell; the map marker spike above
		// made one 40,000 units from the player. None, and the log says why, if it cannot be made.
		RE::TESObjectREFR* PlaceInTamriel(Tag*, RE::TESForm* a_base, float a_x, float a_y, float a_z, float a_angle)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* ws = RE::TESForm::LookupByID<RE::TESWorldSpace>(0x3C);  // Tamriel
			auto* base = a_base ? a_base->As<RE::TESBoundObject>() : nullptr;
			if (!dh || !ws || !ws->persistentCell || !base) {
				SKSE::log::warn("PlaceInTamriel: not made ({})", !base ? "no base object" : "no Tamriel persistent cell");
				return nullptr;
			}
			const auto ref = dh->CreateReferenceAtLocation(base, RE::NiPoint3(a_x, a_y, a_z), RE::NiPoint3(0.0f, 0.0f, a_angle * 3.14159265f / 180.0f),
				ws->persistentCell, ws, nullptr, nullptr, RE::ObjectRefHandle(), true, true).get();
			if (!ref) {
				SKSE::log::warn("PlaceInTamriel: {:08X} at ({:.0f}, {:.0f}, {:.0f}) not created", base->GetFormID(), a_x, a_y, a_z);
				return nullptr;
			}
			SKSE::log::info("PlaceInTamriel: {:08X} of {:08X} at ({:.0f}, {:.0f}, {:.0f}), angle {:.1f}", ref->GetFormID(), base->GetFormID(), a_x, a_y, a_z, a_angle);
			return ref.get();
		}
		// Caralion's quest (Vohd, an elite at the player's level plus 10, its level shown as the
		// player's + 10): a unique actor base's fixed level, not scaled by the player's. A base's data is not saved, so the
		// quest sets it again on every load; its stats are scaled on the actor itself (saved), by Papyrus. Unique bases only:
		// a shared base would change every actor made from it.
		void SetUniqueLevel(Tag*, RE::TESNPC* a_base, std::int32_t a_level)
		{
			if (!a_base || a_level < 1) return;
			if (!a_base->IsUnique()) {
				SKSE::log::warn("SetUniqueLevel: {:08X} is not unique; not changed", a_base->GetFormID());
				return;
			}
			a_base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kPCLevelMult);
			a_base->actorData.level = static_cast<std::uint16_t>(std::min(a_level, 65535));
			SKSE::log::info("SetUniqueLevel: {:08X} at level {}", a_base->GetFormID(), a_level);
		}
		// a contract the Guild posted itself, paid in hand by the Guild Master (Caralion's quest, Vohd's head: gold,
		// Merit and Reputation, the usual contract reward): what a cleared dungeon of the player's own
		// rank pays (guild.json dungeonGold, dungeonMerit, dungeonRep), the Guild paying the gold too, as it does for dungeons
		void PayGuildContract(Tag*, std::string a_title)
		{
			const int rank = Guild::Rank();
			if (rank < 0) return;
			Guild::AddGold(Guild::DungeonGold(rank));
			Guild::AddReward(Guild::DungeonMerit(rank), Guild::DungeonRep(rank), a_title);
			SKSE::log::info("PayGuildContract '{}': rank {} rates", a_title, rank);
		}
		// where a reference really is (DevBench): its cell, worldspace, position, whether its 3D is loaded and it persists
		std::string DebugRefInfo(Tag*, RE::TESObjectREFR* a_ref)
		{
			if (!a_ref) return "none";
			auto* cell = a_ref->GetParentCell();
			const auto* ws = a_ref->GetWorldspace();
			std::string where = "no cell";
			if (cell) {
				const auto* c = cell->IsExteriorCell() ? cell->GetCoordinates() : nullptr;
				where = c ? std::format("exterior cell {},{}", c->cellX, c->cellY)
				          : (ws && cell == ws->persistentCell ? std::string("the worldspace's persistent cell") : std::format("cell {:08X} {}", cell->GetFormID(), cell->GetFormEditorID()));
			}
			const auto p = a_ref->GetPosition();
			const auto* actor = a_ref->As<RE::Actor>();
			return std::format("{:08X} {} in {} ({}), at ({:.0f}, {:.0f}, {:.0f}), 3D {}, {}, {}{}", a_ref->GetFormID(), a_ref->GetDisplayFullName(), where,
				ws ? ws->GetFormEditorID() : "no worldspace", p.x, p.y, p.z, a_ref->Is3DLoaded() ? "loaded" : "not loaded",
				a_ref->IsPersistent() ? "persistent" : "temporary", a_ref->IsDisabled() ? "disabled" : "enabled",
				actor ? std::format(", {}", actor->IsDead() ? "dead" : "alive") : std::string());
		}
		std::string  DebugDump(Tag*) { return Guild::Dump(); }
		// parties (DevBench): the ledger, and the lifecycle without the counter
		std::string DebugPartyDump(Tag*) { return Party::Dump(); }
		std::string DebugPartyFound(Tag*, std::string a_name, RE::Actor* a_founder) { return Party::Found(std::move(a_name), { a_founder }); }
		std::string DebugPartyAdd(Tag*, RE::Actor* a_actor) { return Party::Add(a_actor); }
		std::string DebugPartyRemove(Tag*, RE::Actor* a_actor) { return a_actor ? Party::Remove(Adventurers::StableKey(a_actor)) : ""; }
		std::string DebugPartyDisband(Tag*) { return Party::Disband(); }
		void        DebugPartyBond(Tag*, RE::Actor* a_actor, float a_amount) { Party::AddBond(a_actor, a_amount); }
		std::string DebugPartyRenown(Tag*, float a_target) { return Party::DebugSetRenown(a_target); }
		std::string  DebugDungeon(Tag*) { return Dungeons::DebugInfo(); }
		std::string  DebugHoldDungeons(Tag*) { return Dungeons::DebugHold(); }
		std::string  DebugClearDungeon(Tag*) { return Dungeons::DebugClear(); }
		std::string  DebugMemberCards(Tag*) { return MemberCards::Debug(); }
		void         MemberCardGiven(Tag*, RE::Actor* a_owner) { MemberCards::Given(a_owner); }
		std::string  DebugStampSay(Tag*, std::int32_t a_n) { return Counter::SayStampLine(0, 0, a_n == 2); }
		// (2026-11-21) A quest NPC guarded from SkyrimNet's actions while a quest needs him at its marks, his talking left alone:
		// SkyrimNet's AI made Willem follow the player in Guild Secrets (its AccompanyTarget action, a FollowPlayer package at
		// priority 10, over the quest's). On: (1) a FollowPlayer row listed as the Guild's, not removable (SkyrimNetApi.ListPackage):
		// SkyrimNet's AccompanyTarget and SeverActions' StartFollowing are offered only while the actor has no FollowPlayer, and
		// SkyrimNet refuses anyone else's FollowPlayer on a row its owner locked; a FollowPlayer it had applied goes first
		// (UnregisterPackage; ours, locked, it cannot remove); (2) busy (SkyrimNet's PublicSetActorBusy, API v6+), which other
		// plugins' multi-step actions check (SeverActions' arrests set it to keep travel, escort and follow off an actor). Off:
		// our row removed (UnregisterPackageEx, ours only) and the busy state cleared. Nothing without SkyrimNet.dll.
		// Returns whether SkyrimNet took the busy state.
		bool GuardFromSkyrimNet(Tag*, RE::Actor* a_actor, bool a_on, std::string a_reason)
		{
			HMODULE dll = GetModuleHandleW(L"SkyrimNet.dll");
			if (!a_actor || !dll) return false;
			using SetBusyFn = bool (*)(std::uint32_t, const char*);
			using ClearBusyFn = bool (*)(std::uint32_t);
			auto* setBusy = reinterpret_cast<SetBusyFn>(GetProcAddress(dll, "PublicSetActorBusy"));
			auto* clearBusy = reinterpret_cast<ClearBusyFn>(GetProcAddress(dll, "PublicClearActorBusy"));
			const auto id = a_actor->GetFormID();
			if (a_reason.empty()) a_reason = "Adventurers Guild quest";
			const bool busy = a_on ? (setBusy && setBusy(id, a_reason.c_str())) : (clearBusy && clearBusy(id));
			if (auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
				if (a_on) {
					vm->DispatchStaticCall("SkyrimNetApi", "UnregisterPackage", RE::MakeFunctionArguments(static_cast<RE::Actor*>(a_actor), RE::BSFixedString("FollowPlayer")), cb);
					vm->DispatchStaticCall("SkyrimNetApi", "ListPackage", RE::MakeFunctionArguments(static_cast<RE::Actor*>(a_actor), RE::BSFixedString("FollowPlayer"),
						RE::BSFixedString("AdventurersGuild"), RE::BSFixedString(a_reason), false, true), cb);
				} else {
					vm->DispatchStaticCall("SkyrimNetApi", "UnregisterPackageEx", RE::MakeFunctionArguments(static_cast<RE::Actor*>(a_actor), RE::BSFixedString("FollowPlayer"),
						RE::BSFixedString("AdventurersGuild")), cb);
				}
			}
			SKSE::log::info("GuardFromSkyrimNet: {:08X} {} ({}): busy {}{}", id, a_on ? "guarded" : "released", a_reason, busy ? "set" : "not set",
				setBusy ? "" : " (SkyrimNet before its busy API)");
			return busy;
		}
		// every hold stamp missing from the card in hand, as if earned at each hold's counter (the record, the toast, the
		// mod event AG_HoldStamped, the all-stamps global), on the game's own thread
		std::string  DebugStampAllHolds(Tag*)
		{
			SKSE::GetTaskInterface()->AddTask([] { GuildCard::DebugStampAllHolds(); });
			return "queued: see the log (GuildCard: DebugStampAllHolds) and HoldStampMask";
		}
		void         DebugRegister(Tag*) { Guild::DebugRegister(); }
		void         DebugPromote(Tag*) { Guild::DebugPromote(); }
		void         DebugSetRank(Tag*, std::int32_t a_rank) { Guild::DebugSetRank(a_rank); }
		std::int32_t DebugVisit(Tag*, std::int32_t a_count) { return Visitors::Visit(a_count); }
		std::int32_t DebugVisitors(Tag*) { return Visitors::Active(); }
		void         DebugVisitorsOut(Tag*) { Visitors::SendAllOut(); }
		std::int32_t DebugRoad(Tag*, std::int32_t a_count) { return Roads::Meet(a_count); }
		RE::BSFixedString DebugRoads(Tag*) { return Roads::Describe(); }
		void         DebugAddMerit(Tag*, std::int32_t a_n) { Guild::AddReward(a_n, a_n, "debug"); }  // both currencies
		void         DebugAddRep(Tag*, std::int32_t a_n) { Guild::AddReputation(static_cast<float>(a_n), "debug"); }
		std::string  DebugThreat(Tag*) { return Kills::DebugThreat(); }
		std::string  DebugKill(Tag*, std::int32_t a_ref) { return Kills::DebugKill(static_cast<RE::FormID>(a_ref)); }
		void         DebugReset(Tag*) { Guild::DebugReset(); }
		void         DebugBoard(Tag*) { MissiveWatch::DebugBoard(); }
		void         DebugHallRoll(Tag*) { MissiveWatch::DebugHallRoll(); }
		void         DebugCompleteMissive(Tag*, std::string a_formId) { MissiveWatch::DebugComplete(a_formId); }
		std::string  DebugAdventurer(Tag*, RE::Actor* a_actor) { return Adventurers::Describe(a_actor); }
		void         OpenCounter(Tag*) { Counter::Open(); }
		void         OpenGuildBoard(Tag*) { GuildBoard::Open(); }
		void         OpenLeaderBoard(Tag*) { LeaderBoard::Open(); }
		std::int32_t LeaderBoardRank(Tag*) { return LeaderBoard::Rank(); }
		std::int32_t LeaderBoardRivalRank(Tag*) { return LeaderBoard::RivalRank(); }
		void         LeaderBoardEndRival(Tag*, std::int32_t a_how) { LeaderBoard::EndRival(a_how); }
		std::string  DebugLeaderBoard(Tag*) { return LeaderBoard::Dump(); }
		std::string  DebugLevelLabel(Tag*, std::int32_t a_mode, float a_margin) { return LevelDisplay::DebugFit(a_mode, a_margin); }
		std::string  DebugLevelDump(Tag*, float a_avail) { return LevelDisplay::DebugDump(a_avail); }
		void         DebugToast(Tag*) { PrismaToast::Show("TEST NOTICE", "Adventurers Guild notice check"); }
		void         DebugSetAppraisal(Tag*, std::int32_t a_tier) { Guild::SetAppraisalLevel(a_tier); }
		std::int32_t GetAppraisalLevel(Tag*) { return Guild::AppraisalLevel(); }
		void         DebugAddReport(Tag*, std::string a_title, std::int32_t a_gold, std::int32_t a_merit) { Guild::AddReport("debug", a_title, "Added from DevBench", a_gold, a_merit, a_merit); }
		std::string  DebugBuy(Tag*, std::string a_id)
		{
			// Papyrus keeps one spelling per string, case-blind: "perk" arrives as "Perk" (a Papyrus type name)
			if (_stricmp(a_id.c_str(), "perk") == 0) a_id = "perk";
			return Guild::BuyService(a_id);
		}
		std::string  DebugWareMake(Tag*, std::int32_t a_tier)
		{
			std::string err;
			const auto  made = Wares::Make(a_tier, err);
			return made ? made->log : "failed: " + err;
		}
		std::string  DebugWaresDump(Tag*) { return Wares::DebugDump(); }
		std::string  DebugRollWares(Tag*, std::int32_t a_count) { return Wares::DebugRoll(a_count); }
		void         SetNameMode(Tag*, std::int32_t a_mode) { Names::SetMode(a_mode); }
		std::int32_t GetNameMode(Tag*) { return Names::GetMode(); }
		void         NameSiteAllow(Tag*, std::int32_t a_rva, bool a_on) { Names::AllowSite(a_rva, a_on); }
		void         NameSiteReset(Tag*) { Names::ResetCounts(); }
		std::vector<std::string> GetNameSites(Tag*) { return Names::SiteReport(); }
	}

	bool RegisterPapyrus(RE::BSScript::IVirtualMachine* a_vm)
	{
#define REG(fn) a_vm->RegisterFunction(#fn, kClass, fn)
		REG(GetGuildRank);
		REG(IsRegistered);
		REG(GetMerit);
		REG(GetReputation);
		REG(IsPromotionReady);
		REG(GetThreatRank);
		REG(GetRankLetter);
		REG(GetRankFromLevel);
		REG(DayOfWeek);
		REG(GetActorGuildRank);
		REG(GetActorGuildStatus);
		REG(ReloadConfig);
		REG(IsPreparedForUninstall);
		REG(PrepareUninstall);
		REG(RankResetText);
		REG(RecalculateRank);
		a_vm->RegisterFunction("GetSLevel", kClass, SLevelGet);  // not REG: AG::GetSLevel has the same name
		REG(GetDefaultSLevel);
		a_vm->RegisterFunction("SetSLevel", kClass, SLevelSet);
		REG(GetRankLevel);
		REG(NoticeRankLevelsKept);
		REG(GetRepScale);
		REG(GetDefaultRepScale);
		REG(SetRepScale);
		REG(GetRankReputation);
		REG(GetWorkAbove);
		REG(GetDefaultWorkAbove);
		REG(SetWorkAbove);
		REG(GetNoticeRefreshDays);
		REG(SetNoticeRefreshDays);
		REG(GetNoticeBoardActive);
		REG(IsSaveFromBefore140);
		REG(CancelUninstall);
		REG(UninstallText);
		REG(IsGuildLiaison);
		REG(SetTrainerSkill);
		REG(GetActorGuildNote);
		REG(GetShowGuildRank);
		REG(SetShowGuildRank);
		REG(GetShowThreatRank);
		REG(SetShowThreatRank);
		REG(GetShowLevelSuffix);
		REG(SetShowLevelSuffix);
		REG(SetCardHotkey);
		REG(ToggleGuildCard);
		REG(Tr);
		REG(CardKeyConflictText);
		REG(SetSkyrimNetReady);
		REG(GetIntegrationNames);
		REG(GetIntegrationStates);
		REG(GetDetailedLog);
		REG(SetDetailedLog);
		REG(GetShowRankUpToast);
		REG(SetShowRankUpToast);
		REG(GetAudioOption);
		REG(SetAudioOption);
		REG(SetHallOnly);
		REG(SetPromotionTrials);
		REG(SetVisitingAdventurers);
		REG(GetPromotionTrialsLoaded);
		REG(TrialPromote);
		REG(IsHero);
		REG(MakeHero);
		REG(HoldStampMask);
		REG(GetGuildHallLoaded);
		REG(SetFollowersByHand);
		REG(GetNoticeSoundSet);
		REG(SetNoticeSoundSet);
		REG(GetNoticeVolume);
		REG(SetNoticeVolume);
		REG(GetNoticeSounds);
		REG(SetNoticeSounds);
		REG(DebugCue);
		REG(DebugCueReplaced);
		REG(GetSkyrimSoundsReplaced);
		REG(GetToastSeconds);
		REG(SetToastSeconds);
		REG(GetMinorToastSeconds);
		REG(SetMinorToastSeconds);
		REG(GetPlayerLedger);
		REG(ActionOpenCounter);
		REG(ActionRegister);
		REG(ActionPromote);
		REG(ActionReports);
		REG(ActionReplaceCard);
		REG(ActionJoinGuild);
		REG(JoinGuildByQuest);
		REG(ActionShowCard);
		REG(ChimAction);
		REG(GetPartyInfo);
		REG(GetPartyName);
		REG(GetJoinStatus);
		REG(DebugDump);
		REG(DebugMapMarker);
		REG(PlaceInTamriel);
		REG(HallMapMarker);
		REG(DebugRefInfo);
		REG(SetUniqueLevel);
		REG(PayGuildContract);
		REG(DebugPartyDump);
		REG(DebugPartyFound);
		REG(DebugPartyAdd);
		REG(DebugPartyRemove);
		REG(DebugPartyDisband);
		REG(DebugPartyRenown);
		REG(DebugPartyBond);
		REG(DebugDungeon);
		REG(DebugClearDungeon);
		REG(DebugStampSay);
		REG(DebugStampAllHolds);
		REG(GuardFromSkyrimNet);
		REG(DebugMemberCards);
		REG(MemberCardGiven);
		REG(DebugRegister);
		REG(DebugPromote);
		REG(DebugSetRank);
		REG(DebugVisit);
		REG(DebugVisitors);
		REG(DebugVisitorsOut);
		REG(DebugRoad);
		REG(DebugRoads);
		REG(DebugAddMerit);
		REG(DebugAddRep);
		REG(DebugThreat);
		REG(DebugHoldDungeons);
		REG(DebugKill);
		REG(DebugReset);
		REG(DebugBoard);
		REG(DebugHallRoll);
		REG(DebugCompleteMissive);
		REG(DebugAdventurer);
		REG(OpenCounter);
		REG(OpenGuildBoard);
		REG(OpenLeaderBoard);
		REG(LeaderBoardRank);
		REG(LeaderBoardRivalRank);
		REG(LeaderBoardEndRival);
		REG(DebugLeaderBoard);
		REG(DebugToast);
		REG(DebugLevelDump);
		REG(DebugLevelLabel);
		REG(DebugSetAppraisal);
		REG(GetAppraisalLevel);
		REG(DebugAddReport);
		REG(DebugBuy);
		REG(DebugWareMake);
		REG(DebugWaresDump);
		REG(DebugRollWares);
		REG(SetNameMode);
		REG(GetNameMode);
		REG(NameSiteAllow);
		REG(NameSiteReset);
		REG(GetNameSites);
#undef REG
		SKSE::log::info("Papyrus natives registered on {}", kClass);
		return true;
	}
}
