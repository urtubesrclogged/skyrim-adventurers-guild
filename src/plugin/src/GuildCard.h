// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#pragma once

// The physical Guild Card (1.2.0): a note in the player's inventory (AG_GuildCard, 0x81A). Reading it opens the
// counter window showing the Guild Card page only, anywhere in the world - rank, progress and career without a trip to
// a hold capital. It is the card the innkeepers have always handed over in their lines ("Here's your guild card",
// "I've updated your guild card"): registration issues it, promotion renames it to the new rank.
//
// No script and no quest: the read is seen as the Book Menu opening on this book (engine event + BookMenu's target),
// the menu is closed again, and the card opens once the menus it was read from are gone.
namespace AG::GuildCard
{
	void Install();  // at kDataLoaded: find the record, watch the Book Menu
	void CheckArt();  // the first game loaded, game thread: art that will not load falls back to the game's note

	// The card is named for the player's current rank, and the FIRST one is free: handed over at registration, or to a
	// member from before 1.2.0 when their save loads. After that a missing card (sold, dropped, left in a chest) is
	// not given again here: Replace() sells a new one (a liaison's dialogue line). Game thread. a_announce: say so on the HUD when
	// one is handed over (not during a load screen).
	void Sync(bool a_announce);

	bool        Has();      // the player carries a card
	// The seal a card carries is the region's that issued it: Stamp() at registration and at a replacement, with the
	// liaison's city ("Raven Rock" is Morrowind's; anywhere else, and every card from before 1.4.0, Skyrim's).
	void        Stamp(const std::string& a_city);
	std::string IssuedAt();                         // the counter city that issued the card in hand ("" on a save from before 1.5.0)
	void        SetIssuedAt(const std::string& a_city);  // co-save
	std::string Seal();                           // "" (Skyrim) or "morrowind": the page's tex/seal_<name>.png
	void        SetSeal(const std::string& a_seal);  // co-save
	std::string Replace(const std::string& a_city = {});  // a liaison hands over a new card for Guild::CardFee() gold; the line for the HUD

	// Hold stamps (1.5.0): a hold's crest, inked on the card at that hold's counter once the member has handed in the
	// reports of Guild::StampDungeons() dungeons cleared in the hold (at any counter). Whether a stamp is EARNED is never stored: it is counted from the
	// record of cleared dungeons each time (Dungeons::ClearedIn). What is stored is what is ON THIS CARD, in the order
	// it was stamped: a replacement card starts with none and is stamped again counter by counter.
	std::vector<std::string> HoldStamps();                         // counter cities, in the order stamped
	void SetHoldStamps(std::vector<std::string> a_cities);         // co-save
	// Holds that have EVER stamped a card of this player's (never cleared: a replacement card does not make a hold's
	// stamp a first again). The first time is when she adds a word about the merchants.
	bool EverStamped(const std::string& a_city);
	std::vector<std::string> EverStampedList();                    // co-save
	void SetEverStamped(std::vector<std::string> a_cities);        // co-save
	bool CollectHoldStamp(const std::string& a_city, bool a_force = false);  // at that city's counter: stamps the card if earned (a_force: earned or not) and not there yet
	std::string DebugStampAllHolds();                              // DevBench: every one of the nine holds' stamps missing from the card in hand, as if earned
	std::string StampFile(const std::string& a_city);              // "Raven Rock" -> "ravenrock": the page's tex/skin/stamp_<name>.png
	// The nine holds' stamps by hold (2.0, the hall's quest "Guild Secrets"): hold i is 0 Whiterun, 1 Solitude, 2 Windhelm,
	// 3 Riften, 4 Markarth, 5 Falkreath, 6 Morthal, 7 Dawnstar, 8 Winterhold, by its counter city. Raven Rock is no hold of
	// Skyrim's: -1. A stamp landing on the card sends the mod event "AG_HoldStamped" (numArg = the hold's index).
	int  HoldIndex(const std::string& a_city);
	int  HoldStampMask();         // bit i set while the card in hand carries hold i's stamp
	// bit i set while no one is left alive to stamp hold i's card (Adventurers::NoOneToStamp): Guild Secrets asks no
	// stamp of that hold, and once it is earned the Guild Hall's clerk on duty stamps it on request
	int  NoStamperMask();
	std::vector<std::string> HallStampsDue();  // those holds' stamps earned and not on the card in hand (empty without a card)
	int  StampAtHall();                         // the clerk's "Of course.": puts every one of them on the card; how many
	// On the five-second beat: keeps the hall plugin's AGHallStampRestGlobal (0x9F60, the clerks' choice) to whether any is
	// due, and when the holds with no one left change, sends the mod event "AG_HoldNoStamper" (strArg the cities, numArg
	// the mask) and syncs Guild Secrets (SyncAllStampsGlobal).
	void WatchNoStampers();
	// The hall plugin's AGHallAllStampsGlobal (0x9C01): 1 while the card in hand carries all nine (a hold with no one left
	// to stamp it counting as stamped), else 0. Kept on every game
	// load and whenever the card's stamps change; nothing without the hall's plugin (or a hall built before that global).
	void SyncAllStampsGlobal();
	// Guild Secrets' nine stamp objectives (11-19) say what each missing stamp still needs: how many more dungeon reports
	// from the hold, or the inn whose counter stamps it once earned. A stamped hold keeps the plugin's own text. Set on the
	// game's thread; called with SyncAllStampsGlobal (load, a stamp, a new card) and after reports are handed in.
	void SyncSecretsObjectives();

	// MCM: a key that opens the card (a book cannot be favourited). SkyUI key code, 0 or less = none (the default).
	void SetHotkey(int a_key);
	void Toggle();  // what the key does: open the card in the world, or close it (also the VRIK gesture action)
	int  Hotkey();

	// co-save (Guild.cpp): the free first card has been handed over
	bool Issued();
	void SetIssued(bool a_issued);
}
