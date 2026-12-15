;/ The promotion trials (tools/hall-private/plans/promotion-trial.md; npcs/trial_quests.json):
   five quests, Rank D Trial to Rank S Trial, each running this script with its own creature, spot and trophy. Every stage
   is set here, from the dialogue's fragments (AGHallTrialTIF) and the aliases' events, never by stage fragments:
   10 the clerk sends the player to Willem (Begin) - objective 10, speak to Willem
   15 Rank S only: Willem has no trial worthy of S until Dragon Rising is done (NotYet); objective 10 stays
   20 Willem's brief: the creature placed at its spot (AG_Native.PlaceInTamriel), its trophy in its inventory - objective 20
   30 the creature dead - objective 30, collect the trophy
   40 the trophy taken - objective 40, bring it to Willem
   50 Willem takes it (HandedIn) - objective 50, the card at the Guild Hall
   100 the clerk promotes (Promoted: AG_Native.TrialPromote, the promotion without a fee)
   While the creature is meant to be out there (20) and is gone without being killed (another mod, a cell reset), a new
   one is placed at the spot once the player comes near it (no "I lost it" line). One alive that has strayed from its spot
   (another cell or worldspace, or farther than StrayDistance) is replaced by a fresh one at the spot, its trophy with it,
   while it is out of sight and out of combat. Turning the
   MCM's Promotion Trials off stops a running trial (the DLL calls Cancel) and takes the creature and trophy away; a
   stopped trial is reset when it begins again. /;
ScriptName AGHallTrialQuestScript Extends Quest

Int Property RankIndex Auto                 ; 1 D ... 5 S: the rank this trial is for
ActorBase Property CreatureBase Auto        ; our own unique copy of a vanilla creature
ActorBase Property HeadlessBase Auto        ; the hagraven's body once her head is taken (as vanilla's Glenmoril witches), else None
MiscObject Property TrophyItem Auto
Float Property ArmorAdd = 0.0 Auto          ; Damage Resist added at spawn
Float[] Property Spot Auto                  ; x, y, z, angle in Tamriel
ObjectReference Property Anchor Auto        ; under the hall's floor: where the trophy is made, disabled, before it goes to the creature
Form Property XMarker Auto
GlobalVariable Property IntroGlobal Auto    ; 1 once Willem has explained the trials (his intro plays on the first only)
ReferenceAlias Property CreatureAlias Auto
ReferenceAlias Property TrophyAlias Auto
ReferenceAlias Property SpotAlias Auto

