;/ Recruiting's hands on the game (the adventurers expansion; Recruit.cpp decides, these act): vanilla's follower quest
   called as the game's own scripts call it, so follower frameworks (Nether's Follower Framework and the like) take over. /;
ScriptName AGAdvRecruit Hidden

; the recruit made the player's follower, as the hall folk's own recruiting line does (vanilla's DialogueFollower
; 0x0750BA, SetFollower); one who was paid joins vanilla's CurrentHireling first, as HirelingQuest.PayHireling does
Function Join(Actor akRecruit, Bool abPaid) Global
	If !akRecruit
		Return
	EndIf
	If abPaid
		Faction hireling = Game.GetForm(0x0BD738) as Faction   ; CurrentHireling
		If hireling
			akRecruit.AddToFaction(hireling)
		EndIf
	EndIf
	DialogueFollowerScript follower = Game.GetForm(0x0750BA) as DialogueFollowerScript
	If follower
		follower.SetFollower(akRecruit)
	EndIf
EndFunction

; a recruit no longer in vanilla's Follower alias (a follower framework's): vanilla's own steps of a dismissal
; (DialogueFollowerScript.DismissFollower)
Function Release(Actor akRecruit) Global
	If !akRecruit
		Return
	EndIf
	akRecruit.StopCombatAlarm()
	Faction dismissed = Game.GetForm(0x05C84C) as Faction   ; DismissedFollowerFaction
	If dismissed
		akRecruit.AddToFaction(dismissed)
	EndIf
	akRecruit.SetPlayerTeammate(False, True)
	Faction hireling = Game.GetForm(0x0BD738) as Faction   ; CurrentHireling
	If hireling
		akRecruit.RemoveFromFaction(hireling)
	EndIf
	akRecruit.SetActorValue("WaitingForPlayer", 0)
EndFunction

; the fee in the pay choice's text: a global in dialogue text is the quest's own copy of it, renewed only by this call (as
; vanilla's hirelings' fee is)
Function UpdateFee(Quest akQuest, GlobalVariable akFee) Global
	If akQuest && akFee
		akQuest.UpdateCurrentInstanceGlobal(akFee)
	EndIf
EndFunction

; one recruit's alias emptied (its record taken by another recruit after the first died or left), only while it still holds
; that recruit: the call is queued, and the DLL may have put the next recruit in the alias before it runs
Function Clear(Quest akQuest, Int aiAlias, Actor akWas) Global
	If akQuest && akWas
		ReferenceAlias r = akQuest.GetAlias(aiAlias) as ReferenceAlias
		If r && r.GetReference() == akWas
			r.Clear()
		EndIf
	EndIf
EndFunction
