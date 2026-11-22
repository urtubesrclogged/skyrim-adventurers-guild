;/ Nessa's lines on the road once Steady Hands is done (npcgen: AGHallNessaFollowerQuest). Her road idles share one
   next-allowed time, as vanilla's hireling comments do (DLC2HirelingQuestScript.Commented: about an hour of game time).
   Back at the hall: one of three lines, once, a few seconds after she walks in with the player. /;
ScriptName AGHallNessaRoadScript Extends Quest

ReferenceAlias Property NessaAlias Auto
GlobalVariable Property DoneGlobal Auto
GlobalVariable Property NextAllowed Auto
GlobalVariable Property GameDaysPassed Auto
Location Property HallLocation Auto
Topic Property HallTopic Auto
Float Property DaysUntilNextAllowed = 0.04 Auto

Int Tries = 0

; a road line's begin (AGHallNessaRoadTIF)
Function Commented()
	NextAllowed.SetValue(GameDaysPassed.GetValue() + DaysUntilNextAllowed)
EndFunction

Bool Function Following(Actor n)
	Return n && n.IsPlayerTeammate() && DoneGlobal.GetValue() >= 1
EndFunction

; the player's location changed (AGHallNessaRoadPlayer): into the hall from outside it, with her along
Function PlayerMoved(Location akOldLoc, Location akNewLoc)
	If !HallLocation || akNewLoc != HallLocation || akOldLoc == HallLocation
		Return
	EndIf
	If Following(NessaAlias.GetActorRef())
		Tries = 0
		RegisterForSingleUpdate(4.0)
	EndIf
EndFunction

; she comes through the door a moment after the player: up to three looks, three seconds apart
Event OnUpdate()
	Actor n = NessaAlias.GetActorRef()
	Actor p = Game.GetPlayer()
	If !Following(n) || !p.IsInLocation(HallLocation) || p.IsInCombat()
		Return
	EndIf
	If n.GetParentCell() == p.GetParentCell() && n.GetDistance(p) < 1024.0 && !n.IsInCombat()
		n.Say(HallTopic)
	ElseIf Tries < 2
		Tries += 1
		RegisterForSingleUpdate(3.0)
	EndIf
EndEvent
