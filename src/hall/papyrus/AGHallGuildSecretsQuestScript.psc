;/ Guild Secrets, the Hero quest (tools/hall-private/plans/HERO_QUEST.md; npcs/guild_secrets.json). Started by AdventurersGuild.dll
   once the player is rank S (OnInit takes over). Every stage is set here, from the lines' fragments (AGHallGuildSecretsTIF),
   the aliases' events and this script's polling while Willem walks:
   10 the card lacks hold stamps - one objective per missing hold (11-19), each done as its hold stamps the card, or once no
      one is left alive in the hold to stamp it (AG_Native.HoldNoStamperMask: that stamp is no longer asked for)
   20 all nine stamps - speak to Willem
   30 "Follow me." - he walks the player to the secret door (his escort package)
   32 both at the door: unlocked and opened; he walks in to the ward's pedestal; his talk there (force-greet), the questions,
      then "I'm ready." or "I need to prepare for this first."
   33 the player gone to prepare: he waits by the pedestal; his greeting, then the same two choices
   35 "I'm ready." (from 32 or 33): at the pedestal (he walks back to it if he has strayed)
   40 there: the ward fades (its collision and light are its children), the tomb's door unblocks - defeat Vodahmin
   50 Vodahmin dead - report to Willem (his force-greet when the player is back by the gate)
   100 Willem names the player Hero (AG_Native.MakeHero) /;
ScriptName AGHallGuildSecretsQuestScript Extends Quest

ReferenceAlias Property WillemAlias Auto
ReferenceAlias Property PlayerAlias Auto
ReferenceAlias Property VodahminAlias Auto
ObjectReference Property SecretDoor Auto
ObjectReference Property Ward Auto
ObjectReference Property WardCrystal Auto     ; the lit crystal: its halo, its light and the plain crystal follow it (enable parent)
ObjectReference Property TombDoor Auto
ObjectReference Property DoorMarker Auto
ObjectReference Property WardMarker Auto
ObjectReference Property WaitMarker Auto
GlobalVariable Property AllStampsGlobal Auto
Sound Property WardOffSound Auto
Faction Property ToldFaction Auto              ; Willem's: 1 once he has told the player, 2 once the player is Hero (his bio reads it)

; read by the lines' conditions (GetVMQuestVariable)
Bool Property SaidWC0 = False Auto
Bool Property SaidWE0 = False Auto

Int WaitedForWard = 0                         ; seconds he has walked to his spot by the crystal at 35
Int Property AllNine = 511 AutoReadOnly       ; the nine holds' bits (AG_Native.HoldStampMask)

; (2026-11-21: the quest sat at stage 0. The DLL starts it with Quest.Start, and OnInit runs while the quest is still starting,
; when IsRunning is False: Begin was never called.) The first stage is set a moment later, from OnUpdate, once it runs
Event OnInit()
	RegisterForSingleUpdate(0.5)
EndEvent

Function Begin()
	If GetStage() != 0
		Return
	EndIf
	RegisterForModEvent("AG_HoldStamped", "OnHoldStamped")
	RegisterForModEvent("AG_HoldNoStamper", "OnHoldStamped")
	If Math.LogicalOr(AG_Native.HoldStampMask(), AG_Native.HoldNoStamperMask()) == AllNine
		ToTalk()
	Else
		SetStage(10)
		Stamps()
	EndIf
EndFunction

