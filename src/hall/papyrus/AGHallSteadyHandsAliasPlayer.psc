; the player in Steady Hands: where they are, and each load the quest's polling again
ScriptName AGHallSteadyHandsAliasPlayer Extends ReferenceAlias Hidden

Event OnLocationChange(Location akOldLoc, Location akNewLoc)
	(GetOwningQuest() as AGHallSteadyHandsQuestScript).Moved()
EndEvent

Event OnPlayerLoadGame()
	(GetOwningQuest() as AGHallSteadyHandsQuestScript).Resume()
EndEvent
