;/ The tag-along's hands on the game (the adventurers expansion; TagAlong.cpp decides, these act), done here so they run
   as the game's own scripts do. /;
ScriptName AGAdvTag Hidden

; the party's faction and the player's, allies both ways (vanilla's DA16ErandurFaction is listed on PlayerFaction; ours
; is set at run time, so no vanilla faction is overridden)
Function Allies(Faction akTag) Global
	Faction playerFaction = Game.GetForm(0xDB1) as Faction   ; PlayerFaction
	If akTag && playerFaction
		akTag.SetAlly(playerFaction)
	EndIf
EndFunction

; the quest's aliases emptied (the party's packages gone)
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

; DevBench's "at the door": the party put by the edge marker
Function MoveNear(Actor akActor, ObjectReference akTo, Float afOffset) Global
	If akActor && akTo
		akActor.MoveTo(akTo, afOffset, 0.0, 0.0, True)
	EndIf
EndFunction

; the dungeon in the quest's location alias (the choices' <Alias=Dungeon>)
Function SetLocation(Quest akQuest, Int aiAlias, Location akLoc) Global
	LocationAlias l = akQuest.GetAlias(aiAlias) as LocationAlias
	If l && akLoc
		l.ForceLocationTo(akLoc)
	EndIf
EndFunction

; the job's journal quest ("<Leader>'s Job", AGAdvTagJob), fresh as the player joins: the last one's name marker deleted, the
; quest reset and started, its aliases filled (0 the leader, named in its text, Stores Text; 1 the dungeon; 2 its door; 3 its
; Boss; 4 a marker carrying the leader's name, for the DLL to name the quest again after a load), on its way (stage 10,
; set last)
Function JobStart(Quest akJob, ObjectReference akLeader, ObjectReference akName, Location akDungeon, ObjectReference akDoor, ObjectReference akBoss) Global
	If !akJob
		Return
	EndIf
	ReferenceAlias nameAlias = akJob.GetAlias(4) as ReferenceAlias
	ObjectReference old = None
	If nameAlias
		old = nameAlias.GetReference()
	EndIf
	If akJob.IsRunning()
		akJob.Stop()
	EndIf
	If old && old != akName && !(old as Actor)
		old.Delete()
	EndIf
	akJob.Reset()
	akJob.Start()
	(akJob.GetAlias(0) as ReferenceAlias).ForceRefTo(akLeader)
	(akJob.GetAlias(1) as LocationAlias).ForceLocationTo(akDungeon)
	(akJob.GetAlias(2) as ReferenceAlias).ForceRefTo(akDoor)
	If akBoss
		(akJob.GetAlias(3) as ReferenceAlias).ForceRefTo(akBoss)
	EndIf
	If akName
		(akJob.GetAlias(4) as ReferenceAlias).ForceRefTo(akName)
	EndIf
	akJob.SetObjectiveDisplayed(10)
	akJob.SetActive(True)
	akJob.SetStage(10)   ; last: the DLL reads it as JobStart done (JobAt)
EndFunction

; at the dungeon's door: travel done, clear it (stage 20). Only after JobStart is through (its stage 10, set last): the DLL
; calls this once it reads stage 10, as two calls dispatched together run side by side
Function JobAt(Quest akJob) Global
	If akJob && akJob.IsRunning() && akJob.GetStage() >= 10 && akJob.GetStage() < 20
		akJob.SetObjectiveCompleted(10)
		akJob.SetStage(20)
		akJob.SetObjectiveDisplayed(20)
	EndIf
EndFunction

; the Boss dead: done (stage 100 completes the quest). Left running, so the journal keeps its names
Function JobDone(Quest akJob) Global
	If akJob && akJob.IsRunning() && akJob.GetStage() < 100
		If akJob.GetStage() < 20
			akJob.SetObjectiveCompleted(10)
			akJob.SetObjectiveDisplayed(20)
		EndIf
		akJob.SetObjectiveCompleted(20)
		akJob.SetStage(100)
	EndIf
EndFunction

; the player left before the end: failed (stage 200 fails the quest)
Function JobFail(Quest akJob) Global
	If akJob && akJob.IsRunning() && akJob.GetStage() < 100
		If akJob.GetStage() < 20
			akJob.SetObjectiveFailed(10)
		Else
			akJob.SetObjectiveFailed(20)
		EndIf
		akJob.SetStage(200)
	EndIf
EndFunction

; the tag-along over before either end (the party gone): the job let go, no entry
Function JobStop(Quest akJob) Global
	If akJob && akJob.IsRunning() && akJob.GetStage() < 100
		akJob.Stop()
	EndIf
EndFunction

; the player's share at the job's end (gold), as the rescue's gift is given
Function Pay(Form akItem, Int aiCount) Global
	If akItem && aiCount > 0
		Game.GetPlayer().AddItem(akItem, aiCount)
	EndIf
EndFunction