; (2026-11-21: SkyrimNet's AI made Willem follow the player mid-quest, over his packages) while the quest needs him at its
; marks (30-50) he is kept from SkyrimNet's actions, his talking left alone (AG_Native.GuardFromSkyrimNet), and released once
; he names the player Hero; again on each load, as SkyrimNet's busy state may not be saved
Function Guard(Bool on)
	Actor w = WillemAlias.GetActorRef()
	If w
		AG_Native.GuardFromSkyrimNet(w, on, "Guild Secrets")
		w.EvaluatePackage()
	EndIf
EndFunction

; each load: mod events are not saved; the stamps may have changed (a replacement card is blank); a walk resumes its polling
Function GameLoaded()
	RegisterForModEvent("AG_HoldStamped", "OnHoldStamped")
	RegisterForModEvent("AG_HoldNoStamper", "OnHoldStamped")
	Int s = GetStage()
	If s >= 30 && s < 100
		Guard(True)
	EndIf
	If s == 20
		WillemAlias.GetActorRef().EvaluatePackage()
	EndIf
	; (a save from before the crystal had its own switch: the ward down, the crystal still lit)
	If s >= 40 && WardCrystal && WardCrystal.IsEnabled()
		WardCrystal.Disable()
	EndIf
	If s == 0
		If IsRunning()
			Begin()
		EndIf
	ElseIf s == 10
		Stamps()
	ElseIf s == 30 || s == 35 || (s == 32 && !SaidWC0)
		RegisterForSingleUpdate(1.0)
	EndIf
EndFunction

Function OnHoldStamped(String eventName, String strArg, Float numArg, Form sender)
	If GetStage() == 10
		Stamps()
	EndIf
EndFunction

; the objectives follow the card: a hold stamped is done, a hold missing is shown (again, after a blank replacement card);
; a hold with no one left to stamp the card is shown done (the DLL words it so), its stamp no longer asked for
Function Stamps()
	Int mask = AG_Native.HoldStampMask()
	Int noOne = AG_Native.HoldNoStamperMask()
	Int i = 0
	While i < 9
		Int bit = Math.LeftShift(1, i)
		If Math.LogicalAnd(mask, bit) != 0
			If IsObjectiveDisplayed(11 + i)
				SetObjectiveCompleted(11 + i)
			EndIf
		ElseIf Math.LogicalAnd(noOne, bit) != 0
			If !IsObjectiveCompleted(11 + i)
				SetObjectiveDisplayed(11 + i)
				SetObjectiveCompleted(11 + i)
			EndIf
		Else
			SetObjectiveCompleted(11 + i, False)
			SetObjectiveDisplayed(11 + i)
		EndIf
		i += 1
	EndWhile
	If Math.LogicalOr(mask, noOne) == AllNine
		ToTalk()
	EndIf
EndFunction

Function ToTalk()
	If GetStage() >= 20
		Return
	EndIf
	AllStampsGlobal.SetValue(1)
	SetStage(20)
	SetObjectiveDisplayed(20)
	; (his stage-20 package: he waits standing at his spot on the dais, out of any furniture, so he can set off when he leads)
	WillemAlias.GetActorRef().EvaluatePackage()
EndFunction

; WB1 said: he leads the way
Function Follow()
	If GetStage() != 20
		Return
	EndIf
	SetObjectiveCompleted(20)
	SetObjectiveDisplayed(30)
	SetStage(30)
	Guard(True)
	WillemAlias.GetActorRef().EvaluatePackage()
	RegisterForSingleUpdate(1.0)
EndFunction

Event OnUpdate()
	Int s = GetStage()
	If s == 0
		If IsRunning()
			Begin()
		EndIf
		Return
	EndIf
	Actor w = WillemAlias.GetActorRef()
	If !w
		Return
	EndIf
	If s == 30
		; at the door he unlocks it and walks in, whether or not the player has kept up
		If w.GetDistance(DoorMarker) < 200.0
			AtDoor()
			Return
		EndIf
	ElseIf s == 32
		; walking in to the pedestal: his talk (a force-greet) waits for him there and the player in the room; look again each second
		If SaidWC0
			Return
		EndIf
		w.EvaluatePackage()
	ElseIf s == 35
		; (he dropped it from up to 150 short of his spot by the crystal) at his spot, or after ten
		; seconds wherever he is, so a walk cut short never leaves the ward standing
		WaitedForWard += 1
		If w.GetDistance(WardMarker) < 64.0 || WaitedForWard >= 10
			DropWard()
			Return
		EndIf
	Else
		Return
	EndIf
	RegisterForSingleUpdate(1.0)
EndEvent

; both at the secret door: he unlocks it and opens it, and walks in to the ward's pedestal; his talk there (his force-greet at 32)
Function AtDoor()
	If GetStage() != 30
		Return
	EndIf
	SecretDoor.Lock(False)
	SecretDoor.SetOpen(True)
	SetStage(32)
	WillemAlias.GetActorRef().EvaluatePackage()
	RegisterForSingleUpdate(1.0)
EndFunction

Function DoorTalk()
	SaidWC0 = True
	Actor w = WillemAlias.GetActorRef()
	If w
		w.AddToFaction(ToldFaction)
		w.SetFactionRank(ToldFaction, 1)
	EndIf
EndFunction

; WC3 said ("I need to prepare for this first."): he waits by the pedestal; the journal asks the player to come back to him
Function Prepare()
	If GetStage() != 32
		Return
	EndIf
	SetObjectiveCompleted(30)
	SetObjectiveDisplayed(31)
	SetStage(33)
EndFunction

; WC2 said ("I'm ready."): the ward drops (he is at the pedestal; if he has strayed he walks back to it first)
Function Ready()
	Int s = GetStage()
	If s != 32 && s != 33
		Return
	EndIf
	If s == 33
		SetObjectiveCompleted(31)
	EndIf
	SetStage(35)
	WaitedForWard = 0
	WillemAlias.GetActorRef().EvaluatePackage()
	RegisterForSingleUpdate(1.0)
EndFunction

; at the pedestal: the ward fades (its collision box and its light go with it, its children), the tomb's door unblocks
Function DropWard()
	If GetStage() != 35
		Return
	EndIf
	; the crystal goes dark first, then the barrier comes down
	WardCrystal.DisableNoWait()
	Utility.Wait(0.5)
	WardOffSound.Play(Ward)
	; (its fade, animTrans02, before it goes, as vanilla's Dawnguard barrier fades before its disable)
	Ward.PlayGamebryoAnimation("animTrans02", True)
	Utility.Wait(1.0)
	Ward.DisableNoWait(True)
	TombDoor.BlockActivation(False)
	SetObjectiveCompleted(30)
	SetObjectiveDisplayed(40)
	SetStage(40)
	WillemAlias.GetActorRef().EvaluatePackage()
	Actor v = VodahminAlias.GetActorRef()
	If v && v.IsDead()
		VodahminDied()
	EndIf
EndFunction

Function VodahminDied()
	If GetStage() != 40
		Return
	EndIf
	SetObjectiveCompleted(40)
	SetObjectiveDisplayed(50)
	SetStage(50)
	WillemAlias.GetActorRef().EvaluatePackage()
EndFunction

Function Returned()
	SaidWE0 = True
EndFunction

; WE2 said: Hero (the SS card, the toast, the blessing, the Heroic box: AdventurersGuild.dll), the quest done
Function Hero()
	If GetStage() != 50
		Return
	EndIf
	SetObjectiveCompleted(50)
	Actor w = WillemAlias.GetActorRef()
	If w
		w.AddToFaction(ToldFaction)
		w.SetFactionRank(ToldFaction, 2)
	EndIf
	AG_Native.MakeHero()
	Guard(False)
	SetStage(100)
	Stop()
EndFunction
