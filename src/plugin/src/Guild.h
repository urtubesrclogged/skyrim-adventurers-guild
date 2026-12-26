// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#pragma once

#include <nlohmann/json.hpp>

// The player's standing with the Adventurers Guild: registration, earned guild rank, Merit and
// Reputation, promotion at any innkeeper, the registration missive, and the co-save.
//
// Two currencies. Merit is spent on guild services (intel, Appraisal, training). Reputation is standing:
// promotion reads it and nothing spends it. Each reward sets its own amount of each (guild.json):
// trophies pay Merit only, kills Reputation only, missives and dungeon reports both.
namespace AG::Guild
{
	void LoadConfig();          // guild.json (also re-run by AG_Native.ReloadConfig)
	void Register();            // at kDataLoaded: resolve our forms, register event sinks
	void SetupSerialization();  // at plugin load
	void OnGameLoaded();        // kPostLoadGame / kNewGame
	void RevertState();         // what the co-save's revert does, for a game begun with no SKSE message (coc at the main menu)

	bool Registered();
	int  Rank();                // 0..5, -1 when not registered
	int  WorkRank();            // the highest rank of work the player may take: Rank(), one above with WorkAbove(); -1 when not registered
	int  Merit();
	int  Reputation();
	bool PromotionReady();

	// Reputation for kills, by the victim's threat rank (guild.json "kills").
	struct KillRewards
	{
		std::array<float, 6> rep{ 0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
		float                bossMultiplier{ 5.0f };  // victim placed as a Boss (location ref type)
		float                largeMultiplier{ 2.0f };       // race size Large: centurions, cave bears, atronachs
		float                extraLargeMultiplier{ 5.0f };  // race size Extra Large: dragons, giants, mammoths
		float                followerShare{ 0.5f };   // killed by a follower or the player's summon
		float                assistShare{ 0.5f };     // someone else finished a foe your side hit recently
		float                assistSeconds{ 30.0f };
	};

	void AddMerit(int a_amount, std::string_view a_why);            // Merit only, HUD line
	void AddReputation(float a_amount, std::string_view a_why);     // Reputation only, silent; fractions carry
	void LoseReputation(int a_amount, const std::string& a_why, bool a_notice);  // Reputation taken away, never below 0 (a_notice: the HUD line and toast)
	void AddReward(int a_merit, int a_rep, std::string_view a_why);  // both, one HUD line
	KillRewards Kills();
	int  MissiveMerit(int a_rank);  // guild.json missiveMerit, 0 if unset
	int  MissiveRep(int a_rank);    // guild.json missiveRep
	int  DungeonRep(int a_rank);    // guild.json dungeonRep
	int  DungeonMerit(int a_rank);  // guild.json dungeonMerit, by the dungeon's threat rank
	int  DungeonGold(int a_rank);   // guild.json dungeonGold
	int  IntelMerit(int a_rank);    // guild.json intelMerit: price of a dungeon's location, by its threat rank
	void OnMissiveCompleted(int a_rank, std::string_view a_title);  // tally + record + a report to hand in
	void OnNoticeCompleted(int a_rank, std::string_view a_title);   // the same for a Notice Board quest (NoticeWatch)
	void OnPetitionCompleted(int a_rank, std::string_view a_title); // ... and for a townsperson's request seen through (PetitionWatch)
	void OnBountyCompleted(int a_rank, std::string_view a_title);   // ... and for a Jarl's bounty the hold has paid (BountyWatch)

	// Reports: rewards earned in the field (missives, dungeon clears) that wait to be claimed at a counter.
	// a_key: for a cleared dungeon, the dungeon (Adventurers::StableKey), so that handing the report in counts toward its hold's stamp
	void        AddReport(std::string a_kind, std::string a_title, std::string a_detail, int a_gold, int a_merit, int a_rep, std::string a_key = {});
	// Pays every report; returns a status line. a_city: the counter they are handed in at ("" when not at one): a hold
	// stamp these reports earn is put on the card at once if it is that counter's, and otherwise announced.
	std::string ClaimAll(const std::string& a_city = {});
	std::string PayBounties();  // the counter's Pay off all bounties (Services)
	std::string BuyService(const std::string& a_id);  // returns a status line
	// Guild Wares (1.6.0): buys and makes a ware of this tier, and shows it coming out of its strongbox (PrismaToast)
	std::string BuyWare(int a_tier);
	nlohmann::json CounterData();                    // everything the counter window shows
	void SyncGlobals();         // AG_PlayerRankGlobal / AG_RegisteredGlobal / AG_PromotionReadyGlobal

