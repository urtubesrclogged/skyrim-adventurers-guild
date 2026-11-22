; the player in Nessa's follower quest: where they go, for her line on walking into the hall with them
ScriptName AGHallNessaRoadPlayer Extends ReferenceAlias Hidden

Event OnLocationChange(Location akOldLoc, Location akNewLoc)
	(GetOwningQuest() as AGHallNessaRoadScript).PlayerMoved(akOldLoc, akNewLoc)
EndEvent
