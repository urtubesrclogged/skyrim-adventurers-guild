// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "Diag.h"
#include "GameText.h"
#include "ControlsGuard.h"
#include "GuildCard.h"
#include "Guild.h"

#include "Adventurers.h"
#include "BountyWatch.h"
#include "Dungeons.h"
#include "MemberCards.h"
#include "Party.h"
#include "LeaderBoard.h"
#include "Counter.h"
#include "GuildHall.h"
#include "hall/hall.h"
#include "MissiveWatch.h"
#include "NoticeWatch.h"
#include "PetitionWatch.h"
#include "QuestBoard.h"
#include "Loc.h"
#include "HeroesPlaque.h"
#include "PrismaToast.h"
#include "RankCore.h"
#include "Shop.h"
#include "SkyrimNetData.h"
#include "ChimData.h"
#include "Wares.h"
#include "Recruit.h"
#include "BioSeeds.h"
#include "Challenge.h"
#include "Rescue.h"
#include "NamedParties.h"
#include "Visitors.h"

#include <SimpleIni.h>
#include <chrono>
#include <deque>
#include <unordered_set>
#include <fstream>
#include <mutex>
#include <set>

namespace AG::Guild
{
	namespace
	{
		constexpr const char* kPlugin = "AdventurersGuild.esp";
		constexpr std::uint32_t kUID = 'AGLD';
		constexpr std::uint32_t kRec = 'DATA';
		constexpr std::size_t   kHistoryCap = 60;

		// ---- config (guild.json) ----
		struct Config
		{
			int                          fee{ 50 };
			int                          promotionFee{ 50 };
			int                          cardFee{ 25 };  // a replacement guild card (the first is free)
			int                          memberCardRep{ 5 };       // Reputation for another adventurer's card brought back
			float                        memberCardDays{ 3.0f };   // days until a member whose card is gone has a replacement
			int                          stampDungeons{ 8 };  // dungeons cleared in a hold for its stamp on the card
			float                        repPerBountyGold{ 0.1f };  // Reputation lost per gold of new bounty
			int                          bountyFeePercent{ 5 };     // the Guild's fee for paying the player's bounties at a counter (1.5.0)
			float                        abandonShare{ 0.5f };      // of a taken missive's Reputation, lost when it is given up
			std::array<int, kRankCount>  reputation{ 0, 150, 550, 1400, 2800, 5000 };
			int                          cap{ 2 };  // C
			std::array<int, kRankCount>  missiveMerit{ 5, 10, 15, 25, 30, 50 };
			std::array<int, kRankCount>  missiveRep{ 8, 15, 30, 55, 65, 75 };
			std::array<int, kRankCount>  dungeonMerit{ 5, 10, 20, 30, 40, 50 };
			std::array<int, kRankCount>  dungeonRep{ 8, 15, 30, 55, 65, 100 };
			KillRewards                  kills;
			std::array<int, kRankCount>  dungeonGold{ 50, 100, 175, 275, 400, 600 };
			std::array<int, kRankCount>  intelMerit{ 5, 8, 12, 18, 25, 35 };
		};
		Config g_cfg;

		// ---- state (co-save) ----
		struct Report
		{
			std::string kind, title, detail;
			int         gold{ 0 }, merit{ 0 }, rep{ 0 };
			std::string key;  // a cleared dungeon's report: which dungeon (hold stamps count it once handed in)
		};
		struct Entry
		{
			float       day{ 0 };
			std::string text;
		};

		std::mutex                   g_lock;
		bool                         g_registered{ false };
		std::atomic<bool>            g_oldRankLevels{ false };  // this game's Guild record predates 1.4.0 (no rank-S level in it)
		int                          g_rank{ -1 };
		int                          g_merit{ 0 };
		int                          g_reputation{ 0 };
		float                        g_repCarry{ 0.0f };  // fractional Reputation (kills pay 0.5) not yet whole
		bool                         g_regMissiveGiven{ false };
		bool                         g_lastReady{ false };
		float                        g_registeredDay{ -1.0f };
		float                        g_promotedDay{ -1.0f };  // game day of the last promotion (world gossip)
		constexpr float              kGossipDays = 3.0f;      // guards talk about a promotion this long
		std::array<int, kRankCount>  g_missives{};
		int                          g_goldEarned{ 0 };
		// career record for the Guild Card (counted from v1.11: older saves start these at 0)
		int                          g_kills{ 0 };        // foes credited to the player's side
		int                          g_bigKills{ 0 };     // dragons, giants, bosses
		int                          g_trophiesSold{ 0 };
		std::vector<Report>          g_reports;   // unclaimed, paid at the counter
		std::deque<Entry>            g_history;   // newest first
		std::atomic<int>             g_appraisal{ 0 };  // 0 = none, 1..3 = Appraisal I..III
		// "Prepare to Uninstall" (MCM): every ability and perk of ours is taken back and nothing re-grants it, so
		// the plugin can be removed without leaving stat changes baked into the save. Cancel restores everything.
		std::atomic<bool>            g_dormant{ false };
		std::atomic<SaveData>        g_saveData{ SaveData::kNone };  // set as a save loads; see Guild.h
		// Hero of the Guild (2.0, the hall's quest "Guild Secrets"): still rank S to the engine; the card shows SS, the
		// blessing ability is on the player, and the Heroic Guild Box is offered, the first one free (co-save)
		std::atomic<bool>            g_hero{ false };
		std::atomic<int>             g_heroYear{ 0 };          // the year (4E) the player was named Hero (the Heroes plaque); 0 not known
		std::atomic<bool>            g_heroBoxTaken{ false };  // the free first Heroic box has been bought
		// (2.0) a promotion that unlocks a Guild Box tier (D the Guild Box, C Blessed, B Cursed) gives the first box of that
		// tier: it is free at the counter until taken (co-save; caller holds g_lock). Only promotions from this version on
		std::set<int>                g_freeBoxes;
		std::array<int, 3>           g_training{};      // purchased steps: Health, Stamina, Magicka
		int                          g_perkPoints{ 0 }; // perk points bought (1.6.0); the points themselves live in the game's save
		// MCM > System > Reputation for ranks (1.6.3): percent of guild.json's promotion Reputation this game asks for,
		// for a game that levels faster or slower than the vanilla curve. Kept per save, like the level of rank S.
		constexpr int                kRepScaleDefault = 100, kRepScaleMin = 50, kRepScaleMax = 200;
		std::atomic<int>             g_repScale{ kRepScaleDefault };
		// MCM > System > Work one rank above (1.6.3): missives, notices and dungeon intel one rank above the player's are
		// open to them too. Kept per save; a save from before it, and a game with no MCM, take [System] TakeWorkAbove.
		std::atomic<bool>            g_workAbove{ false };

		bool WorkAboveIni()
		{
			CSimpleIniA ini;
			return ini.LoadFile("Data/SKSE/Plugins/AdventurersGuild.ini") >= 0 && ini.GetBoolValue("System", "TakeWorkAbove", false);
		}

		// The Reputation rank a_rank asks for in this game: guild.json's, scaled by the MCM's percent
		int RepNeeded(int a_rank)
		{
			const int base = g_cfg.reputation[std::clamp(a_rank, 0, kRankCount - 1)];
			return static_cast<int>(std::lround(base * g_repScale.load() / 100.0));
		}

		// ---- our forms ----
		RE::TESGlobal*       g_gRank{ nullptr };
		RE::TESGlobal*       g_gRegistered{ nullptr };
		RE::TESGlobal*       g_gRecentPromo{ nullptr };      // AG_RecentPromotionGlobal: rank just reached, else -1
		RE::TESFaction*      g_retiredFaction{ nullptr };    // AG_RetiredAdventurerFaction, for world dialogue
		RE::TESFaction*      g_wandererFaction{ nullptr };   // AG_WanderingAdventurerFaction: rank in it = their Guild rank
		RE::TESFaction*      g_rankFaction{ nullptr };       // AG_AdventurerRankFaction: a NAMED member's rank (their own lines read it)
		RE::TESFaction*      g_promotedFaction{ nullptr };   // AG_AdventurerPromotedFaction: rank 0 for a few days after one rises
		RE::TESFaction*      g_liaisonFaction{ nullptr };    // AG_GuildLiaisonFaction, for SkyrimNet actions
		RE::TESFaction*      g_hallFaction{ nullptr };       // the Guild Hall's AGHall2GuildFaction (2.0): owns the hall, so a member takes its clutter freely
		RE::TESGlobal*       g_gReports{ nullptr };          // AG_ReportsWaitingGlobal, for SkyrimNet actions
		RE::TESGlobal*       g_gReady{ nullptr };
		RE::TESGlobal*       g_gRegFee{ nullptr };
		RE::TESGlobal*       g_gPromoFee{ nullptr };
		RE::TESGlobal* g_gCardFee{ nullptr };
		// Conduct: the bounty last seen in each crime faction (by StableKey; co-save), so a rise can be told from a
		// bounty the player already had. g_bountyKnown is false on a save from before this existed: the first look only
		// takes note. g_bountyActive: the player has a bounty somewhere, which puts promotion on hold.
		std::map<std::string, int> g_bountySeen;
		bool                       g_bountyKnown{ false };
		double                     g_bountyCarry{ 0.0 };  // the fraction of a Reputation point small bounties have not yet cost
		std::atomic<bool>          g_bountyActive{ false };
		std::string                g_bountyWhere;         // where it is, for the counter: "Whiterun (40 gold)", more joined by commas
		// ExcuseBounty: each crime faction's non-violent bounty when it was excused, until when a rise above it is taken back,
		// and why (for the log)
		std::map<RE::TESFaction*, int>        g_excusedBase;
		std::chrono::steady_clock::time_point g_excusedUntil{};
		std::string                           g_excusedWhy;
		RE::TESTopic*  g_replaceTopic{ nullptr };  // the player's "I've lost my guild card" line: the DLL writes the fee into it
		// Liaison dialogue lines by role (dialogue.resolved.json). Staff/referral lines are not listed,
		// so choosing a topic at a non-guild inn only gets the innkeeper's pointer to the right city.
		//
		// A line is recognised WHEN IT IS SPOKEN, never from a table of forms looked up at start-up (1.4.2). Until 1.4.1
		// each line was looked up once, at kDataLoaded, and kept; on a player's 1.6.1170 game with some 2,900 light
		// plugins every one of the 147 lookups failed (their log, 2026-10-11: "0 register, 0 promote, 0 business lines";
		// every other record of the plugin was found), so for that whole session the innkeeper said her line and nothing
		// happened. The same file on another 1.6.1170 game found them all: the cause is in that install, unknown and not
		// ours to find. So nothing here depends on that moment any more: the line's own ID is taken apart when the game
		// reports it (RoleOfLine), and a line that is not at our IDs is recognised by its topic and kind.
		enum class Role { kNone, kRegister, kPromote, kBusiness, kReplace, kStamp, kCardHandIn, kRankings, kStampHall, kSentToHall };
		RE::TESFaction*                         g_stampEarnedFaction = nullptr;  // on a liaison whose hold's stamp is earned
		RE::TESFaction*                         g_stampDueFaction = nullptr;     // on a stamp keeper who owes the player a stamp
		RE::BGSPerk*                            g_stampPerk = nullptr;           // buy prices x0.85 while g_gStampDiscount is 1
		RE::TESGlobal*                          g_gStampDiscount = nullptr;      // 1 in a hold whose stamp is on the card in hand
		RE::TESGlobal*                          g_gStampWanted = nullptr;        // 1 for a member in a hold whose stamp is not on the card
		std::mutex                              g_stampActorsLock;
		std::vector<RE::ObjectRefHandle>        g_stampActors;                   // liaisons and keepers seen loaded this session
		std::unordered_map<std::uint32_t, Role> g_roleOfLocal;  // the plugin's own line IDs (0xA00...), as the json gives them
		std::atomic<RE::FormID>                 g_ownBase{ 0 }, g_ownMask{ 0 };  // this session's form IDs of the plugin: base and local part
		std::atomic<bool>                       g_saidByTopic{ false };
		std::atomic<std::uint32_t>              g_saidNothing{ 0 };  // one bit for each of the four acting topics: "spoken, nothing done" is logged once
		std::vector<std::uint32_t>              g_lineLocals;        // every line ID the json names, for the count taken again at the first load
		int                                     g_foundAtStart = -1;
		RE::TESQuest*        g_regQuest{ nullptr };
		RE::TESObjectBOOK*   g_regMissive{ nullptr };
		RE::TESObjectBOOK*   g_regMissiveHall{ nullptr };  // the same notice while registration is the Guild Hall's alone (2.0)
		RE::TESBoundObject*  g_gold{ nullptr };
		std::array<RE::BGSPerk*, 3>                g_appraisalPerks{};
		std::array<std::vector<RE::SpellItem*>, 3> g_trainSpells;  // [stat][step-1]
		std::vector<RE::SpellItem*>                g_augmentSpells;  // [index in shop.json's list]
		int                                        g_augment{ -1 };  // the Augment the player has; guarded by g_lock
		float                                      g_augmentUntil{ 0.0f };  // game days passed at which it ends
		RE::SpellItem*                             g_heroAbility{ nullptr };  // AG_Ab_HeroOfTheGuild (0xCDD): on the player while a Hero

		void Hud(const std::string& a_msg)
		{
			SKSE::GetTaskInterface()->AddTask([a_msg] { RE::SendHUDMessage::ShowHUDMessage(a_msg.c_str()); });
		}

		void SendModEvent(const char* a_name, const std::string& a_str, float a_num)
		{
			SKSE::ModCallbackEvent ev{ a_name, a_str.c_str(), a_num, RE::PlayerCharacter::GetSingleton() };
			if (auto* src = SKSE::GetModCallbackEventSource()) src->SendEvent(&ev);
		}

