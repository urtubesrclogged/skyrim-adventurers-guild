;/ The challenge's hands on the actors (the adventurers expansion; Challenge.cpp decides, these act): the calls vanilla's
   brawl (DGIntimidateQuest) and Caralion's yield make, done here so they run as the game's own scripts do. /;
ScriptName AGAdvChallenge Hidden

Function Fight(Actor akActor, Actor akTarget) Global
	If akActor && akTarget && !akActor.IsDead()
		akActor.StartCombat(akTarget)
	EndIf
EndFunction

; turned on another of the other side: the one they fought has yielded or is outside the fight
Function Retarget(Actor akActor, Actor akTarget) Global
	If akActor && akTarget && !akActor.IsDead()
		If akActor.IsInCombat()
			akActor.StopCombat()
		EndIf
		akActor.StartCombat(akTarget)
	EndIf
EndFunction

; out of the fight: those who have yielded and are up again, and onlookers who joined in
Function Calm(Actor[] akActors) Global
	Int i = 0
	While i < akActors.Length
		Actor a = akActors[i]
		If a && a.IsInCombat()
			a.StopCombat()
		EndIf
		i += 1
	EndWhile
EndFunction

; the end: everyone stops, and the player's alarm with them (Caralion's stand-down)
Function StandDown(Actor[] akActors) Global
	Calm(akActors)
	Game.GetPlayer().StopCombatAlarm()
EndFunction

; at the Guild Hall: one still inside once the player is out is put just outside the front door
Function MoveOut(Actor akActor, ObjectReference akDoor, Float afX, Float afY, Float afZ) Global
	If akActor && akDoor
		akActor.MoveTo(akDoor, afX, afY, afZ, False)
	EndIf
EndFunction

; the quest's aliases emptied (the fighters' Essential lifted, the challenger's packages gone)
Function ClearAliases(Quest akQuest, Int aiFrom, Int aiTo) Global
	If !akQuest
		Return
	EndIf
	Int i = aiFrom
	While i <= aiTo
		ReferenceAlias r = akQuest.GetAlias(i) as ReferenceAlias
		If r
			r.Clear()
		EndIf
		i += 1
	EndWhile
EndFunction
