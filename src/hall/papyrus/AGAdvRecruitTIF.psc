;/ Recruiting's answers (the adventurers expansion): when the adventurer's answer to "Want to join me?" (or to the choices
   after it) ends, it goes to the DLL (Recruit.cpp), which does the rest: 0 refused (final), 1 joins free, 2 the fee paid,
   3 the fight first (the challenge's fight, they alone against the player's side), 4 walked away from it, 5 not now.
   Fragment_Brawl keeps its name: the records name it. /;
ScriptName AGAdvRecruitTIF Extends TopicInfo Hidden

Function Fragment_Refuse(ObjectReference akSpeakerRef)
	AG_Native.AdvRecruitChoice(akSpeakerRef as Actor, 0)
EndFunction

Function Fragment_Join(ObjectReference akSpeakerRef)
	AG_Native.AdvRecruitChoice(akSpeakerRef as Actor, 1)
EndFunction

Function Fragment_Pay(ObjectReference akSpeakerRef)
	AG_Native.AdvRecruitChoice(akSpeakerRef as Actor, 2)
EndFunction

Function Fragment_Brawl(ObjectReference akSpeakerRef)
	AG_Native.AdvRecruitChoice(akSpeakerRef as Actor, 3)
EndFunction

Function Fragment_Walk(ObjectReference akSpeakerRef)
	AG_Native.AdvRecruitChoice(akSpeakerRef as Actor, 4)
EndFunction

Function Fragment_NotNow(ObjectReference akSpeakerRef)
	AG_Native.AdvRecruitChoice(akSpeakerRef as Actor, 5)
EndFunction
