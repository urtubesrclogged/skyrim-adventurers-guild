// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

// Visiting adventurers (2.0, tools/hall-private/plans/visiting-adventurers.md): while the player is in the Guild Hall,
// adventurers (most alone, some a party of two to four) come in at the front door: two to four visits in the morning for
// the Guild Board and the counter, two to four through the day (board, counter, a meal, the tavern), and four to six of
// an evening, mostly for the tavern, gone by about midnight. One alone or one party counts as one visit; at most two
// parties and twelve people at once (Random Adventurers and Random Adventuring Parties scale these).
// Made fresh each visit from the hall's AGHallVisitor (vanilla's road adventurers under the name "Adventurer") and
// deleted when they have gone out or the player has left the hall; nothing about them is kept in the save.
// Vanilla's analogue is the Courier (WICourier): he exists only where the player is, and is taken away out of sight.
namespace AG::Visitors
{
	void Tick();                             // on the five-second beat (Party::Register), on the game thread
	void SetEnabled(bool a_on);              // the old on/off switch (saves made before the two settings below): 100% or none
	void SetPercent(int a_percent);          // MCM Random Adventurers, 0-200: how many come at the hall and on the road, and how often
	void SetPartyPercent(int a_percent);     // MCM Random Adventuring Parties, 0-100: the share of groups that are a party
	int  Percent();
	int  Active();                           // visitors in the hall now
	std::vector<std::pair<RE::Actor*, int>> InHall();   // the living visitors in the visit's care, each with their step (StaffLines.cpp)
	int  Visit(int a_count);                 // DevBench/console: bring a visitor (1) or a party (2-4) in now; the count made
	void SendAllOut();                       // DevBench/console: every visitor to the way out
	bool IsVisitor(RE::Actor* a_actor);      // in the hall's visitor faction (a wandering adventurer whatever a Real Names mod calls them)
	int  Temper(RE::Actor* a_actor);         // 0 Friendly, 1 Coin-minded, 2 Arrogant, 3 Brute; -1 none
	std::string Brief(RE::Actor* a_actor);   // for the log: "level 30 rank C, Arrogant, trades C's wares"
	bool Trades(RE::Actor* a_actor);         // in the vendor faction of their rank (the menu's "Have anything to trade?"; never a Brute), while trade is on
	// MCM > NPC Adventurers > Trade (2.0), on by default: off, no adventurer trades with the player (the menu's question,
	// the hall's AGAdvTradeOn global; the AI's, Trades)
	void SetTradeOn(bool a_on);
	bool TradeOn();
	void DebugForceTemper(int a_temper);     // DevBench: the next adventurers made take this temperament (-1: rolled again)
	void DebugSetTemper(RE::Actor* a_actor, int a_temper);  // DevBench: this one's temperament (and trading with it)
	bool VoiceFits(RE::Actor* a_actor, int a_temper);        // a_actor's voice has lines for that temperament (one it may roll)
	std::string DebugDescribe();             // DevBench: every loaded random adventurer: level, rank, voice, temperament, trading, party
	void OnGameLoaded();                     // visitors a save holds outside the hall are taken away

	// shared with the road's adventurers (Roads.cpp), who are the same adventurer on another errand
	// made at a_at: persistent (kept in memory until taken away, wherever he walks), in the visitor faction, area spells gone,
	// his level drawn from the rank band at or below a_maxRank and at or above a_minRank (0 E .. 4 A; a party's crew is at or
	// below its leader); none without the hall's records
	RE::Actor* Make(RE::TESObjectREFR* a_at, int a_maxRank = 4, int a_minRank = 0);
	int        PartyPercent();                           // of the visits and the road's groups, the share (0-100) that are a party
	void       ApplyElfVoices();                          // at load: the High Elf adventurer kinds speak FemaleElfHaughty / MaleElfHaughty
	// taken away (an adventurer or the marker he was made at): disabled once nothing holds it (WaitsOn); an actor is deleted
	// at the next load, an object on a later beat. Discard: as Unmake, a named party's too (deleted, not taken off the stage):
	// its own crew leaving, a dead recruit; and an object of ours already disabled (a hall piece, the board, the map marker),
	// deleted on a later beat
	void       Unmake(RE::TESObjectREFR* a_ref);
	void       Discard(RE::TESObjectREFR* a_ref);
	std::string WaitsOn(RE::TESObjectREFR* a_ref);       // what keeps a_ref from being disabled now ("" when nothing): a loading screen, no cell (a temporary one), a fight, a conversation, another's package aimed at it
	// the same for a reference its caller holds (a script's property or alias keeps it in memory): one in no cell and not
	// drawn (its cell unloaded) waits on nothing for that, as vanilla's scripts disable such actors. A persistent reference
	// is held so by the engine: WaitsOn treats it this way too
	std::string WaitsOnHeld(RE::TESObjectREFR* a_ref);
	std::string DebugDoomed();                           // DevBench: the list, and what each waits on
	void       LoadingDone();                            // a loading screen closed: nothing is disabled or deleted for the next few seconds
	bool       IsSettled();
	std::string OwnNameOf(RE::Actor* a_actor);           // their own name as shown (a names mod's, or one AG gave), "" when only their record's                              // no loading screen up, and the few seconds after one closed are past
	void       SetStepOf(RE::Actor* a_actor, int a_step);  // the step faction's rank (it picks the package), AI re-evaluated
	int        StepOf(RE::Actor* a_actor);               // -1 when not on a step
	// the challenge (Challenge.cpp): a visit's party, its leader first (empty when a_actor is no visitor in the hall); and a
	// visitor held: out of the visit's care, so the hall's beat neither takes them up again nor takes them away when the
	// player leaves the hall (they step outside with the player), until let go
	std::vector<RE::Actor*> GroupOf(RE::Actor* a_actor);
	void                    Hold(RE::Actor* a_actor);
	void                    Unhold(RE::Actor* a_actor);
	bool                    Held(RE::Actor* a_actor);   // held now: GroupOf no longer knows their party
	// recruiting (Recruit.cpp): one who has joined the player is no visitor any more: out of the visit's care and the held
	// list (taken away with Unmake once AG's recruit has taken their place)
	void                    Forget(RE::Actor* a_actor);
	void                    LeaveParty(RE::Actor* a_actor);   // out of their random party (its leader stays its leader, away)
	// left their random party themselves (joined the player): out of it; one who led it hands the lead to the highest in rank
	// of the rest, a party with nobody else left is gone
	void                    QuitParty(RE::Actor* a_actor);

