;/ The fragments of Guild Secrets' lines (AGHallGuildSecretsQuestScript has the logic). /;
ScriptName AGHallGuildSecretsTIF Extends TopicInfo Hidden

Quest Property GuildSecrets Auto

AGHallGuildSecretsQuestScript Function Q()
	Return GuildSecrets as AGHallGuildSecretsQuestScript
EndFunction

Function Fragment_Follow(ObjectReference akSpeakerRef)
	Q().Follow()
EndFunction

Function Fragment_DoorTalk(ObjectReference akSpeakerRef)
	Q().DoorTalk()
EndFunction

Function Fragment_Ready(ObjectReference akSpeakerRef)
	Q().Ready()
EndFunction

Function Fragment_Prepare(ObjectReference akSpeakerRef)
	Q().Prepare()
EndFunction

Function Fragment_Return(ObjectReference akSpeakerRef)
	Q().Returned()
EndFunction

Function Fragment_Hero(ObjectReference akSpeakerRef)
	Q().Hero()
EndFunction
