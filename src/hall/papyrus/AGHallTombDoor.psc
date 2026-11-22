;/ The load door into Vodahmin's tomb (the barrow's way down, under the Guild Hall). Shut until Willem drops the ward in Guild
   Secrets (stage 40): activating it then shows its message instead. Worked out again each time its cell loads, so a save from
   before the quest, or one where the quest is done, is right without anything stored. /;
ScriptName AGHallTombDoor Extends ObjectReference

Quest Property GuildSecrets Auto
Message Property LockedMessage Auto

Bool Function Shut()
	Return GuildSecrets.GetStage() < 40 && !GuildSecrets.IsCompleted()
EndFunction

Event OnCellAttach()
	BlockActivation(Shut())
EndEvent

Event OnLoad()
	BlockActivation(Shut())
EndEvent

Event OnActivate(ObjectReference akActionRef)
	If akActionRef == Game.GetPlayer() && IsActivationBlocked()
		LockedMessage.Show()
	EndIf
EndEvent
