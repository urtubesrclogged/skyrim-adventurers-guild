;/ The tag-along's talk (the adventurers expansion): when the leader's line ends, the player's answer or the end said goes
   to the DLL (TagAlong.cpp), which runs the rest: 0 declined (the decline line has been said), 1 accepted, 2 the end's
   line said (the leader's parting line follows, and they move on); 8 the player's "Farewell." answered (they move on); 9 the player takes the lead on the walk. /;
ScriptName AGAdvTagTIF Extends TopicInfo Hidden

Function Fragment_Decline(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(0)
EndFunction

Function Fragment_Accept(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(1)
EndFunction

Function Fragment_Done(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(2)
EndFunction

; "Farewell.": the player's reply to the end's line, answered with the leader's parting line
Function Fragment_Farewell(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(8)
EndFunction

; "Changed my mind.": a declined party's leader on the road takes the player along after all
Function Fragment_Rejoin(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(3)
EndFunction

; "Change of plans. (Abandon job)": the player leaves the party before the job is done
Function Fragment_Abandon(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(4)
EndFunction

; "Allow me to lead the way. (Take the lead)": on the walk to the dungeon, the party follows the player from here
Function Fragment_Lead(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(9)
EndFunction

; "Got a job you could use some help with?": the yes taken ("Lead the way."), the yes declined ("Not this time."), or the no said
Function Fragment_AskAccept(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(5)
EndFunction

Function Fragment_AskDecline(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(6)
EndFunction

Function Fragment_AskNo(ObjectReference akSpeakerRef)
	AG_Native.AdvTagChoice(7)
EndFunction
