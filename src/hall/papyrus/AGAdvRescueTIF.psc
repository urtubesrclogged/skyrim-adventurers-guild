;/ A party in trouble's lines (the adventurers expansion): as the thanks begin, the gift is handed over; when the yes to
   "Why don't you join me?" ends, they join the player free. Both to the DLL (Rescue.cpp), which does the rest. /;
ScriptName AGAdvRescueTIF Extends TopicInfo Hidden

Function Fragment_Thanks(ObjectReference akSpeakerRef)
	AG_Native.AdvRescueThanks(akSpeakerRef as Actor)
EndFunction

Function Fragment_Join(ObjectReference akSpeakerRef)
	AG_Native.AdvRescueJoin(akSpeakerRef as Actor)
EndFunction