	// Missives board trigger (walked into by the player) -> registration missive when unregistered
	void OnBoardApproached();

	// Passive Guild skills bought with Merit (see Shop): Appraisal tier 0..3 and training steps per stat.
	int   AppraisalLevel();                     // lock-free; read by the name hook every frame
	void  SetAppraisalLevel(int a_tier);
	int   TrainingSteps(int a_stat);            // 0 = Health, 1 = Stamina, 2 = Magicka
	void  AddTrainingStep(int a_stat);
	int   PerkPointsBought();                   // perk training (1.6.0): points bought at the counter
	void  AddPerkPoint();                       // counts one and gives it (vanilla Game.AddPerkPoints)
	bool  TrySpendMerit(int a_cost, std::string_view a_record);  // false if not enough; logs a_record
	void  AddGold(int a_amount);
	// Guild Augments (shop.json): one at a time, until a game time. The ability is the ESP's (0xCC0 + index).
	bool  HasAugmentSpell(int a_index);
	void  SetAugment(int a_index, float a_days);
	void  ApplyAbilities();                     // perks/abilities to match Appraisal + training (idempotent)
	// Hero of the Guild (2.0, the hall's quest "Guild Secrets", AG_Native.MakeHero): the player stays rank S to the engine
	// with this flag set (co-save). The card shows SS, the blessing "Hero of the Guild" (AG_Ab_HeroOfTheGuild) is on the
	// player, and the Heroic Guild Box is offered, the first one free. MakeHero is idempotent: the notice only the first time.
	bool  IsHero();
	int   HeroYear();                           // the year (4E) the player was named Hero (the Heroes plaque); 0 if not a Hero. A Hero
	                                            // from a save before it was kept: the year it is first asked for, kept from then on
	void  MakeHero();
	bool  HeroBoxFree();                        // a Hero who has not yet had the free first Heroic box
	// "Prepare to Uninstall" (MCM): take back every ability, perk and item of ours and stay dormant; Cancel undoes it
	bool Dormant();
	// What this save said about the Guild. Taking a posted job down cannot be undone, so it is only done on the
	// word of a save that was read whole: kNone (a new game, a save this mod was never in, or one whose SKSE
	// co-save is gone) does not do it at load, and kBroken (the record was there and could not be read) never does.
	enum class SaveData { kNone, kClean, kBroken };
	SaveData SaveState();
	std::string PrepareUninstall();
	void        OnBandsChanged();        // the level of rank S moved (MCM): what depends on it is brought up to date
	void        NoticeRankLevelsKept();  // once, on a save from before 1.4.0: its rank levels stay as they were
	bool        SaveKeepsOldRankLevels();  // the loaded save's Guild record predates 1.4.0 (false on a new game)
	std::string RankResetText();    // MCM > Debug: what recalculating the rank from the player's level would do
	std::string RecalculateRank();  // ... and doing it: rank by level alone, Reputation at that rank's start
	std::string CancelUninstall();

	std::string Dump();

	// SkyrimNet actions (AG_SkyrimNetActions -> AG_Native): a Guild rep registering, promoting or taking reports in an
	// AI conversation. Same fees and checks as the dialogue; refused for anyone but a liaison. Return a short status.
	std::string ActionRegister(RE::Actor* a_liaison);
	std::string ActionPromote(RE::Actor* a_liaison);
	std::string ActionReports(RE::Actor* a_liaison);
	std::string ActionReplaceCard(RE::Actor* a_liaison);  // a new guild card for the fee, as the dialogue line does

