;/ A party in trouble's and the fallen adventurers' hands on the game (the adventurers expansion; Rescue.cpp and Fallen.cpp
   decide, these act), done here so they run as the game's own scripts do: vanilla's world encounters create their actors
   through a quest alias's Create Reference (PlaceActorAtMe), pacify and anger them through WEScript, and kill a body on
   load through WEAliasScript. /;
ScriptName AGAdvRescue Hidden

; one attacker placed at the marker, as a Create Reference's (the record Rescue.cpp picked: a fixed-level tier, so no
; level modifier), in the attackers' faction, unaggressive until the fight (WEScript.pacifyAlias), held in its alias
Function PlaceFoe(Quest akQuest, Int aiAlias, ObjectReference akAt, ActorBase akBase, Faction akFoes) Global
	If !akQuest || !akAt || !akBase
		Return
	EndIf
	Actor a = akAt.PlaceActorAtMe(akBase)
	If !a
		Return
	EndIf
	If akFoes
		a.AddToFaction(akFoes)
	EndIf
	a.SetActorValue("Aggression", 0)
	a.StopCombat()
	ReferenceAlias r = akQuest.GetAlias(aiAlias) as ReferenceAlias
	If r
		r.ForceRefTo(a)
	EndIf
EndFunction

; one side set on the other (WEScript.makeAliasAggressiveAndAttackPlayer's StartCombat)
Function Attack(Actor akActor, Actor akTarget) Global
	If akActor && akTarget && !akActor.IsDead() && !akTarget.IsDead()
		akActor.StartCombat(akTarget)
	EndIf
EndFunction

; the thanks' gift, handed to the player
Function Gift(Form akItem, Int aiCount) Global
	If akItem && aiCount > 0
		Game.GetPlayer().AddItem(akItem, aiCount)
	EndIf
EndFunction

; dead where they stand (WEAliasScript's KillOnLoad: Kill(None)): a fallen adventurer once loaded, or DevBench's win
Function Fall(Actor akActor) Global
	If akActor && !akActor.IsDead()
		akActor.Kill(None)
	EndIf
EndFunction
