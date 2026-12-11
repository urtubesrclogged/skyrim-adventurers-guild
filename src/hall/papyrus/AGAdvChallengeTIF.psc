;/ The challenge's replies (the adventurers expansion): when the challenger's answer ends, the player's choice goes to the
   DLL (Challenge.cpp), which runs the rest: 0 walk away (the jeer has been said), 2 the fight (1, the brawl's reply,
   linked from nothing since the challenge is always the fight: the fight as well). /;
ScriptName AGAdvChallengeTIF Extends TopicInfo Hidden

Function Fragment_Walk(ObjectReference akSpeakerRef)
	AG_Native.AdvChallengeChoice(0)
EndFunction

Function Fragment_Brawl(ObjectReference akSpeakerRef)
	AG_Native.AdvChallengeChoice(1)
EndFunction

Function Fragment_Fight(ObjectReference akSpeakerRef)
	AG_Native.AdvChallengeChoice(2)
EndFunction