	// with the player through another mod: never taken away by AG. A companion is the player's teammate (SeverActions'
	// SetCompanion, a follower framework) or on SeverActions' companion roster; one walking along is led, parked or walked
	// by SeverActions without the roster, or (a_packages) runs another mod's package aimed at the player (SkyrimNet's
	// AccompanyTarget). Only an adventurer made at run time; AG's own recruit records never. SeverActions is asked through
	// its native API (SAAPI_GetBusyReasons), nothing without SeverActionsNative.dll, and only on the game thread
	enum class With : int { kNo = 0, kAlong = 1, kCompanion = 2 };
	With WithPlayer(RE::Actor* a_actor, bool a_packages = true);
	// SeverActions' busy bits for a_actor (0 without SeverActions): 1 led, 2 waiting, 4 travelling, 256 home or schedule,
	// 1024 companion roster, ... (SeverActions' NATIVE_API.md). Asked on the game thread only: 0 on any other
	std::uint32_t SeverBusy(RE::Actor* a_actor);
	// one WithPlayer finds with the player: on a step no package has (the hall's visit and Adopt leave them be), handed to
	// Recruit, which watches them until the other mod lets go of them
	void LetGo(RE::Actor* a_actor, With a_with);
	// a named party's member placed or off the stage: the Guild no longer their crime faction (the hall visit gave it them)
	void NoGuildCrimes(RE::Actor* a_actor);
	// the random adventurer a recruit record has just replaced (Recruit's swap): taken away whatever WithPlayer says
	void UnmakeReplaced(RE::TESObjectREFR* a_ref);

	// Random parties' names (tools/hall-private/plans/random-party-identity.md). Every party of two to four made here or on
	// the road (Roads.cpp, and so the tag-along's and the party in trouble's) draws a name once, as it is made: "the
	// <Place> <Band>" or "<Leader>'s <Band>" (PartyName.h). Kept while any of its members is about (one taken away with
	// Unmake leaves it), and in the co-save (Guild.cpp's record): a load gives each party back its name, slot and leader, for
	// the members still in the world. One alone has no party and no name.
	nlohmann::json SaveBands();
	void           LoadBands(const nlohmann::json& a_j);   // read before OnGameLoaded, which rebuilds the parties from it
	void           RevertBands();
	// what is being taken away (FormIDs), in the co-save: OnGameLoaded deletes the actors of it disabled, the rest goes on
	nlohmann::json SaveDoomed();
	void           LoadDoomed(const nlohmann::json& a_j);
	void           RevertDoomed();
	void NameParty(const std::vector<RE::Actor*>& a_party);
	void NamePartyAs(const std::vector<RE::Actor*>& a_party, const std::string& a_name);  // a named party (NamedParties.cpp): its own name
	int  DrawLevel(int a_maxRank, int a_minRank = 0);
	int  RollTemperFor(RE::Actor* a_actor);                  // a temperament rolled by a_actor's voice, as any adventurer's (-1: none for that voice)       // a level drawn from the rank band, at most a_maxRank (a named party's crew)  // a_party[0] the leader; nothing for fewer than two
	void LeadParty(RE::Actor* a_actor);                      // a_actor leads their party from now (its leader dead; one taken away stays its leader)
	struct PartyInfo
	{
		std::string name;  // "" in no random party
		bool        leads = false;
	};
	PartyInfo PartyOf(RE::Actor* a_actor);  // any thread
	bool      LeadsParty(RE::Actor* a_actor);  // any thread: the name hook asks it for every adventurer's name it shows
	// SkyrimNet (SkyrimNetData): a party's slot, 0 .. kPartySlots - 1, kept while it lasts (a new party takes the slot after the
	// last one taken, so a slot just freed is not given again at once: SkyrimNet holds a faction rank for up to a minute).
	// The actor's rank in AG_SkyrimNetPartyFaction is kPartyTieLeads + slot for its leader, kPartyTieMember + slot for the
	// others (-1 in none: Party::SkyrimNetTie keeps its own ranks below kPartyTieLeads); state.json "bands" lists the
	// parties by slot, each {name, leader, members} ("" name: a free slot)
	constexpr int  kPartySlots = 14, kPartyTieLeads = 100, kPartyTieMember = kPartyTieLeads + kPartySlots;
	int            PartyTie(RE::Actor* a_actor);
	nlohmann::json PartiesJson();
	nlohmann::json PartyJson(RE::Actor* a_actor);  // CHIM (ChimData): {name, leads, leader, members} of a_actor's party, or null
}
