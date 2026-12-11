; Adventurers Guild - Copyright (C) 2026 urtubesrclogged
; SPDX-License-Identifier: GPL-3.0-or-later (with the additional permissions in EXCEPTIONS.md). NO WARRANTY.
; Source and license: https://github.com/urtubesrclogged/skyrim-adventurers-guild

ScriptName AG_MCM Extends SKI_ConfigBase
{The Adventurers Guild MCM, written on SkyUI's own API (SkyUI 5 / SkyUI VR) - no MCM Helper. MCM Helper 1.6+ needs
SkyUI 6, which has no VR version, and every MCM Helper menu loses its pages there. Settings live in this script
(saved with the game) and are pushed into AdventurersGuild.dll on every load and every change.}

; ---- settings: the first time this script runs they start from AdventurersGuild.ini ([System], [Debug]), read by
; the DLL; from then on this script holds them and the ini is not consulted for this save ----
Bool bShowLabels = True
; before version 2 the three rank labels had a switch each; kept only so an older save can be carried over
Bool bShowGuild = True
Bool bShowThreat = True
Bool bShowLevel = True
Bool bLabelsCarriedOver = False
Bool bShowToast = True
Float fToastSeconds = 5.0
; Kept as "off" so that a game saved before 1.5.0, where this variable did not exist and so reads False, has the sounds ON.
Bool bToastSoundOff = False
; MCM > Audio > Notification sounds (version 6): 0 the Guild Drums, 1 Skyrim's own, 2 none. A game saved before it existed
; reads 0, the drums; one whose old switch was off is carried over to 2, once (bSoundSetCarried).
Int iSoundSet = 0
; MCM > Audio > Notification volume (1.5.0): -1 quieter, 0 default, 1 louder. A game saved before it existed reads 0.
Int iSoundVolume = 0
Bool bSoundSetCarried = False
; MCM > Audio (version 5), kept as "off" for the same reason: all three are ON in a game saved before they existed
Bool bGreetingsOff = False
Bool bInteractionsOff = False
Bool bRepLinesOff = False
Bool bFollowerCommentsOff = False
; MCM > Audio > Tavern chatter (2.0), "off" for the same reason: on in a game saved before it existed
Bool bTavernChatterOff = False
Bool bDetailedLog = False
; the key that opens the Guild Card: none until the player picks one (0 or less = none)
Int iCardKey = -1
Bool bRegistrationWasRunning = False
; the level of rank S (60..120). A new game takes the ini's (80); a save from before version 4 keeps 60, the levels
; it always had, and says so once
Int iSLevel = 60
Bool bSLevelSet = False
; MCM > Guild Hall (version 7, 2.0): what only the hall does, one switch each, kept as "off" so that every one is ON in a
; game saved before they existed (the 2.0 default). Index = AG_Native.SetHallOnly's: 0 registration, 1 promotion,
; 2 training, 3 Guild Boxes, 4 library, 5 spell tomes, 6 augments, 7 the party registry
Bool bHallRegistrationOff = False
Bool bHallPromotionOff = False
Bool bHallTrainingOff = False
Bool bHallBoxesOff = False
Bool bHallLibraryOff = False
Bool bHallTomesOff = False
Bool bHallAugmentsOff = False
Bool bHallPartiesOff = False
; followers who are not members join on recruitment (1.x) instead of being registered by hand (the 2.0 default)
Bool bFollowersOnRecruit = False
; MCM > Guild Hall > Promotion Trials (2.0): kept as "off", so a save from before it has the trials ON (the default)
Bool bTrialsOff = False
; MCM > Guild Hall > Visiting adventurers (2.0): kept as "off", so a save from before it has them ON (the default); visits a
; day kept plus one, so a save from before it (0) reads as the default 4
Bool bVisitorsOff = False
; MCM > NPC Adventurers > Random Adventurers and Random Adventuring Parties (2.0, version 9; on the Guild Hall page until version 10): which of the menu's values, kept
; plus one so a save from before them (0) reads as the default (100% and 25%). They replace the on/off switch above: a
; save that had it off takes 0% once, in OnVersionUpdate
Int iRandomAdventurers = 0
Int iRandomParties = 0
Bool bVisitorsCarried = False
; MCM > NPC Adventurers > Interactions (2.0, version 10; recruitment and trade added after it): each off everywhere, kept as
; "off" so that each is ON in a game saved before it existed. Index = AG_Native.SetAdvEncounter's: 0 rescues, 1 tag-alongs,
; 2 challenges, 3 recruitment, 4 trade
Bool bRescueOff = False
Bool bTagAlongOff = False
Bool bChallengesOff = False
Bool bRecruitOff = False
Bool bTradeOff = False
; Reputation for ranks (1.6.3): percent of guild.json's promotion Reputation, 50..200. A save from before it starts at
; 100 (and anything out of range reads as 100), which is what every game asked before
Int iRepScale = 100
; Work one rank above (1.6.3: version 7 there, 8 here, after the Guild Hall's 7). A save from before it takes the DLL's value once (the ini's), in OnVersionUpdate
Bool bWorkAbove = False
Bool bWorkAboveCarried = False
; The Notice Board's notices replaced when posted this long, untaken (2.0): kept as days with 0 read as the default 7, so
; a save from before it (0) has the default; -1 is Never
Int iNoticeRefresh = 0

; The MCM's text, in the game's language: SkyUI only reads the translation file of that language, with no English
; fallback, so the DLL gives the text (the translation's line, else English) and SkyUI shows it as it is
String Function T(String asKey)
	Return AG_Native.Tr(asKey)
EndFunction

Int Function GetVersion()
	Return 10
EndFunction

; Random Adventurers: 0, 50, 100, 150, 200 percent; Random Adventuring Parties: 0, 15, 25, 50, 75 percent of the groups
Int Function AdventurersPercent()
	Int[] values = new Int[5]
	values[0] = 0
	values[1] = 50
	values[2] = 100
	values[3] = 150
	values[4] = 200
	If iRandomAdventurers < 1 || iRandomAdventurers > 5
		Return 100
	EndIf
	Return values[iRandomAdventurers - 1]
EndFunction

Int Function PartiesPercent()
	Int[] values = new Int[5]
	values[0] = 0
	values[1] = 15
	values[2] = 25
	values[3] = 50
	values[4] = 75
	If iRandomParties < 1 || iRandomParties > 5
		Return 25
	EndIf
	Return values[iRandomParties - 1]
EndFunction

String[] Function AdventurersNames()
	String[] names = new String[5]
	names[0] = "0%"
	names[1] = "50%"
	names[2] = "100%"
	names[3] = "150%"
	names[4] = "200%"
	Return names
EndFunction

String[] Function PartiesNames()
	String[] names = new String[5]
	names[0] = "0%"
	names[1] = "15%"
	names[2] = "25%"
	names[3] = "50%"
	names[4] = "75%"
	Return names
EndFunction

Event OnConfigInit()
	ModName = T("$AG_MCM_ModName")
	SetPages()
	bShowLabels = AG_Native.GetShowGuildRank() || AG_Native.GetShowThreatRank() || AG_Native.GetShowLevelSuffix()
	bLabelsCarriedOver = True  ; a first install has nothing older to carry over
	bShowToast = AG_Native.GetShowRankUpToast()
	fToastSeconds = AG_Native.GetToastSeconds()
	iSoundSet = AG_Native.GetNoticeSoundSet()
	bSoundSetCarried = True
	iSoundVolume = AG_Native.GetNoticeVolume()
	bDetailedLog = AG_Native.GetDetailedLog()
	iSLevel = AG_Native.GetDefaultSLevel()
	bSLevelSet = True
	iRepScale = AG_Native.GetDefaultRepScale()
	bWorkAbove = AG_Native.GetDefaultWorkAbove()
	bWorkAboveCarried = True
	bVisitorsCarried = True
	Apply()
	RegisterCardAction()
EndEvent

Event OnVersionUpdate(Int a_version)
	SetPages()
	; version 9: Random Adventurers replaces the visiting adventurers' on/off switch. A save that had it off takes 0%. Once only.
	If !bVisitorsCarried
		bVisitorsCarried = True
		If bVisitorsOff
			iRandomAdventurers = 1
			bVisitorsOff = False
		EndIf
		Apply()
	EndIf
	; version 8 (7 in 1.6.3): work one rank above. A save from before it starts from what the DLL holds (the ini's default). Once only.
	If !bWorkAboveCarried
		bWorkAboveCarried = True
		bWorkAbove = AG_Native.GetWorkAbove()
		Apply()
	EndIf
	; version 6: the notices' sounds are a choice of three. Sounds that had been turned off stay off. Once only.
	If !bSoundSetCarried
		bSoundSetCarried = True
		If bToastSoundOff
			iSoundSet = 2
		EndIf
		Apply()
	EndIf
	; version 2: one switch for all three labels - on if any of the old three was. Once only: a later version update
	; must not overwrite the player's choice with the old switches again.
	If !bLabelsCarriedOver
		bLabelsCarriedOver = True
		bShowLabels = bShowGuild || bShowThreat || bShowLevel
		Apply()
	EndIf
	; version 4: the level of rank S. A save from before 1.4.0 keeps the levels it had (S at 60), and says so; anything
	; else takes the default. Once only. The DLL says which it is (1.5.2): on a new game Skyrim can run this before
	; OnConfigInit (a start-game quest gets OnInit twice, on two threads), so "not set yet" alone does not mean an old save.
	If !bSLevelSet
		bSLevelSet = True
		If AG_Native.IsSaveFromBefore140()
			iSLevel = 60
			Apply()
			AG_Native.NoticeRankLevelsKept()
		Else
			iSLevel = AG_Native.GetDefaultSLevel()
			Apply()
		EndIf
	EndIf
EndEvent

Event OnGameReload()
	ModName = T("$AG_MCM_ModName")
	SetPages()
	Parent.OnGameReload()
	Apply()
	RegisterCardAction()
EndEvent

; The mod event "AG_OpenGuildCard" opens (or closes) the Guild Card: any mod can send it. With VRIK installed it is
; also offered as a gesture action in VRIK's own MCM, since a VRIK gesture cannot press an arbitrary key.
Function RegisterCardAction()
	RegisterForModEvent("AG_OpenGuildCard", "OnOpenGuildCard")
	If Game.GetModByName("vrik.esp") != 255
		VRIK.VrikAddGestureAction("AG_OpenGuildCard", "Adventurers Guild: Guild Card")
	EndIf
EndFunction

; a plain Function: a mod event is dispatched by function name
Function OnOpenGuildCard(String asEvent, String asArg, Float afArg, Form akSender)
	AG_Native.ToggleGuildCard()
EndFunction

Function SetPages()
	Pages = new String[5]
	Pages[0] = T("$AG_MCM_System")
	Pages[1] = T("$AG_MCM_Hall")
	Pages[2] = T("$AG_MCM_Adv")
	Pages[3] = T("$AG_MCM_Audio")
	Pages[4] = T("$AG_MCM_Debug")
EndFunction

; Pushes every setting into the DLL. Cheap and idempotent.
Function Apply()
	AG_Native.SetShowGuildRank(bShowLabels)
	AG_Native.SetShowThreatRank(bShowLabels)
	AG_Native.SetShowLevelSuffix(bShowLabels)
	AG_Native.SetShowRankUpToast(bShowToast)
	AG_Native.SetToastSeconds(fToastSeconds)
	AG_Native.SetNoticeSoundSet(iSoundSet)
	AG_Native.SetNoticeVolume(iSoundVolume)
	AG_Native.SetAudioOption(1, !bGreetingsOff)
	AG_Native.SetAudioOption(2, !bInteractionsOff)
	AG_Native.SetAudioOption(3, !bRepLinesOff)
	AG_Native.SetAudioOption(4, !bFollowerCommentsOff)
	AG_Native.SetAudioOption(5, !bTavernChatterOff)
	AG_Native.SetDetailedLog(bDetailedLog)
	AG_Native.SetCardHotkey(iCardKey)
	If bSLevelSet
		AG_Native.SetSLevel(iSLevel)
	EndIf
	Int i = 0
	While i < 8
		AG_Native.SetHallOnly(i, !HallOff(i))
		i += 1
	EndWhile
	AG_Native.SetFollowersByHand(!bFollowersOnRecruit)
	AG_Native.SetPromotionTrials(!bTrialsOff)
	AG_Native.SetRandomAdventurers(AdventurersPercent())
	AG_Native.SetRandomParties(PartiesPercent())
	AG_Native.SetAdvEncounter(0, !bRescueOff)
	AG_Native.SetAdvEncounter(1, !bTagAlongOff)
	AG_Native.SetAdvEncounter(2, !bChallengesOff)
	AG_Native.SetAdvEncounter(3, !bRecruitOff)
	AG_Native.SetAdvEncounter(4, !bTradeOff)
	If iRepScale < 50 || iRepScale > 200
		iRepScale = 100
	EndIf
	AG_Native.SetRepScale(iRepScale)
	AG_Native.SetWorkAbove(bWorkAbove)
	AG_Native.SetNoticeRefreshDays(NoticeRefreshDays())
EndFunction

Event OnPageReset(String a_page)
	SetCursorFillMode(TOP_TO_BOTTOM)
	; "" is what SkyUI asks for when the mod is first selected, before a page is clicked: the System page is shown
	; then, so the menu does not open on an empty panel (it looked broken to a player; 1.4.3)
	If a_page == "" || a_page == Pages[0]
		AddHeaderOption(T("$AG_MCM_System_Labels_Header"), OPTION_FLAG_NONE)
		AddToggleOptionST("Labels", T("$AG_MCM_System_bShowLabels_Text"), bShowLabels, OPTION_FLAG_NONE)
		AddEmptyOption()
		AddHeaderOption(T("$AG_MCM_System_Notices_Header"), OPTION_FLAG_NONE)
		AddToggleOptionST("Toast", T("$AG_MCM_System_bShowNotices_Text"), bShowToast, OPTION_FLAG_NONE)
		AddSliderOptionST("ToastSeconds", T("$AG_MCM_System_fNoticeSeconds_Text"), fToastSeconds, "{0} s", OPTION_FLAG_NONE)
		AddEmptyOption()
		AddHeaderOption(T("$AG_MCM_System_Card_Header"), OPTION_FLAG_NONE)
		AddKeyMapOptionST("CardKey", T("$AG_MCM_System_iCardKey_Text"), CardKeyShown(), OPTION_FLAG_WITH_UNMAP)
		; right-hand column: the level of rank S, and the level each rank then needs (read-only)
		SetCursorPosition(1)
		AddHeaderOption(T("$AG_MCM_System_Ranks_Header"), OPTION_FLAG_NONE)
		AddSliderOptionST("SLevel", T("$AG_MCM_System_iSLevel_Text"), iSLevel, "{0}", OPTION_FLAG_NONE)
		AddSliderOptionST("RepScale", T("$AG_MCM_System_iRepScale_Text"), iRepScale, "{0}%", OPTION_FLAG_NONE)
		AddToggleOptionST("WorkAbove", T("$AG_MCM_System_bWorkAbove_Text"), bWorkAbove, OPTION_FLAG_NONE)
		Int noticeFlag = OPTION_FLAG_NONE
		If !AG_Native.GetNoticeBoardActive()
			noticeFlag = OPTION_FLAG_DISABLED  ; without The Notice Board there are no notices to refresh
		EndIf
		AddMenuOptionST("NoticeRefresh", T("$AG_MCM_System_iNoticeRefresh_Text"), NoticeRefreshNames()[NoticeRefreshIndex()], noticeFlag)
		AddEmptyOption()
		AddHeaderOption(T("$AG_MCM_System_RankLevels_Header"), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankD_Text"), AG_Native.GetRankLevel(1), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankC_Text"), AG_Native.GetRankLevel(2), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankB_Text"), AG_Native.GetRankLevel(3), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankA_Text"), AG_Native.GetRankLevel(4), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankS_Text"), AG_Native.GetRankLevel(5), OPTION_FLAG_NONE)
		AddEmptyOption()
		AddHeaderOption(T("$AG_MCM_System_RankRep_Header"), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankD_Text"), AG_Native.GetRankReputation(1), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankC_Text"), AG_Native.GetRankReputation(2), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankB_Text"), AG_Native.GetRankReputation(3), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankA_Text"), AG_Native.GetRankReputation(4), OPTION_FLAG_NONE)
		AddTextOption(T("$AG_MCM_System_RankS_Text"), AG_Native.GetRankReputation(5), OPTION_FLAG_NONE)
	ElseIf a_page == Pages[1]
		; (2.0 release plan, 2026-11-08) without the hall's plugin these switches do nothing: greyed, the status on the right says why
		Int hallFlag = OPTION_FLAG_NONE
		If !AG_Native.GetGuildHallLoaded()
			hallFlag = OPTION_FLAG_DISABLED
		EndIf
		AddHeaderOption(T("$AG_MCM_Hall_Only_Header"), OPTION_FLAG_NONE)
		AddToggleOptionST("HallRegistration", T("$AG_MCM_Hall_Registration_Text"), !bHallRegistrationOff, hallFlag)
		AddToggleOptionST("HallPromotion", T("$AG_MCM_Hall_Promotion_Text"), !bHallPromotionOff, hallFlag)
		AddToggleOptionST("HallTraining", T("$AG_MCM_Hall_Training_Text"), !bHallTrainingOff, hallFlag)
		AddToggleOptionST("HallBoxes", T("$AG_MCM_Hall_Boxes_Text"), !bHallBoxesOff, hallFlag)
		AddToggleOptionST("HallLibrary", T("$AG_MCM_Hall_Library_Text"), !bHallLibraryOff, hallFlag)
		AddToggleOptionST("HallTomes", T("$AG_MCM_Hall_Tomes_Text"), !bHallTomesOff, hallFlag)
		AddToggleOptionST("HallAugments", T("$AG_MCM_Hall_Augments_Text"), !bHallAugmentsOff, hallFlag)
		AddToggleOptionST("HallParties", T("$AG_MCM_Hall_Parties_Text"), !bHallPartiesOff, hallFlag)
		; right-hand column: whether the hall is there at all (without it, every counter does everything), and followers
		SetCursorPosition(1)
		AddHeaderOption(T("$AG_MCM_Hall_Status_Header"), OPTION_FLAG_NONE)
		If AG_Native.GetGuildHallLoaded()
			AddTextOptionST("HallStatus", T("$AG_MCM_Hall_Status_Text"), T("$AG_MCM_Hall_Installed"), OPTION_FLAG_NONE)
		Else
			AddTextOptionST("HallStatus", T("$AG_MCM_Hall_Status_Text"), T("$AG_MCM_Hall_Missing"), OPTION_FLAG_NONE)
		EndIf
		AddEmptyOption()
		AddHeaderOption(T("$AG_MCM_Hall_Followers_Header"), OPTION_FLAG_NONE)
		AddToggleOptionST("FollowersByHand", T("$AG_MCM_Hall_bFollowersByHand_Text"), !bFollowersOnRecruit, OPTION_FLAG_NONE)
		AddEmptyOption()
		AddHeaderOption(T("$AG_MCM_Hall_Trials_Header"), OPTION_FLAG_NONE)
		AddToggleOptionST("PromotionTrials", T("$AG_MCM_Hall_bTrials_Text"), !bTrialsOff, hallFlag)
	ElseIf a_page == Pages[2]
		; (2.0) the adventurers live in the hall's plugin: without it nothing here does anything, greyed
		Int advFlag = OPTION_FLAG_NONE
		If !AG_Native.GetGuildHallLoaded()
			advFlag = OPTION_FLAG_DISABLED
		EndIf
		AddHeaderOption(T("$AG_MCM_Adv_Frequency_Header"), OPTION_FLAG_NONE)
		AddMenuOptionST("RandomAdventurers", T("$AG_MCM_Hall_iRandomAdventurers_Text"), AdventurersPercent() + "%", advFlag)
		AddMenuOptionST("RandomParties", T("$AG_MCM_Hall_iRandomParties_Text"), PartiesPercent() + "%", advFlag)
		SetCursorPosition(1)
		AddHeaderOption(T("$AG_MCM_Adv_Interactions_Header"), OPTION_FLAG_NONE)
		AddToggleOptionST("AdvChallenges", T("$AG_MCM_Adv_bChallenges_Text"), !bChallengesOff, advFlag)
		AddToggleOptionST("AdvRecruit", T("$AG_MCM_Adv_bRecruit_Text"), !bRecruitOff, advFlag)
		AddToggleOptionST("AdvRescue", T("$AG_MCM_Adv_bRescue_Text"), !bRescueOff, advFlag)
		AddToggleOptionST("AdvTagAlong", T("$AG_MCM_Adv_bTagAlong_Text"), !bTagAlongOff, advFlag)
		AddToggleOptionST("AdvTrade", T("$AG_MCM_Adv_bTrade_Text"), !bTradeOff, advFlag)
	ElseIf a_page == Pages[3]
		AddHeaderOption(T("$AG_MCM_Audio_Sounds_Header"), OPTION_FLAG_NONE)
		AddMenuOptionST("SoundSet", T("$AG_MCM_Audio_iSoundSet_Text"), SoundSetName(iSoundSet), OPTION_FLAG_NONE)
		AddMenuOptionST("SoundVolume", T("$AG_MCM_Audio_iSoundVolume_Text"), SoundVolumeNames()[iSoundVolume + 1], OPTION_FLAG_NONE)
		; the game's own sounds chosen, and another mod has replaced some of them: those notices are silent (one line for any number)
		If iSoundSet == 1 && AG_Native.GetSkyrimSoundsReplaced()
			AddTextOptionST("SoundsReplaced", T("$AG_MCM_Audio_Replaced_Text"), "", OPTION_FLAG_NONE)
		EndIf
		AddEmptyOption()
		AddHeaderOption(T("$AG_MCM_Audio_Voices_Header"), OPTION_FLAG_NONE)
		AddToggleOptionST("Greetings", T("$AG_MCM_Audio_bGreetings_Text"), !bGreetingsOff, OPTION_FLAG_NONE)
		AddToggleOptionST("FollowerComments", T("$AG_MCM_Audio_bFollowerComments_Text"), !bFollowerCommentsOff, OPTION_FLAG_NONE)
		AddToggleOptionST("Interactions", T("$AG_MCM_Audio_bInteractions_Text"), !bInteractionsOff, OPTION_FLAG_NONE)
		AddToggleOptionST("RepLines", T("$AG_MCM_Audio_bRepLines_Text"), !bRepLinesOff, OPTION_FLAG_NONE)
		; right-hand column: the Guild Hall's own sound (greyed without the hall's plugin)
		Int hallSoundFlag = OPTION_FLAG_NONE
		If !AG_Native.GetGuildHallLoaded()
			hallSoundFlag = OPTION_FLAG_DISABLED
		EndIf
		SetCursorPosition(1)
		AddHeaderOption(T("$AG_MCM_Audio_Hall_Header"), OPTION_FLAG_NONE)
		AddToggleOptionST("TavernChatter", T("$AG_MCM_Audio_bTavernChatter_Text"), !bTavernChatterOff, hallSoundFlag)
	ElseIf a_page == Pages[4]
		AddHeaderOption(T("$AG_MCM_Debug_Log_Header"), OPTION_FLAG_NONE)
		AddToggleOptionST("DetailedLog", T("$AG_MCM_Debug_bDetailedLog_Text"), bDetailedLog, OPTION_FLAG_NONE)
		AddTextOptionST("LogStatus", T("$AG_MCM_Debug_LogStatus_Text"), "", OPTION_FLAG_NONE)
		AddEmptyOption()
		AddHeaderOption(T("$AG_MCM_Debug_Rank_Header"), OPTION_FLAG_NONE)
		AddTextOptionST("RankReset", T("$AG_MCM_Debug_RankReset_Text"), "", OPTION_FLAG_NONE)
		AddEmptyOption()
		AddHeaderOption(T("$AG_MCM_Debug_Uninstall_Header"), OPTION_FLAG_NONE)
		AddTextOptionST("Prepare", T("$AG_MCM_Debug_Prepare_Text"), "", OPTION_FLAG_NONE)
		AddTextOptionST("Cancel", T("$AG_MCM_Debug_Cancel_Text"), "", OPTION_FLAG_NONE)
		; right-hand column: the optional mods this one works with, and what the DLL found of each (read-only)
		SetCursorPosition(1)
		AddHeaderOption(T("$AG_MCM_Debug_Mods_Header"), OPTION_FLAG_NONE)
		String[] names = AG_Native.GetIntegrationNames()
		String[] found = AG_Native.GetIntegrationStates()
		Int i = 0
		While i < names.Length && i < found.Length
			AddTextOption(names[i], found[i], OPTION_FLAG_NONE)
			i += 1
		EndWhile
	EndIf
