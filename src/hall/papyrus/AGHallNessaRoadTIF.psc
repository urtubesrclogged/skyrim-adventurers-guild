; the begin of each of Nessa's road lines: the next one waits (AGHallNessaRoadScript.Commented)
ScriptName AGHallNessaRoadTIF Extends TopicInfo Hidden

Quest Property RoadQuest Auto

Function Fragment_Said(ObjectReference akSpeakerRef)
	(RoadQuest as AGHallNessaRoadScript).Commented()
EndFunction
