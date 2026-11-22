; Nessa in Steady Hands: where she is, for the mine
ScriptName AGHallSteadyHandsAliasNessa Extends ReferenceAlias Hidden

Event OnLocationChange(Location akOldLoc, Location akNewLoc)
	(GetOwningQuest() as AGHallSteadyHandsQuestScript).Moved()
EndEvent
