; Adventurers Guild - Copyright (C) 2026 urtubesrclogged
; SPDX-License-Identifier: GPL-3.0-or-later (with the additional permissions in EXCEPTIONS.md). NO WARRANTY.
; Source and license: https://github.com/urtubesrclogged/skyrim-adventurers-guild

ScriptName AG_SkyrimNetActions Extends Quest
{SkyrimNet custom actions for the Adventurers Guild (external/adventurersguild.skyrimnet/actions/*.yaml). Attached to
AG_GuildDialogueQuest. Each is called with the speaking NPC; AdventurersGuild.dll applies the same fees and checks as
the innkeeper dialogue, refuses anyone who is not one of the nine Guild reps, and says what each did in its log.}

Function OpenCounter_Execute(Actor akSpeaker)
	AG_Native.ActionOpenCounter(akSpeaker)
EndFunction

Function Register_Execute(Actor akSpeaker)
	AG_Native.ActionRegister(akSpeaker)
EndFunction

Function Promote_Execute(Actor akSpeaker)
	AG_Native.ActionPromote(akSpeaker)
EndFunction

Function Reports_Execute(Actor akSpeaker)
	AG_Native.ActionReports(akSpeaker)
EndFunction

Function ReplaceCard_Execute(Actor akSpeaker)
	AG_Native.ActionReplaceCard(akSpeaker)
EndFunction

; an adventurer showing the player their guild card: the card page opens for the player to read (1.5.0)
Function ShowCard_Execute(Actor akSpeaker)
	AG_Native.ActionShowCard(akSpeaker)
EndFunction

; any NPC (not a rep) deciding to become an adventurer
Function Join_Execute(Actor akSpeaker)
	AG_Native.ActionJoinGuild(akSpeaker)
EndFunction

; a random adventurer's (AdvActions.cpp): joining the player, as the menu's "Want to join me?" (the four AG_AdvJoinPlayer*
; actions: yes or no, free or for a fee)
Function AdvJoin_Execute(Actor akSpeaker)
	AG_Native.ActionAdv(akSpeaker, "Join")
EndFunction

; trading, as the menu's "Have anything to trade?": their wares open
Function AdvTrade_Execute(Actor akSpeaker)
	If AG_Native.ActionAdv(akSpeaker, "Trade") == "trading"
		akSpeaker.ShowBarterMenu()
	EndIf
EndFunction

; a party leader's job the player helps with, as the menu's "Got a job you could use some help with?" (both AG_AdvTagOfferJob*)
Function AdvJob_Execute(Actor akSpeaker)
	AG_Native.ActionAdv(akSpeaker, "Offer")
EndFunction

; a declined invitation taken up after all, as the menu's "Changed my mind."
Function AdvRejoin_Execute(Actor akSpeaker)
	AG_Native.ActionAdv(akSpeaker, "Rejoin")
EndFunction

; the player leads the walk, as the menu's "Allow me to lead the way."
Function AdvLead_Execute(Actor akSpeaker)
	AG_Native.ActionAdv(akSpeaker, "Lead")
EndFunction

; the player leaves the job, as the menu's "Change of plans."
Function AdvAbandon_Execute(Actor akSpeaker)
	AG_Native.ActionAdv(akSpeaker, "Abandon")
EndFunction
