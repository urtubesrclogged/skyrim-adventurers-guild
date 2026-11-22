;/ Nessa's quest, Steady Hands (tools/hall-private/plans/nessa-quest.md). Every stage is set here, from the aliases'
   events, the lines' fragments (AGHallSteadyHandsTIF) and AdventurersGuild.dll (her first hit), never by stage fragments:
   10 accepted (N2's end): the mine reset if nobody is in it, her bow and arrows, a teammate who takes no orders, and a
      fighter's nerve (Aggressive, Brave: her record has the clerk's Unaggressive and Cowardly, so she ran from every
      fight), kept for good; she follows the player (the quest's follow package)
   15 the player in the mine without her (objective 10 stays: go there with her)
   20 both in the mine: the mine's own boss is the chief (as the bounty quests' boss alias), disabled from the start until
      now and enabled - objective 20, kill him (the one objective inside); his death is the mine's "cleared" too
   30 the chief dead: the fight may still be going on (bandits left), so she waits
   35 neither she nor the player in combat for two polls running (the player's combat flag drops for a moment between
      targets, so one look is not enough): she walks up (her force-greet) and talks (F1, a reply, her answer and N4)
   100 the talk over (or walked away from): she joins the Guild, stops following, can be asked to follow from then on;
       the Guild pays the contract. She walks off toward Riverwood (the quest's package): no actor can path into the hall
       (its doors are activators), so once the player cannot see her she is moved to her place in the hall and the quest
       stops (GoHome); also stopped if she is asked to follow first /;
ScriptName AGHallSteadyHandsQuestScript Extends Quest

ReferenceAlias Property NessaAlias Auto
ReferenceAlias Property PlayerAlias Auto
ReferenceAlias Property ChiefAlias Auto
Location Property MineLocation Auto
Cell Property MineCell Auto
ObjectReference Property BossSpot Auto        ; the mine's own boss (Boss ref 0B6FE6, on vanilla and the Embershard Overhaul)
Form Property ChiefBase Auto                  ; a chief of ours, only if the mine's boss is dead and could not be reset
Topic Property ShotTopic Auto
GlobalVariable Property DoneGlobal Auto
Faction Property ChangedFaction Auto
Faction Property FollowerFaction Auto
FormList Property HallCells Auto
Location Property HallLocation Auto
Weapon Property Bow Auto
Ammo Property Arrows Auto
Int Property ArrowCount = 60 Auto

Bool Shot = False
Bool Watching = False
Int Calm = 0

Actor Function Nessa()
	Return NessaAlias.GetActorRef()
EndFunction

; N2's end: the quest starts
Function Begin()
	If GetStageDone(10)
		Return
	EndIf
	If !IsRunning()
		Start()
	EndIf
	; the bandits back, whether or not the player cleared the mine before: a reset is flagged for the cell's next load,
	; so only while nobody is in it
	If MineCell && !MineCell.IsAttached()
		MineCell.Reset()
	EndIf
	; the chief waits for her: the mine's boss stays out of the world until both are inside
	If BossSpot
		BossSpot.Disable()
	EndIf
	Actor n = Nessa()
	If n
		If n.GetItemCount(Bow) == 0
			n.AddItem(Bow, 1, True)
		EndIf
		If n.GetItemCount(Arrows) < ArrowCount
			n.AddItem(Arrows, ArrowCount - n.GetItemCount(Arrows), True)
		EndIf
		n.SetPlayerTeammate(True, False)
		Nerve(n)
		n.EvaluatePackage()
	EndIf
	SetStage(10)
	SetObjectiveDisplayed(10)
	RegisterForSingleUpdate(2.0)
EndFunction

; as vanilla's followers (Aggressive, Foolhardy); Brave is enough for her
Function Nerve(Actor n)
	n.SetActorValue("Aggression", 1)
	n.SetActorValue("Confidence", 3)
EndFunction

Bool Function InMine(Actor a)
	Return a && a.GetParentCell() == MineCell
EndFunction

; where the player and Nessa are: polled while the quest waits on it (a cell change inside a location sends no event)
Function Moved()
	Int s = GetStage()
	If s < 10 || s >= 20
		Return
	EndIf
	Actor p = Game.GetPlayer()
	Bool pIn = InMine(p)
	Bool nIn = InMine(Nessa())
	If pIn && nIn
		PlaceChief()
	ElseIf pIn
		If s == 10
			SetStage(15)
		EndIf
		; the mine's reset (at its next load) puts its references back as the plugin has them, the boss enabled among them
		If BossSpot && BossSpot.IsEnabled()
			BossSpot.Disable()
		EndIf
	EndIf
EndFunction

Function PlaceChief()
	If GetStageDone(20)
		Return
	EndIf
	Actor boss = BossSpot as Actor
	Actor c = None
	If boss && !boss.IsDead()
		boss.Enable()
		c = boss
	ElseIf BossSpot
		c = BossSpot.PlaceAtMe(ChiefBase) as Actor
	EndIf
	If c
		ChiefAlias.ForceRefTo(c)
	EndIf
	SetObjectiveCompleted(10)
	SetStage(20)
	SetObjectiveDisplayed(20)
EndFunction

; her first hit on a bandit in the mine (AdventurersGuild.dll, once)
Function FirstHit()
	Int s = GetStage()
	If Shot || s < 10 || s >= 30
		Return
	EndIf
	Shot = True
	Actor n = Nessa()
	If n
		n.Say(ShotTopic)
	EndIf
EndFunction

Function ChiefDied()
	If GetStage() != 20
		Return
	EndIf
	SetObjectiveCompleted(20)
	SetStage(30)
	Calm = 0
	RegisterForSingleUpdate(2.0)
EndFunction

; 30: the fighting over, she and the player both, at two polls running
Function WaitForCalm()
	Actor n = Nessa()
	If Game.GetPlayer().IsInCombat() || (n && n.IsInCombat())
		Calm = 0
	Else
		Calm += 1
	EndIf
	If Calm >= 2
		SetStage(35)
		If n
			n.EvaluatePackage()
		EndIf
	EndIf
EndFunction

; F1's begin: walking away from her talk ends it as a reply would
Function WatchWalkAway()
	Watching = True
	RegisterForMenu("Dialogue Menu")
EndFunction

Event OnMenuClose(String menuName)
	If menuName == "Dialogue Menu" && Watching
		Watching = False
		UnregisterForMenu("Dialogue Menu")
		If GetStage() == 35
			Done()
		EndIf
	EndIf
EndEvent

; an answer's end (each runs on into N4): the quest is done there, in the mine
Function Done()
	If GetStage() != 35
		Return
	EndIf
	Complete()
EndFunction

Function Complete()
	Actor p = Game.GetPlayer()
	Actor n = Nessa()
	DoneGlobal.SetValue(1)
	If n
		n.SetPlayerTeammate(False, False)
		n.AddToFaction(ChangedFaction)
		n.SetFactionRank(ChangedFaction, 1)
		n.AddToFaction(FollowerFaction)
		If n.GetRelationshipRank(p) < 1
			n.SetRelationshipRank(p, 1)
		EndIf
		AG_Native.JoinGuildByQuest(n)
	EndIf
	AG_Native.PayGuildContract(GetName())
	SetStage(100)
	If n
		n.EvaluatePackage()
		RegisterForSingleUpdate(3.0)
	Else
		Stop()
	EndIf
EndFunction

; 100: her walk home, until the player cannot see her
Function GoHome()
	Actor n = Nessa()
	If !n || n.IsDead() || n.IsPlayerTeammate() || HallCells.HasForm(n.GetParentCell())
		Stop()
		Return
	EndIf
	Actor p = Game.GetPlayer()
	Bool apart = n.GetParentCell() != p.GetParentCell() && (n.IsInInterior() || p.IsInInterior())
	If !n.Is3DLoaded() || apart || (p.GetDistance(n) > 2048.0 && !p.HasLOS(n))
		n.MoveToMyEditorLocation()
		Stop()
		n.EvaluatePackage()
	EndIf
EndFunction

Event OnUpdate()
	Int s = GetStage()
	If s >= 10 && s < 20
		Moved()
	ElseIf s == 30
		WaitForCalm()
	ElseIf s == 100
		GoHome()
	EndIf
	s = GetStage()
	If (s >= 10 && s < 20) || s == 30
		RegisterForSingleUpdate(2.0)
	ElseIf s == 100 && IsRunning()
		RegisterForSingleUpdate(3.0)
	EndIf
EndEvent

; each load: the polling again, in case the save was made between two updates
Function Resume()
	Int s = GetStage()
	; (a save from before her nerve was set at the start)
	Actor n = Nessa()
	If s >= 10 && n && n.GetActorValue("Confidence") < 3
		Nerve(n)
	EndIf
	If (s >= 10 && s < 20) || s == 30
		RegisterForSingleUpdate(2.0)
	ElseIf s == 100
		RegisterForSingleUpdate(3.0)
	EndIf
EndFunction