EndEvent

; ---- System: rank labels (one switch for the three of them), Guild notices ----
State Labels
	Event OnSelectST()
		bShowLabels = !bShowLabels
		SetToggleOptionValueST(bShowLabels, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bShowLabels = True
		SetToggleOptionValueST(bShowLabels, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_System_bShowLabels_Help"))
	EndEvent
EndState

State Greetings
	Event OnSelectST()
		bGreetingsOff = !bGreetingsOff
		SetToggleOptionValueST(!bGreetingsOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bGreetingsOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Audio_bGreetings_Help"))
	EndEvent
EndState

State FollowerComments
	Event OnSelectST()
		bFollowerCommentsOff = !bFollowerCommentsOff
		SetToggleOptionValueST(!bFollowerCommentsOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bFollowerCommentsOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Audio_bFollowerComments_Help"))
	EndEvent
EndState

State Interactions
	Event OnSelectST()
		bInteractionsOff = !bInteractionsOff
		SetToggleOptionValueST(!bInteractionsOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bInteractionsOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Audio_bInteractions_Help"))
	EndEvent
EndState

State RepLines
	Event OnSelectST()
		bRepLinesOff = !bRepLinesOff
		SetToggleOptionValueST(!bRepLinesOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bRepLinesOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Audio_bRepLines_Help"))
	EndEvent
EndState

State TavernChatter
	Event OnSelectST()
		bTavernChatterOff = !bTavernChatterOff
		SetToggleOptionValueST(!bTavernChatterOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bTavernChatterOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Audio_bTavernChatter_Help"))
	EndEvent
EndState

; ---- Guild Hall (2.0): what only the hall does, and followers registered by hand ----
Bool Function HallOff(Int i)
	If i == 0
		Return bHallRegistrationOff
	ElseIf i == 1
		Return bHallPromotionOff
	ElseIf i == 2
		Return bHallTrainingOff
	ElseIf i == 3
		Return bHallBoxesOff
	ElseIf i == 4
		Return bHallLibraryOff
	ElseIf i == 5
		Return bHallTomesOff
	ElseIf i == 6
		Return bHallAugmentsOff
	ElseIf i == 7
		Return bHallPartiesOff
	EndIf
	Return False
EndFunction

Function SetHallOff(Int i, Bool abOff)
	If i == 0
		bHallRegistrationOff = abOff
	ElseIf i == 1
		bHallPromotionOff = abOff
	ElseIf i == 2
		bHallTrainingOff = abOff
	ElseIf i == 3
		bHallBoxesOff = abOff
	ElseIf i == 4
		bHallLibraryOff = abOff
	ElseIf i == 5
		bHallTomesOff = abOff
	ElseIf i == 6
		bHallAugmentsOff = abOff
	ElseIf i == 7
		bHallPartiesOff = abOff
	EndIf
EndFunction

; a hall toggle's three events, shared by its state
Function HallSelect(Int i)
	SetHallOff(i, !HallOff(i))
	SetToggleOptionValueST(!HallOff(i), False, "")
	Apply()
EndFunction
Function HallDefault(Int i)
	SetHallOff(i, False)
	SetToggleOptionValueST(True, False, "")
	Apply()
EndFunction

State HallRegistration
	Event OnSelectST()
		HallSelect(0)
	EndEvent
	Event OnDefaultST()
		HallDefault(0)
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_Registration_Help"))
	EndEvent
EndState

State HallPromotion
	Event OnSelectST()
		HallSelect(1)
	EndEvent
	Event OnDefaultST()
		HallDefault(1)
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_Promotion_Help"))
	EndEvent
EndState

State HallTraining
	Event OnSelectST()
		HallSelect(2)
	EndEvent
	Event OnDefaultST()
		HallDefault(2)
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_Training_Help"))
	EndEvent
EndState

State HallBoxes
	Event OnSelectST()
		HallSelect(3)
	EndEvent
	Event OnDefaultST()
		HallDefault(3)
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_Boxes_Help"))
	EndEvent
EndState

State HallLibrary
	Event OnSelectST()
		HallSelect(4)
	EndEvent
	Event OnDefaultST()
		HallDefault(4)
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_Library_Help"))
	EndEvent
EndState

State HallTomes
	Event OnSelectST()
		HallSelect(5)
	EndEvent
	Event OnDefaultST()
		HallDefault(5)
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_Tomes_Help"))
	EndEvent
EndState

State HallAugments
	Event OnSelectST()
		HallSelect(6)
	EndEvent
	Event OnDefaultST()
		HallDefault(6)
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_Augments_Help"))
	EndEvent
EndState

State HallParties
	Event OnSelectST()
		HallSelect(7)
	EndEvent
	Event OnDefaultST()
		HallDefault(7)
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_Parties_Help"))
	EndEvent
EndState

State HallStatus
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_Status_Help"))
	EndEvent
EndState

State FollowersByHand
	Event OnSelectST()
		bFollowersOnRecruit = !bFollowersOnRecruit
		SetToggleOptionValueST(!bFollowersOnRecruit, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bFollowersOnRecruit = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_bFollowersByHand_Help"))
	EndEvent
EndState

String[] Function SoundSetNames()
	String[] names = new String[3]
	names[0] = T("$AG_MCM_Audio_SoundSet_Drums")
	names[1] = T("$AG_MCM_Audio_SoundSet_Skyrim")
	names[2] = T("$AG_MCM_Audio_SoundSet_None")
	Return names
EndFunction

String Function SoundSetName(Int aiSet)
	Return SoundSetNames()[aiSet]
EndFunction

String[] Function SoundVolumeNames()
	String[] names = new String[3]
	names[0] = T("$AG_MCM_Audio_SoundVolume_Quieter")
	names[1] = T("$AG_MCM_Audio_SoundVolume_Default")
	names[2] = T("$AG_MCM_Audio_SoundVolume_Louder")
	Return names
EndFunction

State SoundsReplaced
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Audio_Replaced_Help"))
	EndEvent
EndState

State SoundVolume
	Event OnMenuOpenST()
		SetMenuDialogOptions(SoundVolumeNames())
		SetMenuDialogStartIndex(iSoundVolume + 1)
		SetMenuDialogDefaultIndex(1)
	EndEvent
	Event OnMenuAcceptST(Int a_index)
		If a_index >= 0 && a_index <= 2
			iSoundVolume = a_index - 1
			SetMenuOptionValueST(SoundVolumeNames()[a_index], False, "")
			Apply()
		EndIf
	EndEvent
	Event OnDefaultST()
		iSoundVolume = 0
		SetMenuOptionValueST(SoundVolumeNames()[1], False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Audio_iSoundVolume_Help"))
	EndEvent
EndState

State SoundSet
	Event OnMenuOpenST()
		SetMenuDialogOptions(SoundSetNames())
		SetMenuDialogStartIndex(iSoundSet)
		SetMenuDialogDefaultIndex(0)
	EndEvent
	Event OnMenuAcceptST(Int a_index)
		If a_index >= 0 && a_index <= 2
			iSoundSet = a_index
			SetMenuOptionValueST(SoundSetName(iSoundSet), False, "")
			Apply()
			ForcePageReset()  ; the replaced-sounds warning shows for Skyrim only
		EndIf
	EndEvent
	Event OnDefaultST()
		iSoundSet = 0
		SetMenuOptionValueST(SoundSetName(iSoundSet), False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Audio_iSoundSet_Help"))
	EndEvent
EndState

State Toast
	Event OnSelectST()
		bShowToast = !bShowToast
		SetToggleOptionValueST(bShowToast, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bShowToast = True
		SetToggleOptionValueST(bShowToast, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_System_bShowNotices_Help"))
	EndEvent
EndState

; ---- System: the level of rank S. One table for the player's promotions and for every threat, dungeon and adventurer ----
State SLevel
	Event OnSliderOpenST()
		SetSliderDialogStartValue(iSLevel)
		SetSliderDialogDefaultValue(AG_Native.GetDefaultSLevel())
		SetSliderDialogRange(60.0, 120.0)
		SetSliderDialogInterval(10.0)
	EndEvent
	Event OnSliderAcceptST(Float a_value)
		iSLevel = a_value as Int
		Apply()
		ForcePageReset()  ; the five levels beneath it
	EndEvent
	Event OnDefaultST()
		iSLevel = AG_Native.GetDefaultSLevel()
		Apply()
		ForcePageReset()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_System_iSLevel_Help"))
	EndEvent
EndState

; ---- System: the Reputation each promotion asks for, as a percent of guild.json's (1.6.3) ----
State RepScale
	Event OnSliderOpenST()
		SetSliderDialogStartValue(iRepScale)
		SetSliderDialogDefaultValue(AG_Native.GetDefaultRepScale())
		SetSliderDialogRange(50.0, 200.0)
		SetSliderDialogInterval(25.0)
	EndEvent
	Event OnSliderAcceptST(Float a_value)
		iRepScale = a_value as Int
		Apply()
		ForcePageReset()  ; the five Reputation rows beneath
	EndEvent
	Event OnDefaultST()
		iRepScale = AG_Native.GetDefaultRepScale()
		Apply()
		ForcePageReset()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_System_iRepScale_Help"))
	EndEvent
EndState

; ---- System: missives, notices and dungeon intel one rank above the player's (1.6.3) ----
State WorkAbove
	Event OnSelectST()
		bWorkAbove = !bWorkAbove
		SetToggleOptionValueST(bWorkAbove, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bWorkAbove = AG_Native.GetDefaultWorkAbove()
		SetToggleOptionValueST(bWorkAbove, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_System_bWorkAbove_Help"))
	EndEvent
EndState

; ---- System: The Notice Board's notices replaced after a while on the board, untaken (2.0) ----
Int Function NoticeRefreshDays()
	If iNoticeRefresh == 0
		Return 7
	ElseIf iNoticeRefresh < 0
		Return 0
	EndIf
	Return iNoticeRefresh
EndFunction

Int Function NoticeRefreshIndex()
	Int days = NoticeRefreshDays()
	If days == 0
		Return 0
	ElseIf days == 3
		Return 1
	EndIf
	Return 2
EndFunction

String[] Function NoticeRefreshNames()
	String[] names = new String[3]
	names[0] = T("$AG_MCM_System_NoticeRefresh_Never")
	names[1] = T("$AG_MCM_System_NoticeRefresh_3")
	names[2] = T("$AG_MCM_System_NoticeRefresh_7")
	Return names
EndFunction

State NoticeRefresh
	Event OnMenuOpenST()
		SetMenuDialogOptions(NoticeRefreshNames())
		SetMenuDialogStartIndex(NoticeRefreshIndex())
		SetMenuDialogDefaultIndex(2)
	EndEvent
	Event OnMenuAcceptST(Int a_index)
		If a_index == 0
			iNoticeRefresh = -1
		ElseIf a_index == 1
			iNoticeRefresh = 3
		ElseIf a_index == 2
			iNoticeRefresh = 7
		Else
			Return
		EndIf
		SetMenuOptionValueST(NoticeRefreshNames()[NoticeRefreshIndex()], False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		iNoticeRefresh = 7
		SetMenuOptionValueST(NoticeRefreshNames()[NoticeRefreshIndex()], False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_System_iNoticeRefresh_Help"))
	EndEvent
EndState

State ToastSeconds
	Event OnSliderOpenST()
		SetSliderDialogStartValue(fToastSeconds)
		SetSliderDialogDefaultValue(5.0)
		SetSliderDialogRange(2.0, 15.0)
		SetSliderDialogInterval(1.0)
	EndEvent
	Event OnSliderAcceptST(Float a_value)
		fToastSeconds = a_value
		SetSliderOptionValueST(fToastSeconds, "{0} s", False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		fToastSeconds = 5.0
		SetSliderOptionValueST(fToastSeconds, "{0} s", False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_System_fNoticeSeconds_Help"))
	EndEvent
EndState

; ---- System: the key that opens the Guild Card. None by default, so it cannot collide with another mod's key;
; SkyUI reports a cleared key as -1. ----
Int Function CardKeyShown()
	If iCardKey > 0
		Return iCardKey
	EndIf
	Return -1
EndFunction

State CardKey
	Event OnKeyMapChangeST(Int a_keyCode, String a_conflictControl, String a_conflictName)
		If a_keyCode > 0 && a_conflictControl != ""
			String other = a_conflictControl
			If a_conflictName != ""
				other = a_conflictControl + " (" + a_conflictName + ")"
			EndIf
			If !ShowMessage(AG_Native.CardKeyConflictText(other), True, T("$AG_MCM_Debug_Yes"), T("$AG_MCM_Debug_No"))
				Return
			EndIf
		EndIf
		iCardKey = a_keyCode
		SetKeyMapOptionValueST(CardKeyShown(), False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		iCardKey = -1
		SetKeyMapOptionValueST(-1, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_System_iCardKey_Help"))
	EndEvent
EndState

; ---- Debug: the detailed support log (each kill, each counter action) ----
State DetailedLog
	Event OnSelectST()
		bDetailedLog = !bDetailedLog
		SetToggleOptionValueST(bDetailedLog, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bDetailedLog = False
		SetToggleOptionValueST(bDetailedLog, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Debug_bDetailedLog_Help"))
	EndEvent
EndState

; ---- Debug: what the NPC adventurers and the hall's outdoor navmesh hold now, written to the log ----
State LogStatus
	Event OnSelectST()
		ShowMessage(AG_Native.LogStatus(), False, "$Accept", "$Cancel")
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Debug_LogStatus_Help"))
	EndEvent
EndState

; ---- Debug, uninstalling: the DLL takes back every ability, perk and item of ours and stays dormant; here the Guild's
; quests stop, so its dialogue is gone too. Cancel restarts them (the registration quest only if it was running). ----
State Prepare
	Event OnSelectST()
		If AG_Native.IsPreparedForUninstall()
			ShowMessage(AG_Native.UninstallText(1), False, "$Accept", "$Cancel")
			Return
		EndIf
		If !ShowMessage(AG_Native.UninstallText(0), True, T("$AG_MCM_Debug_Yes"), T("$AG_MCM_Debug_No"))
			Return
		EndIf
		String report = AG_Native.PrepareUninstall()
		If !AG_Native.IsPreparedForUninstall()   ; refused (2.0: inside the Guild Hall): the quests stay as they are
			ShowMessage(report, False, "$Accept", "$Cancel")
			Return
		EndIf
		Quest reg = Game.GetFormFromFile(0x810, "AdventurersGuild.esp") as Quest
		bRegistrationWasRunning = reg && reg.IsRunning()
		SetGuildQuests(False)
		ShowMessage(report, False, "$Accept", "$Cancel")
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Debug_Prepare_Help"))
	EndEvent
EndState

; ---- Debug: the guild rank your level alone gives, with the Reputation that rank starts at (the DLL words both
; messages, in the game's language) ----
State RankReset
	Event OnSelectST()
		If !AG_Native.IsRegistered()
			ShowMessage(AG_Native.RankResetText(), False, "$Accept", "$Cancel")
			Return
		EndIf
		If !ShowMessage(AG_Native.RankResetText(), True, "$Accept", "$Cancel")
			Return
		EndIf
		ShowMessage(AG_Native.RecalculateRank(), False, "$Accept", "$Cancel")
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Debug_RankReset_Help"))
	EndEvent
EndState

State Cancel
	Event OnSelectST()
		If !AG_Native.IsPreparedForUninstall()
			ShowMessage(AG_Native.UninstallText(2), False, "$Accept", "$Cancel")
			Return
		EndIf
		String report = AG_Native.CancelUninstall()
		SetGuildQuests(True)
		ShowMessage(report, False, "$Accept", "$Cancel")
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Debug_Cancel_Help"))
	EndEvent
EndState

; the Guild's dialogue at innkeepers (0x804), the world's greetings (0x8C0) and the registration quest (0x810)
Function SetGuildQuests(Bool abRunning)
	Int[] ids = new Int[3]
	ids[0] = 0x804
	ids[1] = 0x8C0
	ids[2] = 0x810
	Int i = 0
	While i < ids.Length
		Quest q = Game.GetFormFromFile(ids[i], "AdventurersGuild.esp") as Quest
		If q
			If !abRunning
				q.Stop()
			ElseIf ids[i] != 0x810 || bRegistrationWasRunning
				q.Start()
			EndIf
		EndIf
		i += 1
	EndWhile
EndFunction

; MCM > NPC Adventurers > Random Adventurers: how many adventurers come, at the hall and on the road (0% none)
State RandomAdventurers
	Event OnMenuOpenST()
		SetMenuDialogOptions(AdventurersNames())
		Int i = iRandomAdventurers - 1
		If i < 0 || i > 4
			i = 2
		EndIf
		SetMenuDialogStartIndex(i)
		SetMenuDialogDefaultIndex(2)
	EndEvent
	Event OnMenuAcceptST(Int a_index)
		If a_index >= 0 && a_index <= 4
			iRandomAdventurers = a_index + 1
			SetMenuOptionValueST(AdventurersPercent() + "%", False, "")
			Apply()
		EndIf
	EndEvent
	Event OnDefaultST()
		iRandomAdventurers = 3
		SetMenuOptionValueST(AdventurersPercent() + "%", False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_iRandomAdventurers_Help"))
	EndEvent
EndState

; MCM > NPC Adventurers > Random Adventuring Parties: the share of the groups met that are a party of two to four
State RandomParties
	Event OnMenuOpenST()
		SetMenuDialogOptions(PartiesNames())
		Int i = iRandomParties - 1
		If i < 0 || i > 4
			i = 2
		EndIf
		SetMenuDialogStartIndex(i)
		SetMenuDialogDefaultIndex(2)
	EndEvent
	Event OnMenuAcceptST(Int a_index)
		If a_index >= 0 && a_index <= 4
			iRandomParties = a_index + 1
			SetMenuOptionValueST(PartiesPercent() + "%", False, "")
			Apply()
		EndIf
	EndEvent
	Event OnDefaultST()
		iRandomParties = 3
		SetMenuOptionValueST(PartiesPercent() + "%", False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_iRandomParties_Help"))
	EndEvent
EndState

; MCM > NPC Adventurers > Interactions: labels only, no help text
State AdvChallenges
	Event OnSelectST()
		bChallengesOff = !bChallengesOff
		SetToggleOptionValueST(!bChallengesOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bChallengesOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
EndState

State AdvRecruit
	Event OnSelectST()
		bRecruitOff = !bRecruitOff
		SetToggleOptionValueST(!bRecruitOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bRecruitOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
EndState

State AdvRescue
	Event OnSelectST()
		bRescueOff = !bRescueOff
		SetToggleOptionValueST(!bRescueOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bRescueOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
EndState

State AdvTagAlong
	Event OnSelectST()
		bTagAlongOff = !bTagAlongOff
		SetToggleOptionValueST(!bTagAlongOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bTagAlongOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
EndState

State AdvTrade
	Event OnSelectST()
		bTradeOff = !bTradeOff
		SetToggleOptionValueST(!bTradeOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bTradeOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
EndState

; MCM > Guild Hall > Promotion Trials: a new rank comes with the Guild Master's trial (no fee); off, the old promotion
State PromotionTrials
	Event OnSelectST()
		bTrialsOff = !bTrialsOff
		SetToggleOptionValueST(!bTrialsOff, False, "")
		Apply()
	EndEvent
	Event OnDefaultST()
		bTrialsOff = False
		SetToggleOptionValueST(True, False, "")
		Apply()
	EndEvent
	Event OnHighlightST()
		SetInfoText(T("$AG_MCM_Hall_bTrials_Help"))
	EndEvent
EndState