	// SkyrimNet and other listeners: an SKSE mod event from the player ("AG_DungeonCleared", name, rank...).
	// AG_SkyrimNetInit turns these into remembered events; nothing depends on anyone listening.
	void Notify(const char* a_event, const std::string& a_str, float a_num);

	// For other modules (Party): the in-game day (Calendar days passed), a line in the Records log, and taking a fee
	// from the player (false, and nothing taken, if they cannot pay; a HUD line when paid).
	float Day();
	// career record (Guild Card): a foe credited to the player's side, trophies handed in
	void  CountKill(bool a_big);
	void  CountTrophies(int a_count);
	void  Record(std::string a_text);
	bool  PayGold(int a_amount);
	// The gold the player carries: Gold001 counted in the pack. Never pc->GetGoldAmount(), which goes through the
	// game's default object Gold and crashes when a plugin has left that empty (1.5.1).
	int   Gold();
	// Successor liaisons (Ysolda once she has the Bannered Mare) join AG_GuildLiaisonFaction: their dialogue and the
	// SkyrimNet actions wait for it. Called on load and a few seconds after a liaison dies. Game thread.
	void  SyncSuccessors();
	// Conduct (1.3.0): a bounty rising in a hold costs Reputation and any bounty holds promotion back; a taken
	// missive given up costs a share of what it would have paid. No rank is ever taken away.
	void  ConductTick();                                              // every few seconds, game thread
	void  OnMissiveAbandoned(int a_rank, std::string_view a_title);
	// A non-violent bounty the game adds in the next half minute is taken back, at no Reputation cost: one the player did
	// not earn (a Missives ledger of a job never taken raises a theft alarm). Game thread.
	void  ExcuseBounty(std::string_view a_why);
	int   CardFee();                            // gold for a replacement guild card
	int   RegistrationFee();                    // gold to register (the player, or a follower registered by hand)
	void  RegistrationRouteChanged();           // MCM > Guild Hall > Registration changed: the running quest's objective follows
	void  MarkRegistrationHall();               // the Guild Hall's map marker: on the map and objective 20's target, if the quest sends the player there
	// Hold stamps: the two marks dialogue conditions read, set again for the liaisons and stamp keepers that are loaded.
	// Cheap; run on the five-second beat and whenever what it depends on has just changed.
	void  SyncStampMarks();
	int   ReputationFor(int a_rank);            // the Reputation a rank asks for in this game (guild.json x the MCM's percent)
	int   RepScale();                           // MCM > System > Reputation for ranks: percent, 50..200 (per save)
	int   RepScaleDefault();
	void  SetRepScale(int a_percent);
	bool  WorkAbove();                          // MCM > System > Work one rank above (per save)
	bool  WorkAboveDefault();                   // [System] TakeWorkAbove in the ini: a new game's, and a save's from before it
	void  SetWorkAbove(bool a_on);              // the rank gates follow at once; turned off, postings above the rank come down
	int   CardReturnReputation();               // Reputation for another adventurer's card brought back (guild.json)
	float CardReplaceDays();                    // game days until a member whose card is gone has a replacement
	int   StampDungeons();                      // dungeons to clear in a hold for its stamp on the Guild Card (guild.json)
	std::string CityName(const std::string& a_city);  // a counter's city in the player's language ($AG_City_<Name>)
	// The player's page of the Guild ledger, compact JSON for SkyrimNet (liaisons read it; see ag_player()).
	std::string LedgerJson();

	// The console command "ag" (Console.cpp): a stat set outright, with a line in the records. False, and nothing changed,
	// when the player is not registered. Values below 0 are 0; a rank is 0 (E) to 5 (S), and Reputation is left as it is.
	bool SetMerit(int a_value);
	bool SetReputation(int a_value);
	bool SetRank(int a_rank);

	// dev/test (DevBench)
	void DebugRegister();
	void DebugPromote();
	void TrialPromote();   // the promotion trial's end (AG_Native.TrialPromote): promoted, no fee
	void DebugSetRank(int a_rank);
	void DebugReset();
}
