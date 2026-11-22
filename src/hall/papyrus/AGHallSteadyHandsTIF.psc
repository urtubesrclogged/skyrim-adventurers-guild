;/ The fragments of Steady Hands' lines (AGHallSteadyHandsQuestScript has the logic): N2's end starts the quest, F1's begin
   watches for the player walking away, an answer's end sends them home. /;
ScriptName AGHallSteadyHandsTIF Extends TopicInfo Hidden

Quest Property SteadyHands Auto

AGHallSteadyHandsQuestScript Function Q()
	Return SteadyHands as AGHallSteadyHandsQuestScript
EndFunction

Function Fragment_Start(ObjectReference akSpeakerRef)
	Q().Begin()
EndFunction

Function Fragment_Talk(ObjectReference akSpeakerRef)
	Q().WatchWalkAway()
EndFunction

Function Fragment_Done(ObjectReference akSpeakerRef)
	Q().Done()
EndFunction
