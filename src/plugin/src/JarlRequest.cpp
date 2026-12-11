// Adventurers Guild - Copyright (C) 2026 urtubesrclogged
// SPDX-License-Identifier: GPL-3.0-or-later
// Free software under the GNU GPL v3 or later, with the additional permissions in EXCEPTIONS.md. NO WARRANTY.
// See LICENSE and EXCEPTIONS.md at the repository root: https://github.com/urtubesrclogged/skyrim-adventurers-guild

#include "JarlRequest.h"

#include "hall/hall.h"

// Before the Storm (MQ102): the council scene in Dragonsreach (MQ102DragonsreachScene2) ends with Balgruuf ordering a
// detachment to Riverwood. With the Guild Hall standing next to Riverwood, he sends word to the Guild instead: the scene's
// one action that says "Irileth, send a detachment to Riverwood at once." (topic 0D50BD) is pointed at the hall's
// AGHallJarlOrderTopic. The rest of the scene, Irileth's "Yes, my Jarl." included, plays as it always did.
// Only at the Riverwood site (the installed hall's place 1): with the hall at another site, or none, the scene stays vanilla.
//
// Done in memory at load, like ChoiceSwap: the plugin carries no copy of the scene or its topic, so another mod's or a
// translation's edits to them are not overridden. When the scene is not what is expected (another mod rewrote that
// line, or the line is in it more or less than once), nothing is changed and the log says why.
namespace AG::JarlRequest
{
	namespace
	{
		constexpr std::string_view kHall = "AdventurersGuild - Guild Hall.esp";
		constexpr RE::FormID       kScene = 0x0D50F3;   // MQ102DragonsreachScene2 (Skyrim.esm)
		constexpr RE::FormID       kVanilla = 0x0D50BD; // "Irileth, send a detachment to Riverwood at once."
		constexpr RE::FormID       kOurs = 0x9770;      // AGHallJarlOrderTopic: the hall's plugin, its fixed ID
		constexpr RE::FormID       kQuest = 0x9771;     // AGHallJarlRequest, the topic's quest
	}

	void Install()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		if (!dh) return;
		auto* ours = dh->LookupForm<RE::TESTopic>(kOurs, kHall);
		auto* quest = dh->LookupForm<RE::TESQuest>(kQuest, kHall);
		if (!ours || !quest) {
			SKSE::log::info("JarlRequest: the hall's plugin has no Jarl's request in this build - Before the Storm's council scene stays vanilla");
			return;
		}
		if (const int place = Hall::SitePlace(); place != 1) {
			SKSE::log::info("JarlRequest: the installed hall is not the Riverwood hall (site {}) - Before the Storm's council scene stays vanilla", place);
			return;
		}
		if (ours->numTopicInfos == 0 || !ours->topicInfos) {
			SKSE::log::warn("JarlRequest: AGHallJarlOrderTopic has no line - the council scene stays vanilla");
			return;
		}
		auto* scene = dh->LookupForm<RE::BGSScene>(kScene, "Skyrim.esm");
		auto* vanilla = dh->LookupForm<RE::TESTopic>(kVanilla, "Skyrim.esm");
		if (!scene || !vanilla) {
			SKSE::log::warn("JarlRequest: Skyrim.esm's council scene or its line is missing - nothing changed");
			return;
		}
		std::vector<RE::BGSSceneActionDialogue*> found;
		for (auto* a : scene->actions)
			if (a && a->GetType() == RE::BGSSceneAction::Type::kDialogue)
				if (auto* d = static_cast<RE::BGSSceneActionDialogue*>(a); d->topic == vanilla) found.push_back(d);
		if (found.size() != 1) {
			SKSE::log::warn("JarlRequest: the council scene says the detachment line {} times (vanilla: once) - another mod has changed the scene, so it stays as it is", found.size());
			return;
		}
		// the topic's quest from its record: the game gives a topic with no branch its quest elsewhere (ChoiceSwap found
		// ours arriving with none). Its line's conditions run, and its voice file is named, under that quest.
		if (ours->ownerQuest != quest) {
			SKSE::log::info("JarlRequest: AGHallJarlOrderTopic's quest was {:08X}, set to AGHallJarlRequest", ours->ownerQuest ? ours->ownerQuest->GetFormID() : 0);
			ours->ownerQuest = quest;
		}
		found.front()->topic = ours;
		SKSE::log::info("JarlRequest: Before the Storm's council scene - Balgruuf's detachment line now sends word to the Guild Hall (phase {}, topic {:08X})",
			found.front()->startPhase, ours->GetFormID());
	}
}
