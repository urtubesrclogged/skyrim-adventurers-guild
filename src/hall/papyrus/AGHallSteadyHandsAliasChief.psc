; the bandits' leader at Embershard: his death
ScriptName AGHallSteadyHandsAliasChief Extends ReferenceAlias Hidden

Event OnDeath(Actor akKiller)
	(GetOwningQuest() as AGHallSteadyHandsQuestScript).ChiefDied()
EndEvent