		// The quest's first step, its script's Begin (the stamps' objectives, or "speak to Willem"): called once Quest.Start has
		// returned, so the quest is running. (2026-11-21: a quest started by a call runs no OnInit then - that ran once, when the
		// game first set the quest up - so the script was never told and the quest sat at stage 0.) Begin does nothing past stage 0.
		void BeginGuildSecrets(RE::TESQuest* a_q, const char* a_why)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_q) return;
			const auto handle = vm->GetObjectHandlePolicy()->GetHandleForObject(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), a_q);
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments();
			const bool ok = handle && vm->DispatchMethodCall(handle, "AGHallGuildSecretsQuestScript", "Begin", args, cb);
			delete args;
			SKSE::log::info("Guild: Guild Secrets begun ({}){}", a_why, ok ? "" : " - the call was not made");
		}

		class SecretsStarted : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			void operator()(RE::BSScript::Variable a_result) override
			{
				const bool started = a_result.IsBool() && a_result.GetBool();
				SKSE::GetTaskInterface()->AddTask([started] {
					auto* q = GuildHall::GuildSecretsQuest();
					if (started && q && q->GetCurrentStageID() == 0) BeginGuildSecrets(q, "started");
					else if (!started) SKSE::log::warn("Guild: Guild Secrets did not start (Quest.Start returned false)");
				});
			}
			bool CanSave() const override { return false; }
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}
		};

		// The hall's quest "Guild Secrets" (2.0) is offered to a rank S member who is not yet a Hero: started right after a
		// promotion to S, and on every game load while it is neither running nor done; once Quest.Start returns, its script's
		// Begin (above). A save where it runs still at stage 0 is begun on load. Nothing without the hall's plugin, a hall built
		// before the quest, or while prepared for uninstall. Started through Papyrus's Quest.Start (on every runtime).
		void StartGuildSecrets(const char* a_why)
		{
			if (g_hero.load() || g_dormant.load()) return;
			{
				std::lock_guard l(g_lock);
				if (!g_registered || g_rank != kRankCount - 1) return;
			}
			auto* q = GuildHall::GuildSecretsQuest();
			if (!q || q->IsCompleted() || q->GetCurrentStageID() >= 100) return;
			if (QuestBoard::Running(q)) {
				if (q->GetCurrentStageID() == 0) BeginGuildSecrets(q, std::format("running at stage 0, {}", a_why).c_str());
				return;
			}
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			const auto handle = vm->GetObjectHandlePolicy()->GetHandleForObject(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), q);
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb(new SecretsStarted());
			auto* args = RE::MakeFunctionArguments();
			const bool ok = handle && vm->DispatchMethodCall(handle, "Quest", "Start", args, cb);
			delete args;
			SKSE::log::info("Guild: the hall's quest Guild Secrets {:08X} started ({}){}", q->GetFormID(), a_why, ok ? "" : " - the call was not made");
		}

		float Today()
		{
			auto* cal = RE::Calendar::GetSingleton();
			return cal ? cal->GetDaysPassed() : 0.0f;
		}

		// caller holds g_lock
		// a_news: CHIM's NPCs hear of it too (ChimData), not of the bookkeeping (uninstall, a record reset from the level)
		void LogLocked(std::string a_text, bool a_news = true)
		{
			if (a_news) ChimData::News(a_text);
			g_history.push_front({ Today(), std::move(a_text) });
			while (g_history.size() > kHistoryCap) g_history.pop_back();
		}

		// Quest objective display goes through Papyrus (Quest.SetObjectiveDisplayed has no native
		// CommonLib equivalent): tiny global functions in AG_QuestHelper.psc.
		void CallQuestFn(const char* a_fn)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !g_regQuest) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(g_regQuest));
			vm->DispatchStaticCall("AG_QuestHelper", a_fn, args, cb);
		}
		// the same, with where the player registers (2.0: true = the Guild Hall)
		void CallQuestFn(const char* a_fn, bool a_hall)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !g_regQuest) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto* args = RE::MakeFunctionArguments(static_cast<RE::TESQuest*>(g_regQuest), static_cast<bool>(a_hall));
			vm->DispatchStaticCall("AG_QuestHelper", a_fn, args, cb);
		}

		int GoldCount()
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (!pc || !g_gold) return 0;
			auto counts = pc->GetInventoryCounts([](RE::TESBoundObject& o) { return &o == g_gold; });
			auto it = counts.find(g_gold);
			return it == counts.end() ? 0 : it->second;
		}

		// The next rank's promotion trial has been started (the clerk sent the player to Willem, stage 10 on): the eligibility
		// was checked when the player asked for the promotion, and from then on the quest decides; level, Reputation and a
		// bounty are not asked again until it ends (a Guild Box bought during the trial spends
		// Reputation, and the passed trial's card was refused for being 75 short, with nothing saying why)
		bool TrialStarted(int a_rank)
		{
			if (!GuildHall::TrialsOn()) return false;
			auto* q = GuildHall::TrialQuest(a_rank);
			if (!q || !q->IsRunning()) return false;
			const auto stage = q->GetCurrentStageID();
			return stage >= 10 && stage < 100;
		}

		// caller holds g_lock
		bool ReadyLocked()
		{
			if (!g_registered || g_rank < 0 || g_rank >= kRankCount - 1) return false;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			const int next = g_rank + 1;
			if (TrialStarted(next)) return true;  // checked when the trial began; the quest decides now
			return pc && !g_bountyActive.load() && g_reputation >= RepNeeded(next) && pc->GetLevel() >= MinLevel(next);
		}

		// Everything a promotion needs is met, but a bounty has it on hold (never during a started trial)
		bool BlockedLocked()
		{
			if (!g_registered || g_rank < 0 || g_rank >= kRankCount - 1 || !g_bountyActive.load()) return false;
			auto* pc = RE::PlayerCharacter::GetSingleton();
			const int next = g_rank + 1;
			return pc && !TrialStarted(next) && g_reputation >= RepNeeded(next) && pc->GetLevel() >= MinLevel(next);
		}

		// Placement at registration: highest rank whose level floor the player meets, capped.
		int PlacementLocked()
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			const int level = pc ? pc->GetLevel() : 1;
			return std::min(FromLevel(level), std::clamp(g_cfg.cap, 0, kRankCount - 1));
		}

		// The "Join the Guild" missive's note has done its job once the player is registered: it goes from their pack
		// (it used to stay, unlike a finished missive's note - Nexus, 2026-10-16). 1.5.0.
		void DropRegistrationNote()
		{
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (!pc) return;
			for (auto* note : { g_regMissive, g_regMissiveHall }) {  // whichever of the two notices the player was given
				if (!note) continue;
				const auto counts = pc->GetInventoryCounts([note](RE::TESBoundObject& a_o) { return &a_o == note; });
				const auto it = counts.find(note);
				if (it == counts.end() || it->second <= 0) continue;
				pc->RemoveItem(note, it->second, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				SKSE::log::info("Guild: the registration missive's note is taken from the player's pack (registered)");
			}
		}

		void DoRegister()
		{
			const int fee = g_cfg.fee;
			if (GoldCount() < fee) {
				Hud(Loc::F("$AG_Reg_FeeNeeded", "The Guild's registration fee is {} gold.", fee));
				return;
			}
			int rank;
			{
				std::lock_guard l(g_lock);
				if (g_registered) return;
				g_registered = true;
				g_rank = rank = PlacementLocked();
				g_registeredDay = Today();
				LogLocked(Loc::F("$AG_Log_Registered", "Registered with the Adventurers Guild as a Rank {} adventurer.", Letter(rank)));
			}
			if (fee > 0) {
				RE::PlayerCharacter::GetSingleton()->RemoveItem(g_gold, fee, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				Hud(Loc::F("$AG_Hud_GoldRemoved", "{} gold removed.", fee));
			}
			SyncGlobals();
			CallQuestFn("CompleteRegistrationQuest");
			DropRegistrationNote();
			GuildCard::Sync(true);  // "Here's your guild card."
			PrismaToast::Show(Loc::T("$AG_Toast_Registration", "GUILD REGISTRATION"), Loc::F("$AG_Toast_RankAdventurer", "Rank {} Adventurer", Letter(rank)), std::format("tex/rank_{}.png", Letter(rank)),
				PrismaToast::Priority::kImportant, PrismaToast::Cue::kRegistered);
			Hud(rank > 0 ? Loc::F("$AG_Reg_Assessed", "Your experience has been assessed: you are registered as a Rank {} adventurer.", Letter(rank))
			             : Loc::T("$AG_Reg_RankE", "You are registered as a Rank E adventurer."));
			SendModEvent("AG_Registered", LetterStr(rank), static_cast<float>(rank));
			MissiveWatch::MakeBoardsDue("registration");  // every board refreshes when the player next walks up to it (1.5.0)
			SKSE::log::info("Guild: registered at rank {} (level {})", Letter(rank), RE::PlayerCharacter::GetSingleton()->GetLevel());
		}

		// The crime factions a bounty can be paid to: a jail and a chest for stolen goods, as the holds and Raven Rock
		// have (1.5.0; see the sync below). Read once.
		const std::vector<RE::TESFaction*>& PayableFactions()
		{
			static const std::vector<RE::TESFaction*> list = [] {
				std::vector<RE::TESFaction*> out;
				if (auto* dh = RE::TESDataHandler::GetSingleton())
					for (auto* f : dh->GetFormArray<RE::TESFaction>())
						if (f && f->TracksCrimes() && f->crimeData.factionJailMarker && f->crimeData.factionStolenContainer) out.push_back(f);
				SKSE::log::info("Guild: {} crime factions with a jail and a stolen-goods chest (bounties are read from these)", out.size());
				return out;
			}();
			return list;
		}

		// Those, and the Guild's own (2.0): a crime against a member is reported to the Guild (the hall plugin's
		// AGHall2GuildFaction: no jail, no guards), and costs Reputation and is paid at a counter as a hold's bounty is
		std::vector<RE::TESFaction*> CrimeFactions()
		{
			auto out = PayableFactions();
			if (g_hallFaction && g_hallFaction->TracksCrimes() && std::ranges::find(out, g_hallFaction) == out.end()) out.push_back(g_hallFaction);
			return out;
		}

		// Every payable bounty the player has now: (faction, gold), and the total
		std::vector<std::pair<RE::TESFaction*, int>> Bounties(int& a_total)
		{
			std::vector<std::pair<RE::TESFaction*, int>> out;
			a_total = 0;
			for (auto* f : CrimeFactions())
				if (const int g = f->GetCrimeGold(); g > 0) {
					out.emplace_back(f, g);
					a_total += g;
				}
			return out;
		}

		int BountyFee(int a_total) { return static_cast<int>(std::ceil(a_total * g_cfg.bountyFeePercent / 100.0)); }

		void DoPromote(bool a_trial);

		// The promotion trials (GuildHall::TrialsOn; 2.0): a promotion asked for anywhere but at
		// the trial's end goes to the trial instead. The next rank's trial starts (the clerk's line or SkyrimNet sends the
		// player to Willem), a trial under way is waited on, and one that Willem has passed (stage 50) is the promotion.
		// True when the trial took the request over; false when there is no trial for it (the old promotion follows).
		bool TrialInstead()
		{
			if (!GuildHall::TrialsOn()) return false;
			int next;
			{
				std::lock_guard l(g_lock);
				if (!ReadyLocked()) {
					SKSE::log::info("Guild: promotion requested but not eligible");
					return true;
				}
				next = g_rank + 1;
			}
			auto* q = GuildHall::TrialQuest(next);
			if (!q) return false;
			const auto stage = q->GetCurrentStageID();
			if (q->IsRunning() && stage == 50) {
				GuildHall::CallTrial(q, "Promoted");
				return true;
			}
			if (q->IsRunning() && stage >= 10 && stage < 50) return true;  // under way (no notice)
			GuildHall::CallTrial(q, "Begin");
			Hud(Loc::T("$AG_Trial_Begun", "See Willem, the Guild Master, to start your trial."));
			return true;
		}

		void DoPromote() { DoPromote(false); }

		// a_trial: the Guild Master has passed the player's trial (AG_Native.TrialPromote, the trial quest's last stage): no fee
		void DoPromote(bool a_trial)
		{
			if (!a_trial && TrialInstead()) return;
			const int fee = a_trial ? 0 : g_cfg.promotionFee;
			if (GoldCount() < fee) {   // the dialogue already checks; this guards other paths (DevBench, a mod calling in)
				Hud(Loc::F("$AG_Promo_FeeNeeded", "The Guild's promotion fee is {} gold.", fee));
				return;
			}
			int rank;
			{
				std::lock_guard l(g_lock);
				if (!ReadyLocked()) {
					SKSE::log::info("Guild: promotion requested but not eligible");
					return;
				}
				rank = ++g_rank;
				g_promotedDay = Today();
				LogLocked(Loc::F("$AG_Log_Promoted", "Promoted to Rank {}.", Letter(rank)));
			}
			if (fee > 0) {
				RE::PlayerCharacter::GetSingleton()->RemoveItem(g_gold, fee, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				Hud(Loc::F("$AG_Hud_GoldRemoved", "{} gold removed.", fee));
			}
			SyncGlobals();
			PrismaToast::Show(Loc::T("$AG_Toast_Promoted", "PROMOTED"), Loc::F("$AG_Toast_RankAdventurer", "Rank {} Adventurer", Letter(rank)), std::format("tex/rank_{}.png", Letter(rank)),
				PrismaToast::Priority::kImportant, PrismaToast::Cue::kPromoted);
			Hud(Loc::F("$AG_Promo_Done", "The Guild has promoted you to Rank {}.", Letter(rank)));
			GuildCard::Sync(true);  // "I've updated your guild card."
			SendModEvent("AG_RankChanged", LetterStr(rank), static_cast<float>(rank));
			MissiveWatch::MakeBoardsDue("promotion");
			SKSE::log::info("Guild: promoted to rank {}", Letter(rank));
			// the Guild Box tier this rank unlocks: its first box is the Guild's gift, free at the counter
			for (auto& o : Wares::Offers()) {
				if (o.hero || o.rank != rank) continue;
				{
					std::lock_guard l(g_lock);
					g_freeBoxes.insert(o.tier);
				}
				Hud(Loc::F("$AG_Hud_FreeBox", "Your rank opens the {}: the first one is the Guild's gift, waiting at the counter.", o.name));
				SKSE::log::info("Guild: a free {} owed (rank {} unlocks it)", o.id, Letter(rank));
			}
			if (rank == kRankCount - 1) StartGuildSecrets("promoted to rank S");
		}

		// ---- event sinks ----

		// Which of the plugin's own lines a form ID is: true with its local ID (0xA00...) when the ID is one of this
		// plugin's. Worked out from the ID alone; the plugin's base is asked for once it can be given.
		bool OwnLocal(RE::FormID a_id, std::uint32_t& a_local)
		{
			auto base = g_ownBase.load(std::memory_order_relaxed);
			if (!base) {
				auto* dh = RE::TESDataHandler::GetSingleton();
				base = dh ? dh->LookupFormID(0, kPlugin) : 0;
				if (!base) return false;
				g_ownMask = (base >> 24) == 0xFE ? 0xFFFu : 0xFFFFFFu;  // a light plugin's records have 12 bits, a full one's 24
				g_ownBase = base;
			}
			const auto mask = g_ownMask.load(std::memory_order_relaxed);
			if ((a_id & ~mask) != base) return false;
			a_local = a_id & mask;
			return true;
		}

		int GoldCount();  // below

		// What a line that is starting means to the Guild. First by its ID (exact: the line is one of ours and the json
		// names it). Failing that, and only for a line said to the player in conversation, by what it is: the topic it
		// belongs to (topics keep their editor IDs at run time) and its kind. Checked against every INFO of the released
		// plugin (2026-10-11): in AG_TopicRegisterPay, AG_TopicPromotePay and AG_TopicBusiness the lines that act are
		// exactly the ones flagged Goodbye (15 / 15 / 103; the 1 / 1 / 26 others are not); in AG_TopicReplace the 14
		// that act are not flagged, and are told from the other 5 by who speaks (a rep, at her counter) and by the
		// player having the fee. That second way is what still works if a line of ours is not where its ID says.
		// (2.0: "I have guild business." is her own line and a menu, acting on nothing; the counter is AG_TopicBusinessCounter's
		// "Of course.", a Goodbye, and "Could I see the party rankings?" AG_TopicRankings', also a Goodbye.)
		Role RoleOfLine(RE::FormID a_id, RE::TESObjectREFR* a_speaker)
		{
			std::uint32_t local = 0;
			const bool    own = OwnLocal(a_id, local);
			if (own)
				if (auto it = g_roleOfLocal.find(local); it != g_roleOfLocal.end()) return it->second;
			auto* mtm = RE::MenuTopicManager::GetSingleton();
			if (!mtm || !a_speaker) return Role::kNone;
			const bool toPlayer = mtm->speaker.get().get() == a_speaker;  // otherwise idle talk: not said to the player
			// A line with one of our IDs that the json does not name is one that does nothing (a greeting, "you can't
			// afford it"), unless the IDs have already proved wrong this session. A line with someone else's ID is looked
			// at even when it is not said to the player: if it turns out to be ours, the log has to say why nothing came of it.
			const bool suspect = !own || g_saidByTopic.load(std::memory_order_relaxed);
			if (!toPlayer && !suspect && !own) return Role::kNone;  // (a line of ours said outside a conversation is looked at: her stamp line)
			auto* info = RE::TESForm::LookupByID<RE::TESTopicInfo>(a_id);
			if (!info && mtm->currentTopicInfo && mtm->currentTopicInfo->GetFormID() == a_id) info = mtm->currentTopicInfo;
			auto*       topic = info ? info->parentTopic : nullptr;
			const char* name = topic ? topic->GetFormEditorID() : nullptr;
			// the Guild Hall's clerks (2.0): their "I have guild business." is the hall plugin's own topic, its lines
			// Goodbyes like ours, and their counter is the hall's (Adventurers::LiaisonCity gives GuildHall::kBranch)
			if (name && GuildHall::IsBusinessTopic(name))
				return toPlayer && info->data.flags.any(RE::TOPIC_INFO_DATA::TOPIC_INFO_FLAGS::kStartSceneOnEnd) ? Role::kBusiness : Role::kNone;
			// ... and their register, promote, card replacement and card hand-in topics (2.0, built by the NPC session as the
			// innkeepers' are): the same rules, by the topic's editor ID. Their lines are always said where the hall is.
			if (const auto clerk = name ? GuildHall::ClerkTopic(name) : std::string_view{}; !clerk.empty()) {
				if (!toPlayer) return Role::kNone;
				const bool bye = info->data.flags.any(RE::TOPIC_INFO_DATA::TOPIC_INFO_FLAGS::kStartSceneOnEnd);
				if (clerk == "RegisterPay") return bye ? Role::kRegister : Role::kNone;
				if (clerk == "PromotePay") return bye ? Role::kPromote : Role::kNone;
				if (clerk == "Replace") return !bye && GoldCount() >= g_cfg.cardFee ? Role::kReplace : Role::kNone;
				if (clerk == "CardHandIn") return Role::kCardHandIn;
				if (clerk == "StampRest") return Role::kStampHall;  // its lines' own conditions say a stamp is due (AGHallStampRestGlobal)
				return Role::kNone;
			}
			if (!name || std::strncmp(name, "AG_Topic", 8) != 0) return Role::kNone;
			const std::string_view edid(name);
			if (edid.starts_with("AG_TopicStampSaid")) {
				SKSE::log::info("Guild: {} says her stamp line ({}, {:08X})", a_speaker->GetDisplayFullName(), name, a_id);
				Counter::StampLineStarted();
				return Role::kNone;
			}
			// "I'd like to register...", while registration is the Guild Hall's alone: every line of the topic sends the player there
			if (edid == "AG_TopicRegister") return toPlayer && GuildHall::OnlyAtHall(GuildHall::Only::kRegistration) ? Role::kSentToHall : Role::kNone;
			const bool             goodbye = info->data.flags.any(RE::TOPIC_INFO_DATA::TOPIC_INFO_FLAGS::kStartSceneOnEnd);  // bit 0: Skyrim's "Goodbye"
			if (edid == "AG_TopicStampAsk") return toPlayer ? Role::kStamp : Role::kNone;  // the line's own conditions say she owes one
			if (edid == "AG_TopicCardHandIn") return toPlayer ? Role::kCardHandIn : Role::kNone;  // likewise: the player carries one
			if (edid == "AG_TopicRankings") return toPlayer && goodbye ? Role::kRankings : Role::kNone;  // the sheet opens as the menu closes
			const int              acting = edid == "AG_TopicRegisterPay" ? 0 : edid == "AG_TopicPromotePay" ? 1 : edid == "AG_TopicBusinessCounter" ? 2 : edid == "AG_TopicReplace" ? 3 : -1;
			if (acting < 0) return Role::kNone;
			Role        role = Role::kNone;
			std::string why;
			if (!toPlayer) {
				auto* with = mtm->speaker.get().get();
				why = std::format("it was not said in the player's conversation (which is with {})", with ? std::format("{:08X}", with->GetFormID()) : std::string("nobody"));
			} else if (acting < 3) {
				if (goodbye) role = acting == 0 ? Role::kRegister : acting == 1 ? Role::kPromote : Role::kBusiness;
				else why = "the line is not one that ends the conversation (in this topic those are the ones that act)";
			} else {
				const bool rep = Adventurers::IsLiaison(a_speaker->As<RE::Actor>());
				const int  gold = GoldCount();
				if (!goodbye && rep && gold >= g_cfg.cardFee) role = Role::kReplace;
				else why = goodbye ? "the line ends the conversation (in this topic those do not act)" : !rep ? "the speaker is not one of the Guild's representatives"
				                   : std::format("the player has {} gold and the card costs {}", gold, g_cfg.cardFee);
			}
			if (role == Role::kNone && suspect && !(g_saidNothing.fetch_or(1u << acting) & (1u << acting)))
				SKSE::log::warn("Guild: line {:08X} of {} was spoken by {:08X} and the Guild did nothing: {}. (Said once for this topic. The line's ID is {}.)", a_id, name,
					a_speaker->GetFormID(), why, own ? "one of ours that the plugin does not know" : "not one of ours");
			if (role != Role::kNone && !g_saidByTopic.exchange(true))
				SKSE::log::warn("Guild: line {:08X} of {} is not at one of this plugin's line IDs ({}) - recognised by its topic and kind instead. Something in this load order has moved the plugin's dialogue; the Guild works all the same.",
					a_id, name, own ? "an ID of ours the plugin does not know" : "not an ID of ours");
			return role;
		}

		// Retired adventurers (a guard or soldier who once held a guild rank, Adventurers::Of) join
		// AG_RetiredAdventurerFaction as they load, so world dialogue can pick them out with a plain
		// GetInFaction condition. The same NPC always gets the same answer, so this is idempotent.
		struct RetiredSink final : RE::BSTEventSink<RE::TESObjectLoadedEvent>
		{
			static RetiredSink* Get()
			{
				static RetiredSink s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_e, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
			{
				if (!a_e || !a_e->loaded) return RE::BSEventNotifyControl::kContinue;
				const Diag::Timed timed("marking an actor as it loaded (retired adventurers, wanderers, representatives)");
				auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_e->formID);
				if (!actor || actor->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
				if (g_retiredFaction && !actor->IsInFaction(g_retiredFaction) && Adventurers::Of(actor).kind == Adventurers::Kind::kRetired)
					actor->AddToFaction(g_retiredFaction, 0);
				// wandering adventurers, at their Guild rank: their greetings ask whether they outrank the player
				if (g_wandererFaction && !actor->IsInFaction(g_wandererFaction) && Adventurers::IsWanderer(actor)) {
					const auto info = Adventurers::Of(actor);
					if (info.kind == Adventurers::Kind::kMember) actor->AddToFaction(g_wandererFaction, static_cast<std::int8_t>(std::clamp(info.rank, 0, 5)));
				}
				// the nine Guild reps, for SkyrimNet actions' is_in_faction(currentActor, "AG_GuildLiaisonFaction"). Not the
				// Guild Hall's clerks (GuildHall.cpp says why); a save from before that rule has them in it: taken out again
				if (g_liaisonFaction && GuildHall::IsClerk(actor)) {
					if (actor->IsInFaction(g_liaisonFaction)) {
						actor->RemoveFromFaction(g_liaisonFaction);
						SKSE::log::info("Guild: {} taken out of the liaison faction (the hall's clerks keep their own lines)", actor->GetDisplayFullName());
					}
				} else if (g_liaisonFaction && !actor->IsInFaction(g_liaisonFaction) && Adventurers::IsLiaison(actor))
					actor->AddToFaction(g_liaisonFaction, 0);
				// hold stamps: a liaison (or a successor) and a stamp keeper carry a mark dialogue reads; kept in step from here on
				if (auto* base = actor->GetActorBase(); base && (Adventurers::IsLiaisonBase(base->GetFormID()) || !Adventurers::StampKeeperCity(actor).empty())) {
					{
						std::lock_guard l(g_stampActorsLock);
						const auto h = actor->GetHandle();
						if (std::find(g_stampActors.begin(), g_stampActors.end(), h) == g_stampActors.end()) g_stampActors.push_back(h);
					}
					SKSE::GetTaskInterface()->AddTask(SyncStampMarks);
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
		class Sinks :
			public RE::BSTEventSink<RE::TESTopicInfoEvent>,
			public RE::BSTEventSink<RE::LevelIncrease::Event>
		{
		public:
			static Sinks* Get()
			{
				static Sinks s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_e, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
			{
				// Act once, when the innkeeper starts the line (verified in VR).
				if (!a_e || a_e->type != RE::TESTopicInfoEvent::TopicInfoEventType::kTopicBegin) return RE::BSEventNotifyControl::kContinue;
				const auto id = a_e->topicInfoFormID;
				if (!id) return RE::BSEventNotifyControl::kContinue;
				const Diag::Timed timed("looking at a line someone started to speak");
				// every line anyone says comes through here (some 25 a second in a busy inn): all but ours stop at this test
				const Role role = RoleOfLine(id, a_e->speakerRef.get());
				if (role == Role::kNone) return RE::BSEventNotifyControl::kContinue;
				if (role == Role::kStamp) {
					// "There. Markarth's ram.": whoever inherited the inn puts the old liaison's stamp on the card
					const auto hold = Adventurers::StampKeeperCity(a_e->speakerRef.get());
					SKSE::GetTaskInterface()->AddTask([hold] {
						if (!hold.empty()) GuildCard::CollectHoldStamp(hold);
						SyncStampMarks();
					});
					return RE::BSEventNotifyControl::kContinue;
				}
				if (role == Role::kStampHall) {
					// the hall clerk's "Of course.": the stamps of holds with no one left to stamp the card
					SKSE::GetTaskInterface()->AddTask([] {
						GuildCard::StampAtHall();
						SyncStampMarks();
					});
					return RE::BSEventNotifyControl::kContinue;
				}
				if (role == Role::kSentToHall) {
					// the line names no place: the registration quest starts, as at a board, and marks the hall on the map
					SKSE::GetTaskInterface()->AddTask([] {
						if (Registered()) return;
						CallQuestFn("StartRegistrationQuestFor", true);
						SKSE::log::info("Guild: an innkeeper sent the player to the Guild Hall, registration quest started");
					});
					return RE::BSEventNotifyControl::kContinue;
				}
				if (role == Role::kCardHandIn) {
					// other adventurers' guild cards, handed in at this counter
					if (!a_e->speakerRef) return RE::BSEventNotifyControl::kContinue;
					const auto who = a_e->speakerRef->GetHandle();
					SKSE::GetTaskInterface()->AddTask([who] {
						auto  ref = who.get();
						if (auto* actor = ref ? ref->As<RE::Actor>() : nullptr) MemberCards::HandIn(actor);
					});
					return RE::BSEventNotifyControl::kContinue;
				}
				const std::string city = Adventurers::LiaisonCity(a_e->speakerRef.get());
				if (role == Role::kRegister) {
					SKSE::GetTaskInterface()->AddTask([city] {
						const bool was = Registered();
						DoRegister();
						if (!was && Registered()) GuildCard::Stamp(city);
					});
				} else if (role == Role::kPromote) {
					SKSE::GetTaskInterface()->AddTask([] { DoPromote(); });
				} else if (role == Role::kReplace) {
					// "Here, a fresh one.": the player's own line named the fee, so it is paid without asking again
					SKSE::GetTaskInterface()->AddTask([city] {
						if (auto msg = GuildCard::Replace(city); !msg.empty()) RE::SendHUDMessage::ShowHUDMessage(msg.c_str());
					});
				} else if (role == Role::kBusiness) {
					// the line is a Goodbye: the counter opens as the menu closes, labelled with this branch
					Counter::OpenAfterDialogue(city, a_e->speakerRef.get());
				} else if (role == Role::kRankings) {
					// "Could I see the party rankings?" (2.0, an inn without the Guild Hall): the leader board's sheet, as the menu closes
					LeaderBoard::OpenAfterDialogue();
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::LevelIncrease::Event*, RE::BSTEventSource<RE::LevelIncrease::Event>*) override
			{
				SKSE::GetTaskInterface()->AddTask(SyncGlobals);
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// ---- co-save ----
		void OnSave(SKSE::SerializationInterface* a)
		{
			nlohmann::json j;
			{
				std::lock_guard l(g_lock);
				j["v"] = 2;
				j["registered"] = g_registered;
				j["rank"] = g_rank;
				j["merit"] = g_merit;
				j["reputation"] = g_reputation;
				j["repScale"] = g_repScale.load();
				j["workAbove"] = g_workAbove.load();
				j["repCarry"] = g_repCarry;
				j["regMissive"] = g_regMissiveGiven;
				j["registeredDay"] = g_registeredDay;
				j["promotedDay"] = g_promotedDay;
				j["missives"] = g_missives;
				j["goldEarned"] = g_goldEarned;
				j["kills"] = g_kills;
				j["bigKills"] = g_bigKills;
				j["trophiesSold"] = g_trophiesSold;
				j["appraisal"] = g_appraisal.load();
				j["training"] = g_training;
				j["perkPoints"] = g_perkPoints;
				j["wares"] = Wares::Saved();
				if (g_augment >= 0) j["augment"] = { { "index", g_augment }, { "until", g_augmentUntil } };
				j["dormant"] = g_dormant.load();
				j["cardIssued"] = GuildCard::Issued();
				j["cardSeal"] = GuildCard::Seal();
				j["cardStamps"] = GuildCard::HoldStamps();
				j["cardIssuedAt"] = GuildCard::IssuedAt();
				j["cardStampsEver"] = GuildCard::EverStampedList();
				j["hero"] = g_hero.load();
				j["heroYear"] = g_heroYear.load();
				j["heroBoxTaken"] = g_heroBoxTaken.load();
				j["freeBoxes"] = g_freeBoxes;
				j["bounties"] = g_bountySeen;
				j["bountyKnown"] = g_bountyKnown;
				j["bountyCarry"] = g_bountyCarry;
				j["counterMask"] = ControlsGuard::Masked();  // the engine saves the control flags (ControlsGuard.h)
				auto& reports = j["reports"] = nlohmann::json::array();
				for (auto& r : g_reports) reports.push_back({ { "kind", r.kind }, { "title", r.title }, { "detail", r.detail }, { "gold", r.gold }, { "merit", r.merit }, { "rep", r.rep }, { "key", r.key } });
				auto& history = j["history"] = nlohmann::json::array();
				for (auto& h : g_history) history.push_back({ { "day", h.day }, { "text", h.text } });
			}
			j["recruited"] = Adventurers::Save();
			j["heldS"] = Adventurers::SaveHeldS();
			j["namedRanks"] = Adventurers::SaveNamedRanks();
			j["sLevel"] = GetSLevel();
			j["dungeons"] = Dungeons::Save();
			j["boards"] = MissiveWatch::Save();
			j["notices"] = NoticeWatch::Save();
			j["petitions"] = PetitionWatch::Save();
			j["memberCards"] = MemberCards::Save();
			j["recruitedDays"] = Adventurers::SaveRecruitedDays();
			j["parties"] = Party::Save();
			j["leaderBoard"] = LeaderBoard::Save();
			j["recruits"] = Recruit::Save();
			j["bioSeeds"] = BioSeeds::Save();   // the recruits' and crews' seeds
			j["challenge"] = Challenge::Save();   // the challenge under way (null with none)
			j["rescue"] = Rescue::Save();
			j["namedParties"] = NamedParties::Save();
			j["bands"] = Visitors::SaveBands();   // the random parties' names and leaders
			j["doomed"] = Visitors::SaveDoomed();  // what is being taken away: its actors deleted at the next load
			j["hallOutfits"] = GuildHall::SaveFolkOutfits();  // the hall folk dressed for their outfits' last change
			const auto s = GameText::Dump(j);
			a->WriteRecord(kRec, 2, s.data(), static_cast<std::uint32_t>(s.size()));
			Hall::Save(a);  // the Guild Hall's outside: what it placed and hid (its own record, only with the hall installed)
		}

		void Reset()
		{
			std::lock_guard l(g_lock);
			g_registered = false;
			g_rank = -1;
			g_merit = g_reputation = 0;
			g_repCarry = 0.0f;
			g_regMissiveGiven = false;
			GuildCard::SetIssued(false);
			GuildCard::SetSeal({});
			GuildCard::SetHoldStamps({});
			g_hero = false;
			g_heroYear = 0;
			g_heroBoxTaken = false;
			g_freeBoxes.clear();
			g_bountySeen.clear();
			g_bountyKnown = false;
			g_bountyCarry = 0.0;
			g_bountyActive = false;
			g_lastReady = false;
			g_registeredDay = -1.0f;
			g_promotedDay = -1.0f;
			g_missives.fill(0);
			g_goldEarned = 0;
			g_kills = g_bigKills = g_trophiesSold = 0;
			g_reports.clear();
			g_history.clear();
			g_appraisal = 0;
			g_training.fill(0);
			g_perkPoints = 0;
			Wares::Restore(nlohmann::json::object());
			g_augment = -1;
			g_augmentUntil = 0.0f;
			g_dormant = false;
		}

		void OnLoad(SKSE::SerializationInterface* a)
		{
			Reset();
			Hall::Revert();
			Adventurers::Revert();
			Dungeons::Revert();
			MissiveWatch::Revert();
			NoticeWatch::Revert();
			PetitionWatch::Revert();
			MemberCards::Revert();
			Party::Revert();
			LeaderBoard::Revert();
			Recruit::Revert();
			BioSeeds::Revert();
			Challenge::Revert();
			Rescue::Revert();
			NamedParties::Revert();
			Visitors::RevertBands();
			Visitors::RevertDoomed();
			GuildHall::RevertFolkOutfits();
			SetSLevel(DefaultSLevel());  // a save this mod has never been in: as a new game
			g_repScale = kRepScaleDefault;
			g_workAbove = WorkAboveIni();
			g_oldRankLevels = false;
			g_saveData = SaveData::kNone;
			std::uint32_t type, ver, len;
			while (a->GetNextRecordInfo(type, ver, len)) {
				if (type != kRec) {
					Hall::Load(a, type, ver);  // the Guild Hall's record, when this save has one
					continue;
				}
				std::string s(len, '\0');
				const auto got = a->ReadRecordData(s.data(), len);
				g_saveData = SaveData::kBroken;  // until every part of it has been read
				if (got != len) {
					SKSE::log::error("Guild: co-save record cut short ({} of {} bytes read); this session takes no posted job down", got, len);
					continue;
				}
				try {
					auto j = nlohmann::json::parse(s);
					{
						std::lock_guard l(g_lock);
						g_registered = j.value("registered", false);
						g_rank = g_registered ? std::clamp(j.value("rank", 0), 0, kRankCount - 1) : -1;
						g_merit = j.value("merit", 0);
						g_reputation = j.value("reputation", 0);
						g_repScale = std::clamp(j.value("repScale", kRepScaleDefault), kRepScaleMin, kRepScaleMax);  // absent before 1.6.3: 100
						g_workAbove = j.value("workAbove", g_workAbove.load());  // absent before 1.6.3: the ini's
						g_repCarry = j.value("repCarry", 0.0f);
						g_regMissiveGiven = j.value("regMissive", false);
						g_registeredDay = j.value("registeredDay", -1.0f);
						g_promotedDay = j.value("promotedDay", -1.0f);
						if (j.contains("missives")) {
							auto v = j.at("missives").get<std::vector<int>>();
							for (std::size_t i = 0; i < g_missives.size() && i < v.size(); ++i) g_missives[i] = v[i];
						}
						g_goldEarned = j.value("goldEarned", 0);
						g_kills = j.value("kills", 0);
						g_bigKills = j.value("bigKills", 0);
						g_trophiesSold = j.value("trophiesSold", 0);
						g_appraisal = std::clamp(j.value("appraisal", 0), 0, 3);
						g_dormant = j.value("dormant", false);
						GuildCard::SetIssued(j.value("cardIssued", false));
						GuildCard::SetSeal(j.value("cardSeal", std::string()));
						GuildCard::SetHoldStamps(j.value("cardStamps", std::vector<std::string>{}));
						GuildCard::SetIssuedAt(j.value("cardIssuedAt", std::string()));
						// a save from before this was kept: what is on the card now has been stamped before
						GuildCard::SetEverStamped(j.value("cardStampsEver", j.value("cardStamps", std::vector<std::string>{})));
						g_hero = j.value("hero", false);
						g_heroYear = j.value("heroYear", 0);
						g_heroBoxTaken = j.value("heroBoxTaken", false);
						g_freeBoxes = j.value("freeBoxes", std::set<int>{});
						g_bountySeen = j.value("bounties", std::map<std::string, int>{});
						g_bountyKnown = j.value("bountyKnown", false);
						g_bountyCarry = j.value("bountyCarry", 0.0);
						ControlsGuard::Saved(j.value("counterMask", false));
						if (j.contains("augment")) {
							g_augment = j.at("augment").value("index", -1);
							g_augmentUntil = j.at("augment").value("until", 0.0f);
						}
						if (j.contains("training")) {
							auto v = j.at("training").get<std::vector<int>>();
							for (std::size_t i = 0; i < g_training.size() && i < v.size(); ++i) g_training[i] = std::max(0, v[i]);
						}
						g_perkPoints = std::max(0, j.value("perkPoints", 0));
						Wares::Restore(j.value("wares", nlohmann::json::object()));
						for (auto& r : j.value("reports", nlohmann::json::array())) {
							g_reports.push_back({ r.value("kind", ""), r.value("title", ""), r.value("detail", ""), r.value("gold", 0), r.value("merit", 0), r.value("rep", r.value("merit", 0)), r.value("key", "") });
						}
						for (auto& h : j.value("history", nlohmann::json::array())) {
							g_history.push_back({ h.value("day", 0.0f), h.value("text", "") });
						}
						// saves registered before registeredDay existed: recover it from the registration record
						if (g_registered && g_registeredDay < 0.0f) {
							for (auto& h : g_history) {
								if (h.text.starts_with("Registered with the Adventurers Guild")) g_registeredDay = h.day;
							}
						}
					}
					if (j.contains("recruited")) Adventurers::Load(j.at("recruited"));
					if (j.contains("heldS")) Adventurers::LoadHeldS(j.at("heldS"));
					if (j.contains("namedRanks")) Adventurers::LoadNamedRanks(j.at("namedRanks"));
					// a save from before 1.4.0 keeps the levels it always had; the MCM (which holds the setting) agrees
					SetSLevel(j.value("sLevel", kSLevelBefore140));
					g_oldRankLevels = !j.contains("sLevel");
					Dungeons::Load(j.value("dungeons", nlohmann::json::object()));
					MissiveWatch::Load(j.value("boards", nlohmann::json::object()));
					NoticeWatch::Load(j.value("notices", nlohmann::json::object()));  // absent before 2.0: each counts from this load
					PetitionWatch::Load(j.value("petitions", nlohmann::json::object()));  // townsfolk requests (with SkyrimNet)
					MemberCards::Load(j.value("memberCards", nlohmann::json::object()));
					Adventurers::LoadRecruitedDays(j.value("recruitedDays", nlohmann::json::object()));  // after "recruited", which clears them
					Party::Load(j.value("parties", nlohmann::json::array()));
					LeaderBoard::Load(j.value("leaderBoard", nlohmann::json::object()));
					Recruit::Load(j.value("recruits", nlohmann::json::object()));  // absent before 2.0's recruiting: none
					BioSeeds::Load(j.value("bioSeeds", nlohmann::json::object()));  // absent before the bio seeds: each drawn as first met
					Challenge::Load(j.value("challenge", nlohmann::json()));      // absent or null: no challenge under way
					Rescue::Load(j.value("rescue", nlohmann::json::object()));
					NamedParties::Load(j.value("namedParties", nlohmann::json::object()));  // absent before the named parties: none placed yet
					Visitors::LoadBands(j.value("bands", nlohmann::json()));   // absent before 2026-12-02: none (each party's name forgotten, as before)
					Visitors::LoadDoomed(j.value("doomed", nlohmann::json()));  // absent before 2026-12-05: none
					GuildHall::LoadFolkOutfits(j.value("hallOutfits", nlohmann::json()));  // absent before 2026-12-24: none dressed
					g_saveData = SaveData::kClean;
				} catch (const std::exception& e) {
					SKSE::log::error("Guild: co-save parse error: {}; this session takes no posted job down", e.what());
				}
			}
			QuestBoard::SetGateOffset(g_workAbove ? 1 : 0);
			SKSE::log::info("Guild: co-save loaded ({})", Dump());
			if (const auto [changed, lost] = Adventurers::TakeKeyStats(); changed || lost)
				SKSE::log::info("Guild: saved keys - {} corrected (written by a build before 1.1.0), {} no longer found (their mod is not loaded)", changed, lost);
			else
				SKSE::log::info("Guild: saved keys - all as written");
		}

		void OnRevert(SKSE::SerializationInterface*)
		{
			Reset();
			Hall::Revert();
			Adventurers::Revert();
			Dungeons::Revert();
			MissiveWatch::Revert();
			NoticeWatch::Revert();
			PetitionWatch::Revert();
			MemberCards::Revert();
			Party::Revert();
			LeaderBoard::Revert();
			Recruit::Revert();
			BioSeeds::Revert();
			Challenge::Revert();
			Rescue::Revert();
			NamedParties::Revert();
			Visitors::RevertBands();
			Visitors::RevertDoomed();
			GuildHall::RevertFolkOutfits();
			SetSLevel(DefaultSLevel());
			g_repScale = kRepScaleDefault;
			g_workAbove = WorkAboveIni();
			QuestBoard::SetGateOffset(g_workAbove ? 1 : 0);
			g_oldRankLevels = false;
			g_saveData = SaveData::kNone;
		}

		template <class T>
		T* Own(RE::FormID a_local)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto* f = dh ? dh->LookupForm<T>(a_local, kPlugin) : nullptr;
			if (!f) SKSE::log::error("Guild: {} 0x{:03X} not found in {} - is the plugin enabled?", typeid(T).name(), a_local, kPlugin);
			return f;
		}
	}

	void LoadConfig()
	{
		Config c;
		try {
			std::ifstream f("Data/SKSE/Plugins/AdventurersGuild/guild.json");
			if (f) {
				auto j = nlohmann::json::parse(f, nullptr, true, true);
				c.fee = std::max(0, j.value("registrationFee", c.fee));
				c.promotionFee = std::max(0, j.value("promotionFee", c.promotionFee));
				c.cardFee = std::max(0, j.value("cardReplacementFee", c.cardFee));
				c.stampDungeons = std::max(1, j.value("stampDungeons", c.stampDungeons));
				c.memberCardRep = std::max(0, j.value("memberCardReputation", c.memberCardRep));
				c.memberCardDays = std::max(0.0f, j.value("memberCardReplaceDays", c.memberCardDays));
				if (j.contains("conduct")) {
					c.repPerBountyGold = std::max(0.0f, j.at("conduct").value("repPerBountyGold", c.repPerBountyGold));
					c.bountyFeePercent = std::clamp(j.at("conduct").value("bountyFeePercent", c.bountyFeePercent), 0, 100);
					c.abandonShare = std::clamp(j.at("conduct").value("abandonShare", c.abandonShare), 0.0f, 1.0f);
				}
				if (j.contains("promotion")) {
					auto& p = j.at("promotion");
					auto fill = [&](const char* k, std::array<int, kRankCount>& out) {
						if (!p.contains(k)) return;
						auto v = p.at(k).get<std::vector<int>>();
						for (std::size_t i = 0; i < out.size() && i < v.size(); ++i) out[i] = v[i];
					};
					fill("reputation", c.reputation);
				}
				const auto cap = j.value("registrationCap", std::string("C"));
				if (const int r = FromLetter(cap.empty() ? '?' : cap[0]); r >= 0) c.cap = r;
				auto byRank = [&](const char* a_key, std::array<int, kRankCount>& a_out) {
					if (!j.contains(a_key)) return;
					for (auto& [k, v] : j.at(a_key).items()) {
						if (const int r = FromLetter(k.empty() ? '?' : k[0]); r >= 0) a_out[r] = v.get<int>();
					}
				};
				byRank("missiveMerit", c.missiveMerit);
				byRank("missiveRep", c.missiveRep);
				byRank("dungeonMerit", c.dungeonMerit);
				Dungeons::SetNotDungeons(j.value("notDungeons", std::vector<std::string>{ "Skyrim.esm|0x108A5A", "Skyrim.esm|0x0C342D" }));
				Dungeons::SetPointsOfInterest(j.value("pointsOfInterest", nlohmann::json::object()));
				byRank("dungeonRep", c.dungeonRep);
				if (j.contains("kills")) {
					auto& k = j.at("kills");
					if (k.contains("reputation")) {
						for (auto& [key, v] : k.at("reputation").items()) {
							if (const int r = FromLetter(key.empty() ? '?' : key[0]); r >= 0) c.kills.rep[r] = std::max(0.0f, v.get<float>());
						}
					}
					c.kills.bossMultiplier = std::max(0.0f, k.value("bossMultiplier", c.kills.bossMultiplier));
					c.kills.largeMultiplier = std::max(0.0f, k.value("largeMultiplier", c.kills.largeMultiplier));
					c.kills.extraLargeMultiplier = std::max(0.0f, k.value("extraLargeMultiplier", c.kills.extraLargeMultiplier));
					c.kills.followerShare = std::clamp(k.value("followerShare", c.kills.followerShare), 0.0f, 1.0f);
					c.kills.assistShare = std::clamp(k.value("assistShare", c.kills.assistShare), 0.0f, 1.0f);
					c.kills.assistSeconds = std::max(0.0f, k.value("assistSeconds", c.kills.assistSeconds));
				}
				byRank("dungeonGold", c.dungeonGold);
				byRank("intelMerit", c.intelMerit);
			} else {
				SKSE::log::warn("Guild: guild.json missing - using defaults");
			}
		} catch (const std::exception& e) {
			SKSE::log::error("Guild: guild.json error: {} - using defaults", e.what());
			c = {};
		}
		{
			std::lock_guard l(g_lock);
			g_cfg = c;
		}
		auto join = [](const std::array<int, kRankCount>& a) {
			std::string s;
			for (auto v : a) s += (s.empty() ? "" : ",") + std::to_string(v);
			return s;
		};
		SKSE::log::info("Guild: fee {}, cap {}, promotion rep [{}]", c.fee, Letter(c.cap), join(c.reputation));
		if (RE::PlayerCharacter::GetSingleton()) SyncGlobals();
	}

	void Register()
	{
		g_gRank = Own<RE::TESGlobal>(0x800);
		g_gRegistered = Own<RE::TESGlobal>(0x801);
		g_gReady = Own<RE::TESGlobal>(0x802);
		g_gRegFee = Own<RE::TESGlobal>(0x814);
		g_gPromoFee = Own<RE::TESGlobal>(0x815);
		g_gCardFee = Own<RE::TESGlobal>(0x81D);
		g_replaceTopic = Own<RE::TESTopic>(0x81C);
		g_gRecentPromo = Own<RE::TESGlobal>(0x8C5);
		g_retiredFaction = Own<RE::TESFaction>(0x8C4);
		g_liaisonFaction = Own<RE::TESFaction>(0x8C6);
		// the Guild Hall's own plugin (its records keep their IDs between builds)
		if (auto* dh = RE::TESDataHandler::GetSingleton()) {
			if (auto* f = dh->LookupForm<RE::TESFaction>(0x995, "AdventurersGuild - Guild Hall.esp"))
				g_hallFaction = f;
			SKSE::log::info("Guild: the Guild Hall's guild faction {}", g_hallFaction ? "found" : "not loaded (no Guild Hall plugin)");
		}
		g_stampEarnedFaction = Own<RE::TESFaction>(0xCEA);
		g_stampDueFaction = Own<RE::TESFaction>(0xCEB);
		g_stampPerk = Own<RE::BGSPerk>(0xCF5);
		g_gStampDiscount = Own<RE::TESGlobal>(0xCF4);
		g_gStampWanted = Own<RE::TESGlobal>(0xCF6);
		g_wandererFaction = Own<RE::TESFaction>(0xC80);
		g_rankFaction = Own<RE::TESFaction>(0xC91);
		g_promotedFaction = Own<RE::TESFaction>(0xC92);
		g_gReports = Own<RE::TESGlobal>(0x8C7);
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESObjectLoadedEvent>(RetiredSink::Get());
		int lines = 0, found = 0;
		try {
			std::ifstream df("Data/SKSE/Plugins/AdventurersGuild/dialogue.resolved.json");
			auto dj = nlohmann::json::parse(df, nullptr, true, true);
			g_roleOfLocal.clear();
			auto* dh = RE::TESDataHandler::GetSingleton();
			auto  load = [&](const char* a_role, Role a_is) {
				for (auto& hex : dj.at("roles").value(a_role, nlohmann::json::array())) {
					const auto local = static_cast<std::uint32_t>(std::stoul(hex.get<std::string>(), nullptr, 16));
					g_roleOfLocal[local] = a_is;
					g_lineLocals.push_back(local);
					++lines;
					// only to say so in the log: nothing is kept from this, and nothing depends on it
					if (dh && dh->LookupForm<RE::TESTopicInfo>(local, kPlugin)) ++found;
				}
			};
			load("register", Role::kRegister);
			load("promote", Role::kPromote);
			load("business", Role::kBusiness);
			load("replace", Role::kReplace);
			load("stamp", Role::kStamp);
			load("cardhandin", Role::kCardHandIn);
			load("rankings", Role::kRankings);
		} catch (const std::exception& e) {
			SKSE::log::error("Guild: dialogue.resolved.json error: {} - guild dialogue will do nothing", e.what());
		}
		g_regQuest = Own<RE::TESQuest>(0x810);
		g_regMissive = Own<RE::TESObjectBOOK>(0x811);
		g_regMissiveHall = Own<RE::TESObjectBOOK>(0xFD4);
		g_gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0x0000000F);
		// CommonLib's GetGoldAmount() finds gold through the game's default object Gold, which a plugin overriding the
		// Default Object Manager can leave empty: it then reads through a null pointer (a counter crash on Nexus, 1.5.0).
		// The mod counts Gold001 itself (Gold()); this only says in the log when that default object is missing.
#ifdef GetObject
#	undef GetObject  // windows.h renames it GetObjectW
#endif
		if (auto* dom = RE::BGSDefaultObjectManager::GetSingleton()) {
			auto** slot = dom->GetObject(RE::DefaultObjectID::kGold);
			auto*  def = slot ? *slot : nullptr;
			if (!def) SKSE::log::warn("Guild: the game's default object Gold is empty (a plugin overriding the Default Object Manager?) - the Guild counts Gold001 itself");
			else if (def->GetFormID() != 0x0000000F) SKSE::log::info("Guild: the game's default object Gold is {:08X}, not Gold001 - the Guild counts Gold001", def->GetFormID());
		}
		for (int t = 0; t < 3; ++t) g_appraisalPerks[t] = Own<RE::BGSPerk>(0x820 + t);
		// Training steps: 0x840 + stat*0x20 + (step-1), as many as the ESP carries (stops at the first gap).
		auto* dh = RE::TESDataHandler::GetSingleton();
		for (int st = 0; st < 3; ++st) {
			g_trainSpells[st].clear();
			for (int n = 0; n < 32; ++n) {
				auto* sp = dh->LookupForm<RE::SpellItem>(0x840 + st * 0x20 + n, kPlugin);
				if (!sp) break;
				g_trainSpells[st].push_back(sp);
			}
		}
		g_heroAbility = Own<RE::SpellItem>(0xCDD);
		g_augmentSpells.clear();
		for (int n = 0; n < 8; ++n) {
			auto* sp = dh->LookupForm<RE::SpellItem>(0xCC0 + n, kPlugin);
			if (!sp) break;
			g_augmentSpells.push_back(sp);
		}

		auto* s = Sinks::Get();
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESTopicInfoEvent>(s);
		if (auto* src = RE::LevelIncrease::GetEventSource()) src->AddEventSink(s);
		SKSE::log::info("Guild: {} dialogue lines act for the Guild; they are recognised as they are spoken. Sinks registered", lines);
		// For testing the second way of recognising a line: [Debug] ForgetLineIDs = 1 empties the table of line IDs, so
		// every line has to be recognised by its topic and kind, as on an install where the IDs are of no use.
		{
			CSimpleIniA ini;
			ini.SetUnicode();
			if (ini.LoadFile("Data/SKSE/Plugins/AdventurersGuild.ini") >= 0 && ini.GetBoolValue("Debug", "ForgetLineIDs", false)) {
				g_roleOfLocal.clear();
				SKSE::log::warn("Guild: [Debug] ForgetLineIDs is on - no line is known by its ID; each is recognised by its topic and kind (a test setting)");
			}
		}
		g_foundAtStart = found;
		if (found < lines) {
			// The 1.4.1 failure, seen for what it is. What the game does hold for our topics goes in the log, so the next
			// such report says how: no lines yet (they come later), or lines under other IDs (something renumbered them).
			SKSE::log::warn("Guild: the game gave back {} of those {} lines by their IDs at start-up. 1.4.1 and earlier did nothing for a line it could not find here; from 1.4.2 this no longer matters. For the record:", found, lines);
			for (const RE::FormID t : { RE::FormID{ 0x816 }, RE::FormID{ 0x818 }, RE::FormID{ 0x80D }, RE::FormID{ 0x81C } }) {
				auto* dh = RE::TESDataHandler::GetSingleton();
				auto* topic = dh ? dh->LookupForm<RE::TESTopic>(t, kPlugin) : nullptr;
				if (!topic) {
					SKSE::log::warn("Guild:   topic 0x{:03X}: not found either", t);
					continue;
				}
				std::string ids;
				for (std::uint32_t i = 0; i < topic->numTopicInfos && i < 6 && topic->topicInfos; ++i)
					if (auto* x = topic->topicInfos[i]) ids += std::format(" {:08X}", x->GetFormID());
				SKSE::log::warn("Guild:   topic 0x{:03X} {} ({:08X}): {} lines in the game{}{}", t, topic->GetFormEditorID() ? topic->GetFormEditorID() : "", topic->GetFormID(),
					topic->numTopicInfos, ids.empty() ? "" : ", the first:", ids);
			}
		}
	}

	void SetupSerialization()
	{
		auto* s = SKSE::GetSerializationInterface();
		s->SetUniqueID(kUID);
		s->SetSaveCallback(OnSave);
		s->SetLoadCallback(OnLoad);
		s->SetRevertCallback(OnRevert);
	}

	void RevertState() { OnRevert(nullptr); }

	void OnGameLoaded()
	{
		// Quiet re-sync: a player who was already eligible when they saved is not "newly" ready. Announcing here
		// fired during the loading screen, where the notice can't be seen. Only a change during play announces.
		{
			std::lock_guard l(g_lock);
			g_lastReady = ReadyLocked();
		}
		SyncGlobals();
		ApplyAbilities();
		GuildCard::SyncAllStampsGlobal();
		StartGuildSecrets("game loaded");
		if (Registered()) DropRegistrationNote();  // a game registered with a 1.5.0 beta still carries it
		// Once: the count of lines found by their IDs, taken again now that a game is loaded. Said only when it differs
		// from start-up - which would mean the answer depends on when it is asked (a timing fault, not a renumbering).
		static std::atomic<bool> counted{ false };
		if (!counted.exchange(true) && g_foundAtStart >= 0) {
			auto* dh = RE::TESDataHandler::GetSingleton();
			int   now = 0;
			for (const auto local : g_lineLocals)
				if (dh && dh->LookupForm<RE::TESTopicInfo>(local, kPlugin)) ++now;
			if (now != g_foundAtStart)
				SKSE::log::warn("Guild: {} of {} dialogue lines are found by their IDs now that a game is loaded; at start-up it was {}. The answer depends on when it is asked.", now,
					g_lineLocals.size(), g_foundAtStart);
		}
	}

	SaveData SaveState() { return g_saveData.load(); }
	bool Registered() { std::lock_guard l(g_lock); return g_registered; }
	int  Rank() { std::lock_guard l(g_lock); return g_registered ? g_rank : -1; }
	int  WorkRank()
	{
		std::lock_guard l(g_lock);
		return g_registered ? std::min(g_rank + (g_workAbove ? 1 : 0), kRankCount - 1) : -1;
	}
	int  Merit() { std::lock_guard l(g_lock); return g_merit; }
	int  Reputation() { std::lock_guard l(g_lock); return g_reputation; }
	bool PromotionReady() { std::lock_guard l(g_lock); return ReadyLocked(); }

	namespace
	{
		// Credits both currencies under one lock; false when not registered. Reputation keeps its
		// fraction in g_repCarry so half-credit kills add up exactly.
		bool Credit(int a_merit, float a_rep, int& a_repWhole)
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return false;  // the Guild only credits members
			g_merit += std::max(0, a_merit);
			g_repCarry += std::max(0.0f, a_rep);
			a_repWhole = static_cast<int>(g_repCarry);
			g_repCarry -= static_cast<float>(a_repWhole);
			g_reputation += a_repWhole;
			return true;
		}
	}

	// Reputation taken away (conduct). A rank is never lost; Reputation does not go below zero. a_notice false: the
	// caller shows the loss itself (a Guild Ware's strongbox has it on its card).
	void LoseReputation(int a_amount, const std::string& a_why, bool a_notice = true)
	{
		if (a_amount <= 0) return;
		int lost;
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return;
			lost = std::min(a_amount, g_reputation);
			if (lost <= 0) return;  // nothing left to lose: no ledger line, no notice
			g_reputation -= lost;
			LogLocked(Loc::F("$AG_Log_RepLost", "Lost {} Reputation: {}.", lost, a_why));
		}
		SKSE::log::info("Guild: -{} reputation ({})", lost, a_why);
		if (lost > 0) {
			if (a_notice)
				PrismaToast::Show(Loc::T("$AG_Toast_RepLost", "REPUTATION LOST"), Loc::F("$AG_Toast_RepLostSub", "-{} Reputation · {}", lost, a_why), {},
					PrismaToast::Priority::kImportant, PrismaToast::Cue::kReputationLost);
			Hud(Loc::F("$AG_Hud_RepLost", "-{} Guild Reputation ({})", lost, a_why));
		}
		SyncGlobals();
		Counter::Refresh();
	}

	// The player's bounties, read every few seconds (the tick Party runs). A rise in a hold costs Reputation; any
	// bounty at all puts promotion on hold until it is paid or served. Only what a hold knows about counts.
	// Wandering adventurers near the player, kept in their faction at their Guild rank. The load event (RetiredSink)
	// does this too, but it does not reach every actor: one spawned by an encounter script was seen without it.
	void SyncWanderers()
	{
		auto* pl = RE::ProcessLists::GetSingleton();
		if (!g_wandererFaction || !pl || Dormant()) return;
		for (auto& h : pl->highActorHandles) {
			auto* actor = h.get().get();
			if (!actor || actor->IsPlayerRef() || actor->IsDead()) continue;
			const bool wanderer = Adventurers::IsWanderer(actor), named = !wanderer && g_rankFaction && Adventurers::IsNamed(actor);
			// a recruit (one of the hall's recruit records): in the rank faction at their Guild rank, as a named member, which
			// SkyrimNet's AG_ShowGuildCard reads; no promotion notice (a recruit record is used again by later recruits)
			if (!wanderer && !named && g_rankFaction && Recruit::IsRecruit(actor)) {
				const auto info = Adventurers::Of(actor);
				const auto rank = static_cast<std::int8_t>(info.kind == Adventurers::Kind::kMember ? std::clamp(info.rank, 0, 5) : -1);
				if (actor->GetFactionRank(g_rankFaction, false) != rank) actor->AddToFaction(g_rankFaction, rank);
				continue;
			}
			// no longer a wanderer (2.0: the game's own roadside adventurers and other mods' are not members): a rank a save
			// gave them before is taken back
			if (!wanderer && actor->GetFactionRank(g_wandererFaction, false) >= 0) actor->AddToFaction(g_wandererFaction, -1);
			if (!wanderer && !named) continue;
			const auto info = Adventurers::Of(actor);
			if (info.kind != Adventurers::Kind::kMember) {
				if (named && actor->GetFactionRank(g_rankFaction, false) >= 0) actor->AddToFaction(g_rankFaction, -1);   // retired: no rank to speak of
				continue;
			}
			const auto rank = static_cast<std::int8_t>(std::clamp(info.rank, 0, 5));
			if (wanderer) {
				if (!actor->IsInFaction(g_wandererFaction) || actor->GetFactionRank(g_wandererFaction, false) != rank) actor->AddToFaction(g_wandererFaction, rank);
				continue;
			}
			// a named member (Uthgerd, Teldryn Sero): the lines in which they state their own rank are conditioned on this
			if (actor->GetFactionRank(g_rankFaction, false) != rank) actor->AddToFaction(g_rankFaction, rank);
			if (Adventurers::NoteRank(actor, rank, Today())) {
				const std::string name = actor->GetDisplayFullName();
				SKSE::log::info("Guild: {} rose to rank {} at the player's side", name, Letter(rank));
				RE::SendHUDMessage::ShowHUDMessage(Loc::F("$AG_Hud_CompanionPromoted", "{} has been promoted to Rank {} by the Adventurers Guild.", name, Letter(rank)).c_str());
			}
			if (g_promotedFaction) {
				const bool recent = Adventurers::RecentlyPromoted(actor, Today(), kGossipDays), marked = actor->GetFactionRank(g_promotedFaction, false) >= 0;
				if (recent != marked) actor->AddToFaction(g_promotedFaction, recent ? 0 : -1);
			}
		}
	}

	namespace
	{
		void AugmentTick();  // below, with the abilities
	}

	void SyncStampMarks()
	{
		if (!g_stampEarnedFaction || !g_stampDueFaction) return;
		std::vector<RE::ObjectRefHandle> seen;
		{
			std::lock_guard l(g_stampActorsLock);
			seen = g_stampActors;
		}
		const bool member = Registered() && !Dormant();
		const auto onCard = GuildCard::HoldStamps();
		// the standing a stamp gives: 15% off what merchants sell, in a hold whose stamp is on the card the player carries
		if (g_stampPerk && g_gStampDiscount) {
			auto* pc = RE::PlayerCharacter::GetSingleton();
			if (pc && member && !pc->HasPerk(g_stampPerk)) pc->AddPerk(g_stampPerk);
			const auto here = Dungeons::CityHere();
			const float on = member && GuildCard::Has() && !here.empty() && std::find(onCard.begin(), onCard.end(), here) != onCard.end() ? 1.0f : 0.0f;
			// ... and where it is not on the card, a few people say it would be worth having
			if (g_gStampWanted) g_gStampWanted->value = member && !here.empty() && on == 0.0f ? 1.0f : 0.0f;
			if (g_gStampDiscount->value != on) {
				g_gStampDiscount->value = on;
				SKSE::log::debug("Guild: hold stamp standing {} ({})", on > 0.0f ? "applies here" : "does not apply here", here.empty() ? "no hold" : here);
			}
		}
		// a_rank: the rank to hold in the faction when in it (a keeper's is 1 while her hold has never stamped a card)
		const auto set = [](RE::Actor* a_actor, RE::TESFaction* a_faction, bool a_in, std::int8_t a_rank = 0) {
			const std::int8_t want = a_in ? a_rank : -1;
			if (a_actor->GetFactionRank(a_faction, false) != want) a_actor->AddToFaction(a_faction, want);
		};
		for (auto& h : seen) {
			auto ref = h.get();
			auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
			if (!actor || !actor->Is3DLoaded()) continue;
			// a liaison at her counter: is her hold's stamp earned? (her replacement reply says the new card is stamped)
			const auto city = Adventurers::IsLiaison(actor) ? Adventurers::LiaisonCity(actor) : std::string();
			set(actor, g_stampEarnedFaction, member && !city.empty() && Dungeons::ClearedIn(city) >= StampDungeons());
			// a keeper: does she owe the player a stamp? (earned, not on the card, and the card is in hand)
			const auto hold = Adventurers::StampKeeperCity(actor);
			set(actor, g_stampDueFaction, member && !hold.empty() && GuildCard::Has() && Dungeons::ClearedIn(hold) >= StampDungeons() &&
				std::find(onCard.begin(), onCard.end(), hold) == onCard.end(), GuildCard::EverStamped(hold) ? 0 : 1);
		}
		// holds with no one left to stamp the card: the hall clerks' choice, and Guild Secrets, follow them
		GuildCard::WatchNoStampers();
	}

	namespace
	{
		// ExcuseBounty's window: a non-violent bounty above what each crime faction had when it was excused is taken back
		void TakeBackExcused()
		{
			std::vector<std::pair<RE::TESFaction*, int>> back;
			std::string                                  why;
			{
				std::lock_guard l(g_lock);
				if (g_excusedBase.empty()) return;
				for (auto& [faction, base] : g_excusedBase) {
					const int nv = faction->GetCrimeGoldNonViolent();
					if (nv > base) back.emplace_back(faction, base);
					else base = nv;  // paid or served since: a later rise counts from here
				}
				why = g_excusedWhy;
				if (std::chrono::steady_clock::now() >= g_excusedUntil) g_excusedBase.clear();
			}
			for (auto& [faction, base] : back) {
				const int nv = faction->GetCrimeGoldNonViolent();
				faction->SetCrimeGold(base);
				const char* n = faction->GetName();
				SKSE::log::info("Guild: {} gold bounty in {} taken back ({})", nv - base, n && *n ? n : Adventurers::StableKey(faction), why);
			}
		}
	}

	void ConductTick()
	{
		SkyrimNetData::Tick();
		PetitionWatch::Tick();  // townsfolk requests: posted, followed and reported on this beat
		ChimData::Tick();
		SyncWanderers();
		SyncSuccessors();
		SyncStampMarks();
		MemberCards::Sync();
		AugmentTick();
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (pc) TakeBackExcused();
		if (!pc || !pc->Is3DLoaded() || Dormant()) return;
		struct Rise
		{
			std::string hold;    // the crime faction's name
			int         gold;
			bool        guild;   // the Guild's own bounty: a crime against a member
		};
		std::vector<Rise> rises;
		bool              any = false, was;
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return;
			std::map<std::string, int> now;
			// asked of the game itself, faction by faction (what a guard's dialogue and Papyrus read): the player's own
			// bounty table read directly came back empty on SE 1.5.97
			const auto  crimeFactions = CrimeFactions();
			std::string where;
			for (auto* faction : crimeFactions) {
				int bounty = faction->GetCrimeGold();
				// an excused rise the game added after this beat took it back: not counted, taken back on the next
				if (const auto ex = g_excusedBase.find(faction); ex != g_excusedBase.end())
					bounty -= std::max(0, faction->GetCrimeGoldNonViolent() - ex->second);
				if (bounty <= 0) continue;
				any = true;
				{
					const char* n = faction->GetName();
					where += std::format("{}{} ({} gold)", where.empty() ? "" : ", ", n && *n ? n : Adventurers::StableKey(faction), bounty);
				}
				const auto key = Adventurers::StableKey(faction);
				now[key] = bounty;
				const auto seen = g_bountySeen.find(key);
				const int  before = seen == g_bountySeen.end() ? 0 : seen->second;
				if (g_bountyKnown && bounty > before) {
					const char* n = faction->GetName();
					rises.push_back({ n && *n ? n : "", bounty - before, faction == g_hallFaction });
				}
			}
			g_bountySeen = std::move(now);
			g_bountyKnown = true;
			was = g_bountyActive.exchange(any);
			g_bountyWhere = where;
		}
		for (auto& [hold, gold, guild] : rises) {
			// exactly the share of the bounty, however it was run up: a small rise that is not yet worth a point is
			// carried to the next one, so a hundred petty thefts cost what one theft of the same total does
			int loss;
			{
				std::lock_guard l(g_lock);
				g_bountyCarry += gold * static_cast<double>(g_cfg.repPerBountyGold);
				loss = static_cast<int>(std::floor(g_bountyCarry + 1e-6));
				g_bountyCarry -= loss;
			}
			if (loss > 0)
				LoseReputation(loss, guild          ? Loc::T("$AG_Why_BountyGuild", "a crime against the Guild")
				                     : hold.empty() ? Loc::T("$AG_Why_Bounty", "a bounty on your head")
				                                    : Loc::F("$AG_Why_BountyIn", "a bounty in {}", hold));
		}
		if (was != any) {
			bool blocked;
			{
				std::lock_guard l(g_lock);
				blocked = BlockedLocked();
			}
			if (any && blocked) Hud(Loc::T("$AG_Hud_PromoHold", "The Guild has put your promotion on hold until your bounty is cleared."));
			std::string where;
			{
				std::lock_guard l(g_lock);
				where = g_bountyWhere;
			}
			if (any) SKSE::log::info("Guild: bounty active ({}) - promotion on hold", where);
			else SKSE::log::info("Guild: bounty cleared - promotion no longer on hold");
			SyncGlobals();  // the promotion topic and the "ready" notice follow
			Counter::Refresh();
		}
	}

	void ExcuseBounty(std::string_view a_why)
	{
		std::lock_guard l(g_lock);
		const auto now = std::chrono::steady_clock::now();
		if (now >= g_excusedUntil) {
			g_excusedBase.clear();
			for (auto* f : CrimeFactions()) g_excusedBase[f] = f->GetCrimeGoldNonViolent();
		}
		g_excusedUntil = now + std::chrono::seconds(30);
		g_excusedWhy = a_why;
		SKSE::log::info("Guild: a bounty in the next 30 seconds is excused ({})", a_why);
	}

		// A missive or notice the player took and then gave up or failed
	void OnMissiveAbandoned(int a_rank, std::string_view a_title)
	{
		const int loss = std::max(1, static_cast<int>(std::lround(MissiveRep(a_rank) * g_cfg.abandonShare)));
		LoseReputation(loss, Loc::F("$AG_Why_Abandoned", "abandoned: {}", a_title));
	}

	void AddMerit(int a_amount, std::string_view a_why)
	{
		if (a_amount <= 0) return;
		int whole = 0;
		if (!Credit(a_amount, 0.0f, whole)) return;
		Hud(Loc::F("$AG_Hud_Merit", "+{} Guild Merit ({})", a_amount, a_why));
		SKSE::log::info("Guild: +{} merit ({})", a_amount, a_why);
		SyncGlobals();
		Counter::Refresh();
	}

	void AddReputation(float a_amount, std::string_view a_why)
	{
		if (a_amount <= 0.0f) return;
		int whole = 0;
		if (!Credit(0, a_amount, whole)) return;
		// one line per kill is most of a session's log: kills go to the detailed log, everything else stays
		if (a_why.starts_with("killed")) SKSE::log::debug("Guild: +{} reputation ({}), {} whole", a_amount, a_why, whole);
		else SKSE::log::info("Guild: +{} reputation ({}), {} whole", a_amount, a_why, whole);
		if (whole > 0) {  // silent: kills would spam the HUD; the counter shows the total
			SyncGlobals();
			Counter::Refresh();
		}
	}

	void AddReward(int a_merit, int a_rep, std::string_view a_why)
	{
		if (a_merit <= 0 && a_rep <= 0) return;
		int whole = 0;
		if (!Credit(a_merit, static_cast<float>(a_rep), whole)) return;
		std::string parts;
		if (a_merit > 0) parts = Loc::F("$AG_Hud_MeritPart", "+{} Guild Merit", a_merit);
		if (a_rep > 0) parts += (parts.empty() ? "" : ", ") + Loc::F("$AG_Hud_RepPart", "+{} Reputation", a_rep);
		Hud(std::format("{} ({})", parts, a_why));
		SKSE::log::info("Guild: +{} merit +{} reputation ({})", a_merit, a_rep, a_why);
		SyncGlobals();
		Counter::Refresh();
	}

	void OnMissiveCompleted(int a_rank, std::string_view a_title)
	{
		const int merit = MissiveMerit(a_rank), rep = MissiveRep(a_rank);
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return;
			if (a_rank >= 0 && a_rank < kRankCount) ++g_missives[a_rank];
			LogLocked(Loc::F("$AG_Log_Missive", "Completed a Rank {} missive: {}.", Letter(a_rank), a_title));
		}
		Party::OnMissiveCompleted(a_rank);
		// Credit waits for the report: hand it in at any guild counter (Quests tab).
		AddReport("missive", std::string(a_title), Loc::F("$AG_Report_Missive", "Rank {} Guild Missive, completed", Letter(a_rank)), 0, merit, rep);
		SendModEvent("AG_MissiveCompleted", std::string(a_title), static_cast<float>(a_rank));
		Hud(Loc::T("$AG_Hud_MissiveDone", "Missive complete. Submit your report at any guild counter."));
	}

	// A Notice Board quest, ranked by notices.json: worth what a missive of that rank is, and it counts with them in
	// the career tally and the party's record. No Guild gold: the notice pays its own.
	void OnNoticeCompleted(int a_rank, std::string_view a_title)
	{
		const int merit = MissiveMerit(a_rank), rep = MissiveRep(a_rank);
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return;
			if (a_rank >= 0 && a_rank < kRankCount) ++g_missives[a_rank];
			LogLocked(Loc::F("$AG_Log_Notice", "Completed a Rank {} notice: {}.", Letter(a_rank), a_title));
		}
		Party::OnMissiveCompleted(a_rank);
		AddReport("notice", std::string(a_title), Loc::F("$AG_Report_Notice", "Rank {} Guild Notice, completed", Letter(a_rank)), 0, merit, rep);
		SendModEvent("AG_MissiveCompleted", std::string(a_title), static_cast<float>(a_rank));
		Hud(Loc::T("$AG_Hud_NoticeDone", "Notice complete. Submit your report at any guild counter."));
	}

	// A townsperson's request (PetitionWatch), seen through: the person's own quest, ranked by the most dangerous place it
	// took the player to. Worth what a missive of that rank is, and counted with them. The person pays their own reward.
	void OnPetitionCompleted(int a_rank, std::string_view a_title)
	{
		const int merit = MissiveMerit(a_rank), rep = MissiveRep(a_rank);
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return;
			if (a_rank >= 0 && a_rank < kRankCount) ++g_missives[a_rank];
			LogLocked(Loc::F("$AG_Log_Petition", "Saw a Rank {} request through: {}.", Letter(a_rank), a_title));
		}
		Party::OnMissiveCompleted(a_rank);
		AddReport("petition", std::string(a_title), Loc::F("$AG_Report_Petition", "Rank {} request from the townsfolk, seen through", Letter(a_rank)), 0, merit, rep);
		SendModEvent("AG_MissiveCompleted", std::string(a_title), static_cast<float>(a_rank));
		Hud(Loc::T("$AG_Hud_PetitionDone", "Request seen through. Submit your report at any guild counter."));
	}

	// A Jarl's bounty (the game's own radiant bounty quests), once the hold has paid its gold: worth what a missive of
	// its rank is, and counted with them. The hold pays the gold; the Guild pays Merit and Reputation and no gold.
	void OnBountyCompleted(int a_rank, std::string_view a_title)
	{
		const int merit = MissiveMerit(a_rank), rep = MissiveRep(a_rank);
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return;
			if (a_rank >= 0 && a_rank < kRankCount) ++g_missives[a_rank];
			LogLocked(Loc::F("$AG_Log_Bounty", "Collected a Rank {} bounty: {}.", Letter(a_rank), a_title));
		}
		Party::OnMissiveCompleted(a_rank);
		AddReport("bounty", std::string(a_title), Loc::F("$AG_Report_Bounty", "Rank {} Jarl's Bounty, collected", Letter(a_rank)), 0, merit, rep);
		SendModEvent("AG_MissiveCompleted", std::string(a_title), static_cast<float>(a_rank));
		Hud(Loc::T("$AG_Hud_BountyDone", "Bounty collected. Submit your report at any guild counter."));
	}

	void AddReport(std::string a_kind, std::string a_title, std::string a_detail, int a_gold, int a_merit, int a_rep, std::string a_key)
	{
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return;
			g_reports.push_back({ std::move(a_kind), std::move(a_title), std::move(a_detail), std::max(0, a_gold), std::max(0, a_merit), std::max(0, a_rep), std::move(a_key) });
		}
		SyncGlobals();  // AG_ReportsWaitingGlobal (SkyrimNet's "take reports" action)
		Counter::Refresh();
	}

	std::string ClaimAll(const std::string& a_city)
	{
		const int bonus = Party::GoldRewardPercent();  // Coin-Bound; read before g_lock (Party has its own)
		int gold = 0, merit = 0, rep = 0;
		std::size_t n;
		std::vector<std::string> dungeons;  // the cleared dungeons among these reports
		{
			std::lock_guard l(g_lock);
			n = g_reports.size();
			if (!n) return Loc::T("$AG_Claim_None", "No reports to submit.");
			for (auto& r : g_reports) {
				gold += r.gold;
				merit += r.merit;
				rep += r.rep;
				if (!r.key.empty()) dungeons.push_back(r.key);
			}
			g_reports.clear();
			gold += gold * bonus / 100;
			g_goldEarned += gold;
			LogLocked(Loc::F("$AG_Log_Claimed", "Submitted {} report(s): {} gold, {} Merit, {} Reputation.", n, gold, merit, rep));
		}
		if (gold > 0 && g_gold) RE::PlayerCharacter::GetSingleton()->AddObjectToContainer(g_gold, nullptr, gold, nullptr);
		AddReward(merit, rep, Loc::T("$AG_Why_Reports", "reports"));
		SyncGlobals();  // reports cleared, even when they paid nothing
		SendModEvent("AG_ReportsSubmitted", std::format("{} report{} ({} gold, {} Merit, {} Reputation)", n, n == 1 ? "" : "s", gold, merit, rep), static_cast<float>(n));
		Counter::Refresh();
		SKSE::log::info("Guild: submitted {} reports ({} gold, {} merit, {} rep)", n, gold, merit, rep);
		// Hold stamps: the Guild now has these clears on record. A stamp they earn goes on the card here and now when this
		// is that hold's counter (and the card is in hand); any other is collected at its own counter, so say which.
		for (auto& city : Dungeons::HandIn(dungeons)) {
			SKSE::log::info("Guild: the {} stamp is earned ({} dungeon reports from the hold handed in)", city, StampDungeons());
			if (city == a_city && GuildCard::CollectHoldStamp(city)) continue;
			// no one left in the hold to stamp it: the Guild Hall's clerks do (nothing to say without the hall)
			if (Adventurers::NoOneToStamp(city)) {
				if (GuildHall::Loaded())
					Hud(Loc::F("$AG_Hud_StampEarnedHall", "No one in {} can stamp your guild card now. Ask at the Guild Hall counter.", CityName(city)));
				continue;
			}
			if (const auto keeper = Adventurers::StampKeeperName(city); !keeper.empty())
				Hud(Loc::F("$AG_Hud_StampEarnedKeeper", "{} in {} keeps the hold's stamp for your guild card.", keeper, CityName(city)));
			else
				Hud(Loc::F("$AG_Hud_StampEarned", "The {} counter of the Adventurers Guild has a stamp for your guild card.", CityName(city)));
		}
		if (!dungeons.empty()) {
			Counter::Refresh();
			SyncStampMarks();
			GuildCard::SyncSecretsObjectives();  // Guild Secrets' stamp objectives count the reports still needed
		}
		const auto plural = n == 1 ? "" : "s";
		return gold > 0 ? std::format("Submitted {} report{}: {} gold, {} Merit and {} Reputation.", n, plural, gold, merit, rep)
		                : std::format("Submitted {} report{}: {} Merit and {} Reputation.", n, plural, merit, rep);
	}

	// MCM-free and rank-free: any member settles every bounty they have at any counter, for the bounties and the Guild's
	// fee, and keeps what they stole (a Nexus request, 2026-10-17). The game's own payment, as to a guard, without the
	// jail and without taking stolen goods.
	std::string PayBounties()
	{
		int        sum = 0;
		const auto list = Bounties(sum);
		if (list.empty()) return Loc::T("$AG_Bounty_NoneToPay", "You have no bounty to pay.");
		const int fee = BountyFee(sum);
		if (GoldCount() < sum + fee) return Loc::F("$AG_Bounty_NeedGold", "Paying off your bounties takes {} gold.", sum + fee);
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (fee > 0) pc->RemoveItem(g_gold, fee, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
		std::string where;
		for (auto& [f, g] : list) {
			f->PlayerPayCrimeGold(false, false);  // the bounty's own gold, paid as to a guard: no jail, stolen goods kept
			const char* n = f->GetName();
			where += std::format("{}{} ({})", where.empty() ? "" : ", ", n && *n ? n : "?", g);
		}
		SKSE::log::info("Guild: bounties paid at the counter - {} gold and a {} gold fee: {}", sum, fee, where);
		Hud(Loc::F("$AG_Hud_GoldRemoved", "{} gold removed.", sum + fee));
		{
			std::lock_guard l(g_lock);
			LogLocked(Loc::F("$AG_Log_BountiesPaid", "Paid off your bounties through the Guild: {} gold.", sum + fee));
		}
		ConductTick();  // promotion is no longer held
		Counter::Refresh();
		return Loc::F("$AG_Bounty_Paid", "Your bounties are paid: {} gold, the Guild's fee included.", sum + fee);
	}

	// Guild Wares (1.6.0): Merit, gold and Reputation for a ware made on the spot. Reputation is spent here and nowhere
	// else: the mod's lore, a gambler's shortcut the Guild frowns on. Everything is checked before anything is taken,
	// and the ware is made before the price is taken, so a failure costs nothing.
	std::string BuyWare(int a_tier)
	{
		const auto offers = Wares::Offers();
		const auto it = std::ranges::find(offers, a_tier, &Wares::Offer::tier);
		if (it == offers.end()) return Loc::T("$AG_Buy_Unknown", "That service is not available yet.");
		const auto& o = *it;
		// a Hero's first Heroic box, and the first box of a tier a promotion unlocked, are the Guild's gift: no Merit,
		// Reputation or gold (taken here, so a second press is priced)
		bool rankGift = false;
		{
			std::lock_guard l(g_lock);
			rankGift = !o.hero && g_freeBoxes.erase(o.tier) > 0;
		}
		const bool heroGift = !rankGift && o.hero && !g_heroBoxTaken.exchange(true);
		const bool gift = rankGift || heroGift;
		const int  merit = gift ? 0 : o.merit, reputation = gift ? 0 : o.reputation, gold = gift ? 0 : o.gold;
		const auto refuse = [rankGift, heroGift, tier = o.tier](std::string a_msg) {
			if (heroGift) g_heroBoxTaken = false;  // nothing was bought: the gift is still to come
			if (rankGift) {
				std::lock_guard l(g_lock);
				g_freeBoxes.insert(tier);
			}
			return a_msg;
		};
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return refuse(Loc::T("$AG_Buy_Unknown", "That service is not available yet."));
			if (g_rank < o.rank) return refuse(Loc::F("$AG_Buy_WareRank", "{} requires Rank {}.", o.name, Letter(o.rank)));
			if (g_merit < merit) return refuse(Loc::F("$AG_Svc_NeedMerit", "You need {} Merit.", merit));
			if (g_reputation < reputation) return refuse(Loc::F("$AG_Buy_WareRep", "It costs {} Reputation, and you have less.", reputation));
		}
		if (GoldCount() < gold) return refuse(Loc::F("$AG_Buy_WareGold", "It costs {} gold.", gold));
		std::string err;
		const auto  made = Wares::Make(a_tier, err);
		if (!made) {
			SKSE::log::warn("Guild: no ware of tier {} could be made ({})", a_tier, err);
			return refuse(Loc::T("$AG_Buy_WareNone", "The Guild's vaults have nothing of that kind for you just now."));
		}
		if (heroGift) {
			std::lock_guard l(g_lock);
			LogLocked(Loc::F("$AG_Log_WareFree", "Received {}, the Guild's gift to its Hero.", made->name));
			SKSE::log::info("Guild: the free first Heroic box given");
		} else if (rankGift) {
			std::lock_guard l(g_lock);
			LogLocked(Loc::F("$AG_Log_WareRankGift", "Received {}, the Guild's gift for a new rank.", made->name));
			SKSE::log::info("Guild: the free {} given", o.id);
		} else
			TrySpendMerit(merit, Loc::F("$AG_Log_Ware", "Bought {} ({} Merit, {} gold).", made->name, merit, gold));
		if (gold > 0 && g_gold) {
			RE::PlayerCharacter::GetSingleton()->RemoveItem(g_gold, gold, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			Hud(Loc::F("$AG_Hud_GoldRemoved", "{} gold removed.", gold));
		}
		LoseReputation(reputation, Loc::T("$AG_Why_Ware", "a gambler's shortcut at the counter"), false);
		auto lines = nlohmann::json::array();
		for (auto& line : made->lines) lines.push_back({ { "text", line.text }, { "curse", line.curse } });
		PrismaToast::ShowLootBox({ { "tierId", o.id }, { "tier", Loc::F("$AG_Ware_ToastTier", "{} Item", made->tier) }, { "name", made->name }, { "lines", lines },
									 { "price", gift ? Loc::T("$AG_Ware_PriceFree", "The Guild's gift to its Hero")
													 : Loc::F("$AG_Ware_Price", "{} Merit · {} Reputation · {} gold", merit, reputation, gold) } },
			Wares::LootBoxSounds(a_tier, PrismaToast::Sounds() == PrismaToast::SoundSet::kDrums));
		if (gift) Counter::Refresh();  // the next Heroic box has its price again
		return Loc::F("$AG_Buy_Ware", "You bought {}.", made->name);
	}

	std::string BuyService(const std::string& a_id)
	{
		if (a_id == "bounties:pay") return PayBounties();
		if (a_id.starts_with("ware:")) return BuyWare(std::atoi(a_id.c_str() + 5));
		if (a_id.starts_with("intel:")) {
			auto msg = Dungeons::BuyIntel(a_id);
			Counter::Refresh();
			return msg;
		}
		if (a_id.starts_with("poi:")) {
			auto msg = Dungeons::BuyPoi(a_id);
			Counter::Refresh();
			return msg;
		}
		return Shop::Buy(a_id);
	}

	nlohmann::json CounterData()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		const int level = pc ? pc->GetLevel() : 1;
		const int cardsCarried = MemberCards::Carried();  // before the lock: it reads the inventory and takes its own
		std::lock_guard l(g_lock);
		nlohmann::json j;
		j["name"] = pc ? pc->GetDisplayFullName() : "";
		j["registered"] = g_registered;
		j["rank"] = g_rank;
		j["letter"] = g_registered ? LetterStr(g_rank) : "-";
		j["hero"] = g_registered && g_hero.load();  // Hero of the Guild: the card shows rank SS (still S to the engine)
		j["level"] = level;
		j["merit"] = g_merit;
		j["reputation"] = g_reputation;
		j["ready"] = ReadyLocked();
		j["promotionBlocked"] = BlockedLocked();  // would be ready, but for a bounty
		j["bountyWhere"] = g_bountyWhere;          // where that bounty is, so it can be found and paid
		j["today"] = Today();
		// today's calendar date, so the page can turn a stored "days passed" into a date ("3rd of Hearthfire, 4E 201")
		if (auto* cal = RE::Calendar::GetSingleton())
			j["date"] = { { "year", cal->GetYear() }, { "month", cal->GetMonth() }, { "day", static_cast<int>(cal->GetDay()) }, { "hour", cal->GetHour() } };
		j["registeredDay"] = g_registeredDay;
		j["seal"] = GuildCard::Seal();   // which region's wax seal the card carries ("" = Skyrim's)
		j["cardsCarried"] = cardsCarried;         // Field Notes: other adventurers' cards that can be handed in
		j["issuedAt"] = GuildCard::IssuedAt().empty() ? std::string() : CityName(GuildCard::IssuedAt());  // the counter that issued the card in hand
		j["missives"] = g_missives;
		j["goldEarned"] = g_goldEarned;
		{
			int missives = 0;
			for (int m : g_missives) missives += m;
			j["career"] = { { "days", g_registered && g_registeredDay >= 0.0f ? static_cast<int>(Today() - g_registeredDay) : 0 },
				{ "kills", g_kills }, { "bigKills", g_bigKills }, { "dungeons", Dungeons::ClearedCount() }, { "missives", missives },
				{ "trophies", g_trophiesSold } };
		}
		if (g_registered && g_rank < kRankCount - 1) {
			const int next = g_rank + 1;
			j["next"] = { { "letter", LetterStr(next) }, { "reputation", RepNeeded(next) }, { "level", MinLevel(next) },
				{ "prevReputation", RepNeeded(g_rank) } };
		}
		auto& reports = j["reports"] = nlohmann::json::array();
		for (auto& r : g_reports) reports.push_back({ { "kind", r.kind }, { "title", r.title }, { "detail", r.detail }, { "gold", r.gold }, { "merit", r.merit }, { "rep", r.rep } });
		auto& history = j["history"] = nlohmann::json::array();
		for (auto& h : g_history) history.push_back({ { "day", h.day }, { "text", h.text } });
		j["appraisal"] = g_appraisal.load();
		j["training"] = g_training;
		j["perkPoints"] = g_perkPoints;
		auto services = Shop::ServicesData(g_rank, g_merit, g_appraisal.load(), g_training, g_perkPoints, g_augment, g_augment >= 0 ? (g_augmentUntil - Today()) * 24.0f : 0.0f);
		// Pay off all bounties: one row, only while there is something to pay
		{
			int        sum = 0;
			const auto list = Bounties(sum);
			if (!list.empty()) {
				const int   fee = BountyFee(sum);
				std::string where;
				for (auto& [f, g] : list) {
					const char* n = f->GetName();
					where += std::format("{}{} ({} gold)", where.empty() ? "" : ", ", n && *n ? n : "?", g);
				}
				const bool can = GoldCount() >= sum + fee;
				services.push_back({ { "id", "bounties:pay" }, { "section", Loc::T("$AG_UI_SvcBounties", "Bounties") }, { "sectionId", "bounties" },
					{ "name", Loc::T("$AG_UI_PayBounties", "Pay off all bounties") },
					{ "desc", Loc::F("$AG_UI_PayBountiesDesc", "{0}, and the Guild's {1}% fee. Settled with every hold; no jail, and you keep what you carry.", where, g_cfg.bountyFeePercent) },
					{ "gold", sum + fee }, { "available", can }, { "note", can ? "" : Loc::T("$AG_UI_NotEnoughGold", "Not enough gold") } });
			}
		}
		// Guild Boxes (1.6.0): one row per tier on offer, priced in Merit, Reputation and gold
		{
			const int gold = GoldCount();
			const bool gift = HeroBoxFree();  // a Hero's first Heroic box costs nothing
			for (auto& o : Wares::Offers()) {
				const bool free = (gift && o.hero) || g_freeBoxes.contains(o.tier);  // (caller holds g_lock)
				const int  merit = free ? 0 : o.merit, reputation = free ? 0 : o.reputation, price = free ? 0 : o.gold;
				std::string note;
				if (g_rank < o.rank) note = Loc::F("$AG_Note_NeedRank", "Requires Rank {}", Letter(o.rank));
				else if (g_merit < merit) note = Loc::T("$AG_Note_NoMerit", "Not enough Merit");
				else if (g_reputation < reputation) note = Loc::T("$AG_Note_NoRep", "Not enough Reputation");
				else if (gold < price) note = Loc::T("$AG_UI_NotEnoughGold", "Not enough gold");
				services.push_back({ { "id", std::format("ware:{}", o.tier) }, { "section", Loc::T("$AG_Sec_GuildBoxes", "Guild Boxes") }, { "sectionId", "Guild Boxes" },
					{ "name", o.name }, { "desc", o.desc }, { "cost", merit }, { "rep", reputation }, { "gold", price }, { "free", free }, { "available", note.empty() }, { "note", note } });
			}
		}
		j["services"] = std::move(services);
		// what was bought at the counter and is running out, for the Guild Card: name and whole hours left
		j["passives"] = nlohmann::json::array();
		if (g_augment >= 0)
			j["passives"].push_back({ { "name", Shop::AugmentName(g_augment) }, { "hours", std::max(1, static_cast<int>(std::ceil((g_augmentUntil - Today()) * 24.0f))) } });
		return j;
	}

	void SyncGlobals()
	{
		bool ready, announce = false;
		int  rank, next = -1, recent = -1, reports = 0;
		bool registered;
		{
			std::lock_guard l(g_lock);
			ready = ReadyLocked();
			registered = g_registered;
			rank = g_registered ? g_rank : -1;
			if (g_registered && g_promotedDay >= 0.0f && Today() - g_promotedDay <= kGossipDays) recent = g_rank;
			reports = static_cast<int>(g_reports.size());
			if (ready && !g_lastReady) {
				announce = true;
				next = g_rank + 1;
			}
			g_lastReady = ready;
		}
		if (g_gRank) g_gRank->value = static_cast<float>(rank);
		if (g_gRecentPromo) g_gRecentPromo->value = static_cast<float>(recent);
		if (g_gReports) g_gReports->value = static_cast<float>(reports);
		if (g_gRegistered) g_gRegistered->value = registered ? 1.0f : 0.0f;
		// A registered adventurer is one of the Guild Hall's own (until you join, taking the hall's
		// clutter is stealing; after, it is the guild's to use), as joining the Companions makes Jorrvaskr's yours. On
		// registration and on every load, so a save registered before 2.0 is caught up. Never taken away: only the debug
		// rank reset unregisters.
		if (g_hallFaction && registered)   // (on the game's own thread: SyncGlobals is also called from the counter page)
			SKSE::GetTaskInterface()->AddTask([] {
				if (auto* pc = RE::PlayerCharacter::GetSingleton(); pc && !pc->IsInFaction(g_hallFaction)) {
					pc->AddToFaction(g_hallFaction, 0);
					SKSE::log::info("Guild: the player joins the Guild Hall's guild faction");
				}
			});
		if (g_gReady) g_gReady->value = ready ? 1.0f : 0.0f;
		if (g_gRegFee) g_gRegFee->value = static_cast<float>(g_cfg.fee);
		if (g_gPromoFee) g_gPromoFee->value = static_cast<float>(g_cfg.promotionFee);
		if (g_gCardFee) g_gCardFee->value = static_cast<float>(g_cfg.cardFee);
		if (g_replaceTopic)
			g_replaceTopic->fullName = Loc::F("$AG_Dlg_ReplaceCard", "I've lost my guild card. I need a replacement. ({} gold)", g_cfg.cardFee);
		if (announce) {
			// promotion is the Guild Hall's alone while MCM > Guild Hall says so (and the hall is installed): it is named
			const bool hall = GuildHall::OnlyAtHall(GuildHall::Only::kPromotion);
			Hud(hall ? Loc::F("$AG_Hud_ReadyHall", "You are eligible for promotion to Rank {}. The clerks at the Guild Hall can hear your case.", Letter(next))
			         : Loc::F("$AG_Hud_Ready", "You are eligible for promotion to Rank {}. Any innkeeper can hear your case.", Letter(next)));
			PrismaToast::Show(Loc::T("$AG_Toast_Ready", "PROMOTION READY"),
				hall ? Loc::F("$AG_Toast_ReadySubHall", "Rank {} awaits · the clerks at the Guild Hall can hear your case", Letter(next))
				     : Loc::F("$AG_Toast_ReadySub", "Rank {} awaits · a guild liaison can hear your case", Letter(next)),
				std::format("tex/rank_{}.png", Letter(next)), PrismaToast::Priority::kImportant, PrismaToast::Cue::kPromotionReady);
		}
	}

	void OnBoardApproached()
	{
		bool give;
		{
			std::lock_guard l(g_lock);
			if (g_registered) return;
			give = !g_regMissiveGiven;
			g_regMissiveGiven = true;
		}
		// while registration is the Guild Hall's alone (2.0), the notice and the quest's objective name the hall
		const bool hall = GuildHall::OnlyAtHall(GuildHall::Only::kRegistration);
		auto*      note = hall && g_regMissiveHall ? g_regMissiveHall : g_regMissive;
		if (give && note) {
			RE::PlayerCharacter::GetSingleton()->AddObjectToContainer(note, nullptr, 1, nullptr);
			CallQuestFn("StartRegistrationQuestFor", hall);
			Hud(Loc::T("$AG_Hud_RegNotice", "A Guild notice is pinned to the board. You take a copy."));
			SKSE::log::info("Guild: registration missive handed out");
		} else {
			// A reminder, not a nag: a board's trigger can report the player again and again (standing at its edge, or
			// a start that drops the player inside one), so it is said once and then not for five minutes.
			static std::chrono::steady_clock::time_point last{};
			const auto                                   now = std::chrono::steady_clock::now();
			if (last.time_since_epoch().count() == 0 || now - last >= std::chrono::minutes(5)) {
				last = now;
				Hud(GuildHall::OnlyAtHall(GuildHall::Only::kRegistration)
						? Loc::T("$AG_Hud_RegOnlyHall", "Missives are for registered adventurers. The clerks at the Guild Hall can sign you up.")
						: Loc::T("$AG_Hud_RegOnly", "Missives are for registered adventurers. Any innkeeper can sign you up."));
			}
		}
	}

	int  AppraisalLevel() { return g_dormant.load(std::memory_order_relaxed) ? 0 : g_appraisal.load(std::memory_order_relaxed); }  // no rank labels while dormant

	void SetAppraisalLevel(int a_tier)
	{
		{
			std::lock_guard l(g_lock);
			g_appraisal = std::clamp(a_tier, 0, 3);
			if (a_tier > 0) LogLocked(Loc::F("$AG_Log_Appraisal", "Learned Appraisal {}.", a_tier == 1 ? "I" : a_tier == 2 ? "II" : "III"));
		}
		ApplyAbilities();
	}

	int TrainingSteps(int a_stat)
	{
		std::lock_guard l(g_lock);
		return (a_stat >= 0 && a_stat < 3) ? g_training[a_stat] : 0;
	}

	void AddTrainingStep(int a_stat)
	{
		if (a_stat < 0 || a_stat > 2) return;
		{
			std::lock_guard l(g_lock);
			++g_training[a_stat];
		}
		ApplyAbilities();
	}

	int PerkPointsBought()
	{
		std::lock_guard l(g_lock);
		return g_perkPoints;
	}

	// A perk point is the game's own: given through vanilla Game.AddPerkPoints (version-safe on SE, AE and VR, unlike
	// the player's perkCount field), and never taken back, not even by Prepare to Uninstall.
	void AddPerkPoint()
	{
		{
			std::lock_guard l(g_lock);
			++g_perkPoints;
		}
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) return;
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		vm->DispatchStaticCall("Game", "AddPerkPoints", RE::MakeFunctionArguments(static_cast<std::int32_t>(1)), cb);
	}

	bool TrySpendMerit(int a_cost, std::string_view a_record)
	{
		std::lock_guard l(g_lock);
		if (!g_registered || a_cost < 0 || g_merit < a_cost) return false;
		g_merit -= a_cost;  // spending never lowers Reputation
		if (!a_record.empty()) LogLocked(std::string(a_record));
		return true;
	}

	void AddGold(int a_amount)
	{
		if (a_amount <= 0 || !g_gold) return;
		a_amount += a_amount * Party::GoldRewardPercent() / 100;  // Coin-Bound
		RE::PlayerCharacter::GetSingleton()->AddObjectToContainer(g_gold, nullptr, a_amount, nullptr);
		std::lock_guard l(g_lock);
		g_goldEarned += a_amount;
	}

	// Derive want/has every call (a pattern proven in VR) so the abilities can't drift from the save.
	void ApplyAbilities()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return;
		const bool dormant = g_dormant.load();
		const int  tier = dormant ? 0 : g_appraisal.load();
		for (int t = 0; t < 3; ++t) {
			auto* perk = g_appraisalPerks[t];
			if (!perk) continue;
			const bool want = tier == t + 1, has = pc->HasPerk(perk);
			if (want && !has) pc->AddPerk(perk);
			else if (!want && has) pc->RemovePerk(perk);
		}
		std::array<int, 3> steps{};
		if (!dormant) {
			std::lock_guard l(g_lock);
			steps = g_training;
		}
		for (int st = 0; st < 3; ++st) {
			auto& spells = g_trainSpells[st];
			const int want = std::min<int>(steps[st], static_cast<int>(spells.size()));
			for (int n = 0; n < static_cast<int>(spells.size()); ++n) {
				const bool w = n + 1 == want, has = pc->HasSpell(spells[n]);
				if (w && !has) pc->AddSpell(spells[n]);
				else if (!w && has) pc->RemoveSpell(spells[n]);
			}
		}
		int augment = -1;
		if (!dormant) {
			std::lock_guard l(g_lock);
			augment = g_augment;
		}
		for (int n = 0; n < static_cast<int>(g_augmentSpells.size()); ++n) {
			const bool w = n == augment, has = pc->HasSpell(g_augmentSpells[n]);
			if (w && !has) pc->AddSpell(g_augmentSpells[n]);
			else if (!w && has) pc->RemoveSpell(g_augmentSpells[n]);
		}
		// Hero of the Guild: the blessing, for as long as the player is a Hero
		if (g_heroAbility) {
			const bool w = !dormant && g_hero.load(), has = pc->HasSpell(g_heroAbility);
			if (w && !has) pc->AddSpell(g_heroAbility);
			else if (!w && has) pc->RemoveSpell(g_heroAbility);
		}
	}

	bool IsHero() { return g_hero.load(); }

	int HeroYear()
	{
		int y = g_heroYear.load();
		if (!y && g_hero.load()) {   // a Hero named before the year was kept: this year, for good
			auto* cal = RE::Calendar::GetSingleton();
			y = cal ? static_cast<int>(cal->GetYear()) : 201;
			g_heroYear = y;
		}
		return y;
	}

	void MakeHero()
	{
		const bool first = !g_hero.exchange(true);
		if (first) {
			if (auto* cal = RE::Calendar::GetSingleton()) g_heroYear = static_cast<int>(cal->GetYear());
			std::lock_guard l(g_lock);
			LogLocked(Loc::T("$AG_Log_Hero", "Named Hero of the Guild."));
		}
		SKSE::log::info("Guild: MakeHero{}", first ? " - the player is now Hero of the Guild" : " (already a Hero: the blessing checked)");
		// the ability and the notice on the game thread (this is called from Papyrus)
		SKSE::GetTaskInterface()->AddTask([first] {
			ApplyAbilities();
			if (!first) return;
			HeroesPlaque::Refresh();   // (the hall's plaque carves the new Hero's entry, if it is loaded)
			PrismaToast::Show(Loc::T("$AG_Toast_Hero", "HERO OF THE GUILD"), Loc::F("$AG_Toast_RankAdventurer", "Rank {} Adventurer", "SS"), "tex/rank_SS.png",
				PrismaToast::Priority::kImportant, PrismaToast::Cue::kPromoted);
			Counter::Refresh();
		});
	}

	bool HeroBoxFree() { return g_hero.load() && !g_heroBoxTaken.load(); }

	bool HasAugmentSpell(int a_index) { return a_index >= 0 && a_index < static_cast<int>(g_augmentSpells.size()); }

	void SetAugment(int a_index, float a_days)
	{
		{
			std::lock_guard l(g_lock);
			g_augment = HasAugmentSpell(a_index) ? a_index : -1;
			g_augmentUntil = Today() + a_days;
		}
		ApplyAbilities();
	}

	namespace
	{
		// An Augment lasts until a game time, so a day spent waiting or sleeping uses it up as a day on the road does
		void AugmentTick()
		{
			{
				std::lock_guard l(g_lock);
				if (g_augment < 0 || Today() < g_augmentUntil) return;
				g_augment = -1;
			}
			ApplyAbilities();
			RE::SendHUDMessage::ShowHUDMessage(Loc::T("$AG_Hud_AugmentOver", "Your Guild Augment has worn off.").c_str());
			if (Counter::IsOpen()) Counter::Refresh();
		}
	}

	bool Dormant() { return g_dormant.load(); }

	namespace
	{
		bool Ours(const RE::TESForm* a_form)
		{
			const auto* file = a_form ? a_form->GetFile(0) : nullptr;
			return file && std::string_view(file->GetFilename()) == "AdventurersGuild.esp";
		}
	}

	std::string PrepareUninstall()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return {};
		// (2.0) not in the Guild Hall: removing the mod takes its cells away, and the save would put the player in none
		if (GuildHall::PlayerInHall())
			return Loc::T("$AG_Uninstall_InHall", "Not inside the Guild Hall. Leave the hall first (its cellars and the strongroom too), then prepare for uninstall.");
		const auto [trials, hallFollowers] = GuildHall::PrepareUninstall();   // the hall's promotion trials, and a hall NPC who follows you
		g_dormant = true;
		ApplyAbilities();  // Appraisal perks and training abilities, the way they were given
		// anything else of ours on the player (a sweep, whatever version granted it)
		std::vector<RE::SpellItem*> spells;
		for (auto* sp : pc->GetActorRuntimeData().addedSpells)
			if (Ours(sp)) spells.push_back(sp);
		for (auto* sp : spells) pc->RemoveSpell(sp);
		for (auto* perk : g_appraisalPerks)
			if (perk && pc->HasPerk(perk)) pc->RemovePerk(perk);
		const int companions = Party::StripForUninstall();
		BountyWatch::StopHallBounties();  // the Guild Hall's own bounties: their holds would stay marked as taken without us
		PetitionWatch::PrepareUninstall();  // the "speak with" pointers and their quest
		MissiveWatch::PrepareUninstallHall();  // the Guild Hall's Missives board, and what is posted on it
		int items = 0;
		for (auto& [obj, data] : pc->GetInventory([](RE::TESBoundObject& o) { return Ours(&o); })) {
			if (data.first <= 0) continue;
			pc->RemoveItem(obj, data.first, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			items += data.first;
		}
		{
			std::lock_guard l(g_lock);
			LogLocked(Loc::T("$AG_Log_Uninstall", "Prepared for uninstall: the Guild's abilities were taken back."), false);
		}
		SKSE::log::info("Guild: prepared for uninstall ({} companions, {} items, {} trials, {} hall followers)", companions, items, trials, hallFollowers);
		return Loc::F("$AG_Uninstall_Done", "Done. The Guild's abilities are gone from you and {} companion(s), and {} Guild item(s) were removed. "
			"Now save, quit, and remove Adventurers Guild. (Changed your mind? Use Cancel Uninstall.)", companions, items);
	}

	std::string CancelUninstall()
	{
		g_dormant = false;
		// back on the game thread, where the ability sync and the party's evaluation normally run (called from the MCM)
		SKSE::GetTaskInterface()->AddTask([] {
			ApplyAbilities();
			Party::Refresh();
		});
		{
			std::lock_guard l(g_lock);
			LogLocked(Loc::T("$AG_Log_UninstallCancel", "Uninstall cancelled: the Guild's abilities are back."), false);
		}
		return Loc::T("$AG_Uninstall_Cancelled", "Uninstall cancelled. Your Guild abilities and party bonuses are back.");
	}

	void Notify(const char* a_event, const std::string& a_str, float a_num) { SendModEvent(a_event, a_str, a_num); }

	float Day() { return Today(); }

	void CountKill(bool a_big)
	{
		std::lock_guard l(g_lock);
		++g_kills;
		if (a_big) ++g_bigKills;
	}

	void CountTrophies(int a_count)
	{
		std::lock_guard l(g_lock);
		g_trophiesSold += std::max(0, a_count);
	}

	void Record(std::string a_text)
	{
		std::lock_guard l(g_lock);
		LogLocked(std::move(a_text));
	}

	// A successor is in the liaison faction while, and only while, the counter is theirs. Run on the 5-second beat and
	// when an innkeeper dies, and it works both ways: until 1.4.1 it ran once, as a game started or loaded, when the
	// city quests had not yet put anyone in their roles; the question came back empty, empty was read as "the innkeeper
	// is gone", and all four successors were marked for good with every innkeeper alive (seen on a new game,
	// 2026-10-11). An empty answer now means nothing has changed (Adventurers.cpp), and a mark that is wrong is removed.
	void SyncSuccessors()
	{
		if (!g_liaisonFaction) return;
		for (auto& [actor, keeps] : Adventurers::Successors()) {
			const bool marked = actor->GetFactionRank(g_liaisonFaction, false) >= 0;
			if (keeps && !marked) {
				actor->AddToFaction(g_liaisonFaction, 0);
				SKSE::log::info("Guild: {} keeps a dead liaison's Adventurers Guild counter now", actor->GetDisplayFullName());
			} else if (!keeps && marked) {
				actor->AddToFaction(g_liaisonFaction, -1);  // rank -1: no longer of the faction
				SKSE::log::info("Guild: {} does not keep an Adventurers Guild counter - the liaison is alive (the mark is taken back)", actor->GetDisplayFullName());
			}
		}
	}

	int CardFee() { return g_cfg.cardFee; }
	int RegistrationFee() { return g_cfg.fee; }

	void RegistrationRouteChanged()
	{
		{
			std::lock_guard l(g_lock);
			if (g_registered) return;  // (AG_QuestHelper checks that the quest runs: a board or an innkeeper starts it)
		}
		CallQuestFn("PointRegistrationQuest", GuildHall::OnlyAtHall(GuildHall::Only::kRegistration));
	}
	void MarkRegistrationHall()
	{
		{
			std::lock_guard l(g_lock);
			if (g_registered) return;
		}
		CallQuestFn("MarkRegistrationHall");  // (AG_QuestHelper checks that the quest runs and objective 20 is the one shown)
	}
	int StampDungeons() { return g_cfg.stampDungeons; }
	int CardReturnReputation() { return g_cfg.memberCardRep; }
	float CardReplaceDays() { return g_cfg.memberCardDays; }
	int ReputationFor(int a_rank) { return RepNeeded(a_rank); }

	int  RepScale() { return g_repScale.load(); }
	int  RepScaleDefault() { return kRepScaleDefault; }
	void SetRepScale(int a_percent) { g_repScale = std::clamp(a_percent, kRepScaleMin, kRepScaleMax); }

	bool WorkAbove() { return g_workAbove.load(); }
	bool WorkAboveDefault() { return WorkAboveIni(); }
	void SetWorkAbove(bool a_on)
	{
		if (g_workAbove.exchange(a_on) == a_on) return;  // the MCM pushes every setting on each load: only a change acts
		SKSE::log::info("Guild: work one rank above {}", a_on ? "on" : "off");
		SKSE::GetTaskInterface()->AddTask([a_on] {
			QuestBoard::SetGateOffset(a_on ? 1 : 0);
			if (!a_on) {  // what went up under the setting and was never taken comes down, as on a promotion's boards
				MissiveWatch::WithdrawAboveRank();
				NoticeWatch::WithdrawAboveRank();
			}
		});
	}

	std::string CityName(const std::string& a_city)
	{
		std::string key = "$AG_City_";
		for (const char c : a_city)
			if (std::isalnum(static_cast<unsigned char>(c))) key += c;
		return a_city.empty() ? a_city : Loc::T(key, a_city);
	}

	int Gold() { return GoldCount(); }

	bool PayGold(int a_amount)
	{
		if (a_amount <= 0) return true;
		if (GoldCount() < a_amount) return false;
		RE::PlayerCharacter::GetSingleton()->RemoveItem(g_gold, a_amount, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
		Hud(Loc::F("$AG_Hud_GoldRemoved", "{} gold removed.", a_amount));
		return true;
	}

	std::string LedgerJson()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		const int level = pc ? pc->GetLevel() : 1;
		const auto trophies = Shop::TrophiesData();
		const bool hasCard = GuildCard::Has();
		const auto board = MissiveWatch::BoardStatus();  // this town's board (1.5.0): a liaison says when new work is waiting
		int        bountySum = 0;
		const auto bounties = Bounties(bountySum);
		std::lock_guard l(g_lock);
		nlohmann::json j;
		j["registered"] = g_registered;
		// the player's bounties with the holds, and what this counter would charge to pay them all (1.5.0)
		{
			std::string where;
			for (auto& [f, g] : bounties) {
				const char* n = f->GetName();
				where += std::format("{}{} gold in {}", where.empty() ? "" : ", ", g, n && *n ? n : "a hold");
			}
			j["bounty"] = { { "total", bountySum }, { "where", where }, { "payTotal", bountySum + BountyFee(bountySum) } };
		}
		if (!board.is_null()) j["board"] = board;
		// the real fees, so a liaison quotes them instead of inventing a number
		j["registrationFee"] = g_cfg.fee;
		j["promotionFee"] = g_cfg.promotionFee;
		j["cardFee"] = g_cfg.cardFee;
		j["hasCard"] = hasCard;  // a liaison knows when the card is lost, and what a new one costs
		if (!g_registered) return GameText::Dump(j);
		j["rank"] = LetterStr(g_rank);
		if (g_hero.load()) j["hero"] = true;   // named Hero of the Guild (Guild Secrets): the AI mods' record line says so
		j["merit"] = g_merit;
		j["reputation"] = g_reputation;
		j["promotionReady"] = ReadyLocked();
		if (g_workAbove && g_rank < kRankCount - 1) j["workRank"] = LetterStr(g_rank + 1);  // work one rank above (MCM)
		if (g_rank < kRankCount - 1) {
			const int next = g_rank + 1;
			j["next"] = { { "rank", LetterStr(next) }, { "reputationShort", std::max(0, RepNeeded(next) - g_reputation) },
				{ "levelShort", std::max(0, MinLevel(next) - level) } };
		}
		int gold = 0, merit = 0, rep = 0;
		for (auto& r : g_reports) {
			gold += r.gold;
			merit += r.merit;
			rep += r.rep;
		}
		j["reportsWaiting"] = { { "count", g_reports.size() }, { "gold", gold }, { "merit", merit }, { "reputation", rep } };
		nlohmann::json done;
		for (int r = 0; r < 4; ++r) done[LetterStr(r)] = g_missives[r];
		j["missivesCompleted"] = done;
		j["trophiesCarried"] = { { "kinds", trophies.value("items", nlohmann::json::array()).size() }, { "merit", trophies.value("total", 0) } };
		constexpr const char* app[]{ "none", "I", "II", "III" };
		j["appraisal"] = app[std::clamp(g_appraisal.load(), 0, 3)];
		j["goldPaidOut"] = g_goldEarned;
		if (g_registeredDay >= 0.0f) j["daysSinceRegistration"] = static_cast<int>(Today() - g_registeredDay);
		auto& recent = j["recentEntries"] = nlohmann::json::array();
		for (std::size_t i = 0; i < g_history.size() && i < 4; ++i) recent.push_back(g_history[i].text);
		return GameText::Dump(j);
	}

	std::string Dump()
	{
		std::lock_guard l(g_lock);
		return std::format("registered={} rank={} merit={} reputation={} ready={} regMissive={} reports={} history={} appraisal={} training={}/{}/{} perks={} fee={} cap={}",
			g_registered, g_registered ? LetterStr(g_rank) : "-", g_merit, g_reputation, ReadyLocked(), g_regMissiveGiven,
			g_reports.size(), g_history.size(), g_appraisal.load(), g_training[0], g_training[1], g_training[2], g_perkPoints, g_cfg.fee, Letter(g_cfg.cap));
	}

	// ---- SkyrimNet actions: a Guild rep doing guild business in an AI conversation. Same paths (fees, eligibility) as
	// the dialogue; a non-liaison speaker is refused, so an action the AI picks by mistake does nothing.
	std::string ActionRegister(RE::Actor* a_liaison)
	{
		if (!Adventurers::IsLiaison(a_liaison)) return "not a Guild rep";
		if (Registered()) return "already registered";
		if (!GuildHall::Allows(GuildHall::Only::kRegistration, Adventurers::LiaisonCity(a_liaison))) return "refused: registration is the Guild Hall's";
		DoRegister();
		if (Registered()) GuildCard::Stamp(Adventurers::LiaisonCity(a_liaison));
		return Registered() ? "registered" : "not registered (fee)";
	}

	std::string ActionPromote(RE::Actor* a_liaison)
	{
		if (!Adventurers::IsLiaison(a_liaison)) return "not a Guild rep";
		if (!PromotionReady()) return "not eligible";
		if (!GuildHall::Allows(GuildHall::Only::kPromotion, Adventurers::LiaisonCity(a_liaison))) return "refused: promotion is the Guild Hall's";
		const int before = Rank();
		if (GuildHall::TrialsOn() && GuildHall::TrialQuest(before + 1)) {
			auto* q = GuildHall::TrialQuest(before + 1);
			const bool passed = q->IsRunning() && q->GetCurrentStageID() == 50;
			const bool underway = q->IsRunning() && q->GetCurrentStageID() >= 10 && q->GetCurrentStageID() < 50;
			DoPromote();
			return passed ? "the trial passed: promoting" : underway ? "the trial is under way with the Guild Master (Willem)" : "trial started: the player is to see the Guild Master (Willem)";
		}
		DoPromote();
		return Rank() > before ? "promoted" : "not promoted (fee)";
	}

	std::string ActionReports(RE::Actor* a_liaison)
	{
		if (!Adventurers::IsLiaison(a_liaison)) return "not a Guild rep";
		const auto msg = ClaimAll(Adventurers::LiaisonCity(a_liaison));
		Hud(msg);
		return msg;
	}

	std::string ActionReplaceCard(RE::Actor* a_liaison)
	{
		if (!Adventurers::IsLiaison(a_liaison)) return "not a Guild rep";
		if (!Registered()) return "not registered";
		const auto msg = GuildCard::Replace(Adventurers::LiaisonCity(a_liaison));
		if (!msg.empty()) Hud(msg);
		return msg;
	}

	void DebugRegister() { DoRegister(); }
	void DebugPromote() { DoPromote(); }
	void TrialPromote() { DoPromote(true); }

	// MCM > Debug: the rank the player's level alone gives (the highest whose level floor it meets, no registration
	// cap), with exactly the Reputation that rank starts at. For a character whose record no longer fits: a save
	// that joined late, a level overhaul, a tester.
	namespace
	{
		int RankForLevel(int a_level) { return FromLevel(a_level); }
	}

	void OnBandsChanged()
	{
		SKSE::GetTaskInterface()->AddTask([] {
			if (!RE::PlayerCharacter::GetSingleton()) return;
			SyncGlobals();     // "ready for promotion" may have changed
			SyncWanderers();   // their rank in the faction their greetings read
			if (Counter::IsOpen()) Counter::Refresh();
		});
	}

	bool SaveKeepsOldRankLevels() { return g_oldRankLevels.load(); }

	void NoticeRankLevelsKept()
	{
		// only for a save whose Guild record predates 1.4.0. Until 1.5.2 the MCM decided by the order its own events ran
		// in, and on a new game Skyrim's double OnInit could run its version step first: "rank levels kept" on a new game.
		if (!g_oldRankLevels) {
			SKSE::log::info("Guild: the MCM asked for the 'rank levels kept' notice, but this game is not a save from before 1.4.0 - not shown");
			return;
		}
		SKSE::log::info("Guild: a save from before 1.4.0 - rank S stays at level {} here (new games: {})", GetSLevel(), DefaultSLevel());
		PrismaToast::Show(Loc::T("$AG_Toast_BandsKept", "RANK LEVELS KEPT"),
			Loc::F("$AG_Toast_BandsKeptSub", "Rank S stays at level {} in this game · new games use {} · change it in the MCM", GetSLevel(), DefaultSLevel()));
	}

	std::string RankResetText()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		std::lock_guard l(g_lock);
		if (!g_registered || !pc) return Loc::T("$AG_RankReset_NotRegistered", "You are not registered with the Adventurers Guild. Register at any hold capital's inn first.");
		const int level = pc->GetLevel(), rank = RankForLevel(level);
		return Loc::F("$AG_RankReset_Confirm", "You are level {}. This sets your guild rank to {} and your Reputation to {}, replacing rank {} and {} Reputation. Merit, Appraisal and training are not touched. Continue?",
			level, Letter(rank), RepNeeded(rank), Letter(g_rank), g_reputation);
	}

	std::string RecalculateRank()
	{
		auto* pc = RE::PlayerCharacter::GetSingleton();
		int   level, rank, rep;
		{
			std::lock_guard l(g_lock);
			if (!g_registered || !pc) return Loc::T("$AG_RankReset_NotRegistered", "You are not registered with the Adventurers Guild. Register at any hold capital's inn first.");
			level = pc->GetLevel();
			rank = RankForLevel(level);
			rep = RepNeeded(rank);
			g_rank = rank;
			g_reputation = rep;
			g_repCarry = 0.0f;
			LogLocked(Loc::F("$AG_Log_RankReset", "Guild record set from level {}: Rank {}, {} Reputation.", level, Letter(rank), rep), false);
		}
		SyncGlobals();
		GuildCard::Sync(false);  // the card carries the rank
		Counter::Refresh();
		SendModEvent("AG_RankChanged", LetterStr(rank), static_cast<float>(rank));
		SKSE::log::info("Guild: rank recalculated from level {} - rank {}, reputation {}", level, Letter(rank), rep);
		return Loc::F("$AG_RankReset_Done", "Level {}: you are now Rank {} with {} Reputation.", level, Letter(rank), rep);
	}

	// ---- the console command "ag" (Console.cpp) ----
	// A member's Merit, Reputation or rank set outright, from the console. Each leaves a line in the records ("Guild records
	// amended: ..."), which reaches the liaisons' ledger and CHIM's news like any other line.

	bool SetMerit(int a_value)
	{
		int value;
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return false;
			value = g_merit = std::max(0, a_value);
			LogLocked(Loc::F("$AG_Log_ConsoleSet", "Guild records amended: {} set to {}.", Loc::T("$AG_Console_StatMerit", "Merit"), value));
		}
		SKSE::log::info("Guild: merit set to {} (console)", value);
		SyncGlobals();
		Counter::Refresh();
		return true;
	}

	bool SetReputation(int a_value)
	{
		int value;
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return false;
			value = g_reputation = std::max(0, a_value);
			LogLocked(Loc::F("$AG_Log_ConsoleSet", "Guild records amended: {} set to {}.", Loc::T("$AG_Console_StatRep", "Reputation"), value));
		}
		SKSE::log::info("Guild: reputation set to {} (console)", value);
		SyncGlobals();  // "ready for promotion" follows it
		Counter::Refresh();
		return true;
	}

	// As the MCM's rank recalculation does, and what a promotion sets going: the card, the boards' work for the new rank (and
	// postings above a lowered one taken down), rank S's quest.
	bool SetRank(int a_rank)
	{
		int rank, was;
		{
			std::lock_guard l(g_lock);
			if (!g_registered) return false;
			was = g_rank;
			rank = g_rank = std::clamp(a_rank, 0, kRankCount - 1);
			LogLocked(Loc::F("$AG_Log_ConsoleSet", "Guild records amended: {} set to {}.", Loc::T("$AG_Console_StatRank", "Rank"), Letter(rank)));
		}
		SKSE::log::info("Guild: rank set to {} (console; was {})", Letter(rank), Letter(was));
		SyncGlobals();
		GuildCard::Sync(false);  // the card carries the rank
		Counter::Refresh();
		SendModEvent("AG_RankChanged", LetterStr(rank), static_cast<float>(rank));
		if (rank < was) {
			MissiveWatch::WithdrawAboveRank();
			NoticeWatch::WithdrawAboveRank();
		}
		if (rank != was) MissiveWatch::MakeBoardsDue("rank set from the console");
		if (rank == kRankCount - 1) StartGuildSecrets("rank set to S from the console");
		return true;
	}

	void DebugSetRank(int a_rank)
	{
		{
			std::lock_guard l(g_lock);
			g_registered = a_rank >= 0;
			g_rank = std::clamp(a_rank, -1, kRankCount - 1);
		}
		SyncGlobals();
	}

	void DebugReset()
	{
		Reset();
		SyncGlobals();
	}

	int MissiveMerit(int a_rank)
	{
		std::lock_guard l(g_lock);
		return (a_rank >= 0 && a_rank < kRankCount) ? g_cfg.missiveMerit[a_rank] : 0;
	}

	int MissiveRep(int a_rank) { return (a_rank >= 0 && a_rank < kRankCount) ? g_cfg.missiveRep[a_rank] : 0; }
	int DungeonRep(int a_rank) { return (a_rank >= 0 && a_rank < kRankCount) ? g_cfg.dungeonRep[a_rank] : 0; }
	KillRewards Kills() { std::lock_guard l(g_lock); return g_cfg.kills; }
	int DungeonMerit(int a_rank) { return (a_rank >= 0 && a_rank < kRankCount) ? g_cfg.dungeonMerit[a_rank] : 0; }
	int DungeonGold(int a_rank) { return (a_rank >= 0 && a_rank < kRankCount) ? g_cfg.dungeonGold[a_rank] : 0; }
	int IntelMerit(int a_rank) { return (a_rank >= 0 && a_rank < kRankCount) ? g_cfg.intelMerit[a_rank] : 0; }
}
