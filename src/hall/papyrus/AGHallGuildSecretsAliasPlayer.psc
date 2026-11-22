; the player in Guild Secrets: each load, the quest's mod event and polling again
ScriptName AGHallGuildSecretsAliasPlayer Extends ReferenceAlias Hidden

Event OnPlayerLoadGame()
	(GetOwningQuest() as AGHallGuildSecretsQuestScript).GameLoaded()
EndEvent