Float Property NearSpot = 6000.0 Auto       ; how near the player comes before a missing creature is placed again
Float Property StrayDistance = 4096.0 Auto  ; farther than this from its spot, a live creature has strayed (the S dragon's orbit: its own, trial_quests.json)

Bool HeadlessDue = False                    ; the hagraven's body waits for the swap until nothing holds it (Headless)

Function Begin()
	; a trial Cancel stopped part-way starts again from the beginning
	If !IsRunning() && GetStage() >= 10 && GetStage() < 100
		Reset()
	EndIf
	If GetStage() >= 10
		Return
	EndIf
	SetStage(10)
	SetObjectiveDisplayed(10)
EndFunction

Function NotYet()
	If GetStage() == 10
		SetStage(15)
	EndIf
EndFunction

Function Briefed()
	Int s = GetStage()
	If s != 10 && s != 15
		Return
	EndIf
	IntroGlobal.SetValue(1)
	PlaceCreature()
	SetObjectiveCompleted(10)
	SetObjectiveDisplayed(20)
	SetStage(20)
	RegisterForSingleUpdate(10.0)
EndFunction

; akOld: the creature this one replaces (None for the first); its trophy goes to the new one
Function PlaceCreature(Actor akOld = None)
	ObjectReference spotRef = SpotAlias.GetReference()
	If !spotRef
		spotRef = AG_Native.PlaceInTamriel(XMarker, Spot[0], Spot[1], Spot[2], Spot[3])
		SpotAlias.ForceRefTo(spotRef)
	EndIf
	SetLevel()
	; made at the spot, as vanilla's quests create their creatures at a marker: an actor made in play has its home where it
	; was made, and with nothing else to do it walks back there (made under the hall's floor, it walked to the hall)
	Actor c = spotRef.PlaceAtMe(CreatureBase, 1, True, True) as Actor
	CreatureAlias.ForceRefTo(c)
	CreatureFactionsOnly(c)
	If ArmorAdd > 0.0
		c.ModActorValue("DamageResist", ArmorAdd)
	EndIf
	ObjectReference t = TrophyAlias.GetReference()
	If t && akOld
		akOld.RemoveItem(t, 1, True, c)
	EndIf
	If c.GetItemCount(TrophyItem) < 1
		If !t
			t = Anchor.PlaceAtMe(TrophyItem, 1, True, False)
			TrophyAlias.ForceRefTo(t)
		EndIf
		c.AddItem(t, 1, True)
	EndIf
	c.Enable()
EndFunction

; a fresh creature at the spot in place of akOld, which leaves the world
Function Replace(Actor akOld)
	CreatureAlias.Clear()
	PlaceCreature(akOld)
	If akOld
		AG_Native.TakeAway(akOld)   ; deleted at the next load, never in play
	EndIf
EndFunction

; alive but away from its spot: in another cell or worldspace (an interior has none), or farther than StrayDistance
Bool Function Strayed(Actor c)
	ObjectReference spotRef = SpotAlias.GetReference()
	If !spotRef
		Return False
	EndIf
	Return c.GetWorldSpace() != spotRef.GetWorldSpace() || c.GetDistance(spotRef) > StrayDistance
EndFunction

; the creature's level is the rank's own (MCM > the S level moves B and A): a base's data is not saved, so again each load
Function SetLevel()
	AG_Native.SetUniqueLevel(CreatureBase, AG_Native.GetRankLevel(RankIndex))
EndFunction

; Dawnguard's armored troll, which the C creature copies, is in DLC1HunterFaction (allied to itself), and the player
; joins it with the Dawnguard: the troll then counted the player as a friend and never fought. The plugin's copy no
; longer has it, but a save that holds its own faction list for the creature keeps it; the creature is unique, so its
; faction change is saved with it
Function CreatureFactionsOnly(Actor c)
	Faction hunter = Game.GetFormFromFile(0x003375, "Dawnguard.esm") as Faction   ; DLC1HunterFaction
	If c && hunter && c.IsInFaction(hunter)
		c.RemoveFromFaction(hunter)
	EndIf
EndFunction

Function GameLoaded()
	If GetStage() >= 20 && GetStage() < 100
		SetLevel()
		Actor c = CreatureAlias.GetActorRef()
		If c && !c.IsDead()
			CreatureFactionsOnly(c)
		EndIf
	EndIf
	If GetStage() == 20
		RegisterForSingleUpdate(10.0)
	EndIf
EndFunction

Event OnUpdate()
	If HeadlessDue
		Headless()
		Return
	EndIf
	If GetStage() != 20
		Return
	EndIf
	Actor c = CreatureAlias.GetActorRef()
	If !c || c.IsDisabled() || c.IsDeleted()
		ObjectReference spotRef = SpotAlias.GetReference()
		If spotRef && Game.GetPlayer().GetDistance(spotRef) < NearSpot
			Replace(c)
		EndIf
	ElseIf c.IsDead()
		CreatureDied()
		Return
	ElseIf !c.Is3DLoaded() && !c.IsInCombat() && Strayed(c)
		AG_Native.Log("AGHallTrial: rank " + RankIndex + " creature had strayed from its spot; a fresh one placed there")
		Replace(c)
	EndIf
	RegisterForSingleUpdate(10.0)
EndEvent

Function CreatureDied()
	If GetStage() != 20
		Return
	EndIf
	SetObjectiveCompleted(20)
	SetObjectiveDisplayed(30)
	SetStage(30)
EndFunction

Function TrophyTaken()
	If GetStage() >= 40
		Return
	EndIf
	If GetStage() < 30
		CreatureDied()
	EndIf
	SetObjectiveCompleted(30)
	SetObjectiveDisplayed(40)
	SetStage(40)
	If HeadlessBase
		Headless()
	EndIf
EndFunction

; her body as vanilla's Glenmoril witches': the headless one in its place, with what she carried. The swap waits until
; nothing holds the body (AG_Native.FreeToGo: another's package aimed at it, a loading screen), asked again each second
Function Headless()
	Actor body = CreatureAlias.GetActorRef()
	If !body
		HeadlessDue = False
		Return
	EndIf
	If !AG_Native.FreeToGo(body)
		HeadlessDue = True
		RegisterForSingleUpdate(1.0)
		Return
	EndIf
	HeadlessDue = False
	Actor h = body.PlaceAtMe(HeadlessBase, 1, False, True) as Actor
	If !h
		Return
	EndIf
	h.MoveTo(body)
	h.Enable()
	h.KillSilent()
	body.RemoveAllItems(h, False, True)
	CreatureAlias.Clear()
	AG_Native.TakeAway(body)   ; deleted at the next load, never in play
EndFunction

Function HandedIn()
	If GetStage() != 40
		Return
	EndIf
	ObjectReference t = TrophyAlias.GetReference()
	TrophyAlias.Clear()
	If t
		Game.GetPlayer().RemoveItem(t, 1, True)
	Else
		Game.GetPlayer().RemoveItem(TrophyItem, 1, True)
	EndIf
	SetObjectiveCompleted(40)
	SetObjectiveDisplayed(50)
	SetStage(50)
EndFunction

Function Promoted()
	If GetStage() != 50
		Return
	EndIf
	AG_Native.TrialPromote()
	SetObjectiveCompleted(50)
	SetStage(100)
	Tidy()
	Stop()
EndFunction

; what the trial put into the world: the spot's marker; a body is left to the game, as vanilla leaves its kills
Function Tidy()
	ObjectReference spotRef = SpotAlias.GetReference()
	SpotAlias.Clear()
	CreatureAlias.Clear()
	If spotRef
		spotRef.Delete()
	EndIf
EndFunction

; MCM > Promotion Trials off (the DLL calls this on a running trial): the trial ends, its creature (alive) and trophy go,
; and the player may promote at once. The creature is taken out of its fight first: one fighting goes only once its fight
; is over (AG_Native.TakeAway)
Function Cancel()
	Int s = GetStage()
	If s < 10 || s >= 100
		Return
	EndIf
	Actor c = CreatureAlias.GetActorRef()
	If c && !c.IsDead()
		c.SetActorValue("Aggression", 0)
		c.StopCombat()
		AG_Native.TakeAway(c)
	EndIf
	HeadlessDue = False
	ObjectReference t = TrophyAlias.GetReference()
	TrophyAlias.Clear()
	If t
		; carried by the player, or still in the creature (gone above), or loose where it fell
		Game.GetPlayer().RemoveItem(t, 1, True)
		t.Delete()
	EndIf
	Tidy()
	Stop()
EndFunction
