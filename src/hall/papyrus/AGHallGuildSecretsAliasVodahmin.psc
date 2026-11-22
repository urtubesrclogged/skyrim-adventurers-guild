; Vodahmin in Guild Secrets: his death ends the fight
ScriptName AGHallGuildSecretsAliasVodahmin Extends ReferenceAlias Hidden

Event OnDeath(Actor akKiller)
	(GetOwningQuest() as AGHallGuildSecretsQuestScript).VodahminDied()
EndEvent
