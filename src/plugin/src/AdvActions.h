// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild
#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>

// The random adventurers' SkyrimNet and CHIM actions (2.0, the adventurers expansion): what the player may ask of them in
// the menu, their AI may do in a conversation, offered only while the menu would offer it. Join the player (Recruit.cpp's
// "Want to join me?"), trade ("Have anything to trade?"), and a party leader's tag-along: the job asked for, taking the
// player along after declining, the player leading the walk, the job abandoned (TagAlong.cpp). Their roll (recruiting's
// answer, the job's) is not a gate: an AI whose roll said no is offered the action under another name, whose description
// says so, and may still be talked round.
// SkyrimNet reads what each nearby adventurer may do through four decorators of ours (PublicRegisterDecorator), in its
// actions' eligibility rules (adventurersguild.skyrimnet/actions/AG_Adv*.yaml), answered in words (AdvActions.cpp: why):
//   ag_adv_join   none: not now; agrees_free, agrees_fee: their answer is yes; refused_free, refused_fee: no (or said)
//   ag_adv_trade  yes: trades now; no
//   ag_adv_job    none: no job to ask for; has_job: their roll gave them one; could_find: it did not, but a dungeon is in reach
//   ag_adv_tag    none; declined: a declined party's leader who may still take the player along; walking: the leader on the
//                 walk (the player may lead, or abandon); job_under_way: the job under way past the walk (abandon only)
// The callbacks run on SkyrimNet's threads: they read a snapshot the five-second beat keeps, by FormID, and touch no game
// object. CHIM reads the same snapshot in ChimData's list of the people near the player ("adv").
namespace AG::AdvActions
{
	bool AiPresent();  // SkyrimNet (its DLL) or CHIM (AIAgent.esp) is installed: the rolls are made as the player comes near
	void Install();    // at kDataLoaded, after PetitionWatch: the decorators, with SkyrimNet
	void Beat();       // on the five-second beat, after Recruit's and TagAlong's: the snapshot of the adventurers near the player
	nlohmann::json ChimOf(RE::Actor* a_actor);   // the snapshot's entry for CHIM ({join, trade, job, tag}), null when none
	// one of the actions, by SkyrimNet's Papyrus fragment (AG_SkyrimNetActions) or CHIM's command (AGChim): "Join", "Trade",
	// "Offer", "Rejoin", "Lead", "Abandon". Checked again now, as the menu would; returns what is done ("trading" for the
	// trade: the Papyrus caller opens the wares), or "refused: why"
	std::string Act(RE::Actor* a_actor, std::string_view a_what);
	std::string Describe();   // DevBench: the snapshot
}
