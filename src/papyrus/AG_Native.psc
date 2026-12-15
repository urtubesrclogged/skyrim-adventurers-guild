; Adventurers Guild - Copyright (C) 2026 urtubesrclogged
; SPDX-License-Identifier: GPL-3.0-or-later (with the additional permissions in EXCEPTIONS.md). NO WARRANTY.
; Source and license: https://github.com/urtubesrclogged/skyrim-adventurers-guild

ScriptName AG_Native Native Hidden
{Native bridge to AdventurersGuild.dll (SKSE). Rank 0..5 = E..S, -1 = none / not registered.
Guild rank = adventurers only (the player's is earned at the Guild). Threat rank = anything you fight.}

; a line in AdventurersGuild.log, in place of Debug.Trace; abDetailed: only with the Detailed log on (a healthy routine's)
Function Log(String asLine, Bool abDetailed = False) Global Native
String Function LogStatus() Global Native                  ; MCM > Debug: every NPC adventurer module's state and the hall's outdoor navmesh, to the log

; ---- guild / ranks ----
Int Function GetGuildRank() Global Native                  ; player's earned guild rank, -1 if not registered
Bool Function IsRegistered() Global Native
Int Function GetMerit() Global Native                      ; spendable
Int Function GetReputation() Global Native                 ; guild standing (drives promotion; never spent)
Bool Function IsPromotionReady() Global Native
Int Function GetActorGuildRank(Actor akActor) Global Native     ; -1 if not an adventurer (or a hidden one)
String Function GetActorGuildStatus(Actor akActor) Global Native ; "member" / "retired" / "none"
Int Function GetThreatRank(Actor akActor) Global Native
String Function GetRankLetter(Int aiRank) Global Native
Int Function GetRankFromLevel(Int aiLevel) Global Native
Bool Function IsGuildLiaison(Actor akActor) Global Native  ; innkeeper and not a story exception (e.g. Delphine)
; a hall trainer of several skills: sets the skill (vanilla's CLAS skill index, 0 One-handed .. 17 Enchanting) and the
; highest level his class teaches, before Game.ShowTrainingMenu; only a class from the hall's plugin, else False
Bool Function SetTrainerSkill(Actor akTrainer, Int aiSkill, Int aiMaxLevel) Global Native
String Function GetActorGuildNote(Actor akActor) Global Native  ; a named member's line for their SkyrimNet bio, or ""
String Function GetPlayerLedger() Global Native            ; the player's ledger page as JSON (SkyrimNet ag_player)
; SkyrimNet actions (AG_SkyrimNetActions): a Guild rep doing guild business in an AI conversation. Same fees and
; checks as the dialogue; refused for anyone but one of the nine reps. Return a short status for the log.
String Function ActionOpenCounter(Actor akLiaison) Global Native
String Function ActionRegister(Actor akLiaison) Global Native
String Function ActionPromote(Actor akLiaison) Global Native
String Function ActionReports(Actor akLiaison) Global Native
String Function ActionReplaceCard(Actor akLiaison) Global Native
; an NPC signing themselves up (AG_JoinAdventurersGuild): refused for members, retired adventurers, children, Guild reps
String Function ActionJoinGuild(Actor akActor) Global Native
; a quest's own joining (Nessa's Steady Hands): as ActionJoinGuild, but a Guild Hall clerk may join
String Function JoinGuildByQuest(Actor akActor) Global Native
String Function ActionShowCard(Actor akActor) Global Native     ; SkyrimNet: an adventurer shows the player their guild card
String Function GetJoinStatus(Actor akActor) Global Native
; CHIM actions (AGChim): one of the seven above by its CHIM code (ExtCmdAGChim_<Action>); "" when the code is not ours
String Function ChimAction(Actor akActor, String asCommand) Global Native
; SkyrimNet ag_party(actor): the player's party (name, members, Bond, renown) and this actor's own tie to a party (JSON)
String Function GetPartyInfo(Actor akActor) Global Native
String Function GetPartyName() Global Native ; the player's active party, "" without one ; "can_join" or member/retired/guard/child/summoned/guild_rep/invalid
Function ReloadConfig() Global Native                      ; re-read guild.json, adventurers + ini

; uninstall (MCM "Debug" page)
Bool Function IsPreparedForUninstall() Global Native
String Function PrepareUninstall() Global Native           ; take back every ability/perk/item of ours; returns the report
String Function CancelUninstall() Global Native
String Function UninstallText(Int aiWhich) Global Native   ; 0 confirm, 1 already prepared, 2 nothing to cancel
String Function RankResetText() Global Native              ; MCM Debug: what recalculating the rank from your level would do (or why not)
String Function RecalculateRank() Global Native            ; rank by level alone, Reputation at that rank's start; returns the result

; ---- MCM ----
Bool Function GetShowGuildRank() Global Native
Function SetShowGuildRank(Bool abOn) Global Native
Bool Function GetShowThreatRank() Global Native
Function SetShowThreatRank(Bool abOn) Global Native
Bool Function GetShowLevelSuffix() Global Native
Function SetShowLevelSuffix(Bool abOn) Global Native
String Function Tr(String asKey) Global Native                ; an MCM text in the game's language, English where the translation lacks it
String Function CardKeyConflictText(String asOther) Global Native ; "already used by ...: use it anyway?" in the game's language
Function ToggleGuildCard() Global Native                     ; opens the carried Guild Card in the world, or closes it
Function SetCardHotkey(Int aiKey) Global Native              ; key that opens the Guild Card (SkyUI key code; 0 or less = none)
Function SetSkyrimNetReady(Bool abReady) Global Native      ; unused since 1.5.2 (the DLL knows); kept for scripts built against it
String[] Function GetIntegrationNames() Global Native       ; MCM Debug page: the optional mods this one works with ...
String[] Function GetIntegrationStates() Global Native      ; ... and what was found of each (same length)
Bool Function GetDetailedLog() Global Native                ; the detailed support log (each kill, each counter action)
Function SetDetailedLog(Bool abOn) Global Native
Bool Function GetShowRankUpToast() Global Native
Function SetShowRankUpToast(Bool abOn) Global Native
; The level of rank S, 60..120 in tens: one table for the player's promotions, threat ranks, dungeon ranks and NPC
; adventurers. GetRankLevel(1..5) is the lowest level of rank D..S under the current setting.
Int Function GetSLevel() Global Native
Int Function GetDefaultSLevel() Global Native                ; a new game's: [Ranks] SLevel in the ini
Function SetSLevel(Int aiLevel) Global Native
Int Function GetRankLevel(Int aiRank) Global Native
Function NoticeRankLevelsKept() Global Native                ; the one-time notice on a save from before 1.4.0
Bool Function IsSaveFromBefore140() Global Native            ; the loaded save's Guild record predates 1.4.0 (false on a new game)
; Reputation for ranks (1.6.3): percent of guild.json's promotion Reputation this game asks for, 50..200, per save.
; GetRankReputation(1..5) is the Reputation rank D..S asks for under the current setting.
Int Function GetRepScale() Global Native
Int Function GetDefaultRepScale() Global Native
Function SetRepScale(Int aiPercent) Global Native
Int Function GetRankReputation(Int aiRank) Global Native
; Work one rank above (1.6.3): missives, notices and dungeon intel one rank above the player's are open to them. Per save;
; the default is [System] TakeWorkAbove in the ini.
Bool Function GetWorkAbove() Global Native
Bool Function GetDefaultWorkAbove() Global Native
Function SetWorkAbove(Bool abOn) Global Native
; The Notice Board's notices (2.0): days one stays posted, untaken, before it is replaced; 0 = never. NoticeBoardActive:
; "notice board.esp" is loaded and its quests found (the option is greyed without it).
Int Function GetNoticeRefreshDays() Global Native
Function SetNoticeRefreshDays(Int aiDays) Global Native
Bool Function GetNoticeBoardActive() Global Native
Bool Function GetAudioOption(Int aiWhich) Global Native      ; MCM > Audio: 1 NPC greetings, 2 NPC interactions, 3 the representatives' own lines, 4 follower comments, 5 the Guild Hall's tavern chatter
Function SetAudioOption(Int aiWhich, Bool abOn) Global Native
; MCM > Guild Hall (2.0): 0 registration, 1 promotion, 2 training, 3 Guild Boxes, 4 library, 5 spell tomes, 6 augments,
; 7 the party registry. On = the hall's alone (while the hall's plugin is loaded)
Function SetHallOnly(Int aiWhich, Bool abOn) Global Native
Bool Function GetGuildHallLoaded() Global Native
Function SetPromotionTrials(Bool abOn) Global Native        ; MCM > Guild Hall > Promotion Trials (on by default)
Function SetVisitingAdventurers(Bool abOn) Global Native    ; the old on/off switch: 100% or none (kept for older scripts)
Function SetRandomAdventurers(Int aiPercent) Global Native  ; MCM > NPC Adventurers > Random Adventurers, 0-200 (100 by default)
Function SetRandomParties(Int aiPercent) Global Native      ; MCM > NPC Adventurers > Random Adventuring Parties, 0-100 (25 by default)
Function SetAdvEncounter(Int aiWhich, Bool abOn) Global Native ; MCM > NPC Adventurers > Interactions: 0 rescues, 1 tag-alongs, 2 challenges, 3 recruitment, 4 trade (each on by default; off everywhere)
Bool Function GetPromotionTrialsLoaded() Global Native     ; the hall's trial quests are in the load order
Function TrialPromote() Global Native                      ; the promotion trial's end: promoted, no fee (AGHallTrialQuestScript)
; the hall's quests taking an actor out of the world (Visitors.cpp's gate): FreeToGo, nothing holds it now (a loading
; screen, a fight where it is drawn, a conversation, another actor's package aimed at it); TakeAway, one made in play
; (PlaceAtMe) is disabled once nothing holds it and deleted at the next load, never in play
Bool Function FreeToGo(Actor akActor) Global Native
Function TakeAway(ObjectReference akRef) Global Native
; Hero of the Guild (the hall's quest "Guild Secrets"): still rank S to the engine, with the Hero flag set
Bool Function IsHero() Global Native
Function MakeHero() Global Native                          ; idempotent: the flag, the blessing ability, the Hero notice (first time only)
; the hold stamps on the card in hand: bit i set for hold i (0 Whiterun, 1 Solitude, 2 Windhelm, 3 Riften, 4 Markarth,
; 5 Falkreath, 6 Morthal, 7 Dawnstar, 8 Winterhold). A stamp landing sends ModEvent "AG_HoldStamped" (numArg = hold index).
Int Function HoldStampMask() Global Native
; the holds with no one left alive to stamp the card (the same bits): their stamps are no longer asked for. A change sends
; ModEvent "AG_HoldNoStamper" (strArg = the cities, numArg = this mask).
Int Function HoldNoStamperMask() Global Native
Function SetFollowersByHand(Bool abOn) Global Native         ; MCM > Guild Hall: followers who are not members are registered at a counter
ObjectReference Function HallMapMarker() Global Native      ; the Guild Hall's map marker on its forecourt (None without the hall)
Int Function GetNoticeSoundSet() Global Native              ; MCM > Audio > Notification sounds: 0 Guild Drums, 1 Skyrim, 2 none
Function SetNoticeSoundSet(Int aiSet) Global Native
Int Function GetNoticeVolume() Global Native                ; MCM > Audio > Notification volume: -1 quieter, 0 default, 1 louder
Function SetNoticeVolume(Int aiStep) Global Native
Bool Function GetSkyrimSoundsReplaced() Global Native        ; MCM > Audio: another mod replaces one or more of the game's notice sounds
Bool Function GetNoticeSounds() Global Native                ; MCM > System > Notice sounds
Function SetNoticeSounds(Bool abOn) Global Native
Bool Function DebugCue(Int aiCue) Global Native              ; dev/test: play a notice's sound alone (1 promoted, 2 dungeon entered, 3 registered, 4 promotion ready, 5 complete, 6 stamped, 7 Reputation lost)
Bool Function DebugCueReplaced(Int aiCue) Global Native      ; dev/test: another mod replaces the game's file this cue plays (so the notice is silent)
Float Function GetToastSeconds() Global Native               ; seconds a guild notice stays fully visible
Function SetToastSeconds(Float afSeconds) Global Native
Float Function GetMinorToastSeconds() Global Native          ; notices confirming something just done in a menu
Function SetMinorToastSeconds(Float afSeconds) Global Native

; ---- developer / testing ----
; For testing and for modders: they change the player's Guild standing or simulate events (cheat-level), and nothing
; in this mod calls them. Used with DevBench (Nexus SE 181326) or from other scripts. Players never see them.
String Function DebugDump() Global Native
String Function DebugMapMarker(Float x, Float y, Float z, Float angle, String name, Int type) Global Native
ObjectReference Function PlaceInTamriel(Form akBase, Float x, Float y, Float z, Float angle) Global Native  ; a persistent ref in Tamriel's persistent cell (Caralion's quest spots)
String Function DebugRefInfo(ObjectReference akRef) Global Native  ; where a ref really is: cell, worldspace, position, 3D loaded, persistent (DevBench)
Function SetUniqueLevel(ActorBase akBase, Int aiLevel) Global Native  ; a unique base's fixed level (Vohd: the player's + 10); not saved, set again on load
Function PayGuildContract(String asTitle) Global Native  ; a contract the Guild posted, paid in hand: a cleared dungeon of the player's rank (gold, Merit, Reputation)
; parties (DevBench): the ledger, and the lifecycle without the counter
String Function DebugPartyDump() Global Native
String Function DebugPartyFound(String asName, Actor akFounder) Global Native
String Function DebugPartyAdd(Actor akActor) Global Native
String Function DebugPartyRemove(Actor akActor) Global Native
String Function DebugPartyDisband() Global Native
Function DebugPartyBond(Actor akActor, Float afAmount) Global Native
String Function DebugPartyRenown(Float afTarget) Global Native  ; DevBench: the active party's Renown set to this (a debug offset in its stats)
String Function DebugDungeon() Global Native                ; current location / zone / threat rank / visited+reported
String Function DebugStampSay(Int aiTopic) Global Native     ; the last counter's representative says test line 1-3 (hold stamps)
String Function DebugStampAllHolds() Global Native          ; dev/test: every hold stamp missing from the card in hand, as if earned
; a quest NPC kept from SkyrimNet's actions (its follow; other plugins' multi-step actions, by its busy state) while the quest needs him
; at its marks; his talking is left alone. Off releases it. Nothing without SkyrimNet. Returns whether SkyrimNet took the busy state
Bool Function GuardFromSkyrimNet(Actor akActor, Bool abOn, String asReason) Global Native
Function MemberCardGiven(Actor akOwner) Global Native       ; the named card is in their inventory: an open menu shows it
String Function DebugMemberCards() Global Native           ; the other adventurers' cards this save knows of
String Function DebugClearDungeon() Global Native           ; run the clear path for the current dungeon
Function DebugRegister() Global Native
Function DebugPromote() Global Native
Function DebugSetRank(Int aiRank) Global Native            ; -1 = unregister
Int Function DebugVisit(Int aiCount) Global Native          ; a visitor (1) or a party (2-4) in at the hall's front door now; the count made
Int Function DebugVisitors() Global Native                 ; visitors in the hall now
Function DebugVisitorsOut() Global Native                  ; every visitor to the way out
Int Function DebugRoad(Int aiCount) Global Native          ; an adventurer (1) or a party (2-4) on the road now, out of sight; the count made
String Function DebugRoads() Global Native                 ; the road's adventurers, and the time to the next
String Function DebugTavernChatter() Global Native         ; the Guild Hall's tavern chatter: the count, tier, the player's room, the volumes
String Function DebugTavernToast() Global Native           ; a toast on the next beat (tiers 2-3, as in play)
String Function DebugTavernChatterRestart() Global Native  ; the chatter's sounds stopped; its own next beat starts them again
String Function DebugNamed() Global Native                 ; the named parties: where each is, its members
String Function DebugNamedMeet(Int aiParty, Int aiWhere) Global Native  ; party 0-6: 0 on the road ahead now, 1 its hall visit due now
Function DebugAdvForceTemper(Int aiTemper) Global Native    ; the next adventurers made take this temperament: 0 Friendly, 1 Coin-minded, 2 Arrogant, 3 Brute (-1 rolled again)
Function DebugAdvSetTemper(Actor akActor, Int aiTemper) Global Native  ; this adventurer's temperament (and whether they trade)
String Function DebugAdvDescribe() Global Native            ; every loaded random adventurer: level, rank, voice, temperament, trading
String Function DebugStaffLineNow() Global Native           ; the staff's lines to visitors: each speaker and visitor as they stand, and one line started now if any pair is free
String Function DebugTakeAwayWaitsOn(ObjectReference akRef) Global Native  ; what keeps akRef from being taken away now ("free to go" when nothing); only asks
String Function DebugTakeAwayList() Global Native           ; what is being taken away, and what each waits on
; the challenge (an Arrogant or Brute adventurer, Challenge.cpp). AdvChallengeChoice is the challenge replies' fragment (AGAdvChallengeTIF)
Function AdvChallengeChoice(Int aiChoice) Global Native     ; the player's reply to a challenge: 0 walk away, 2 the fight
String Function DebugAdvChallenge(Int aiKind, Int aiTemper) Global Native  ; the nearest adventurer made fight-minded (kind 0 a lone one, 1 a party's leader; temper 2 Arrogant, 3 Brute, -1 as they are): the game's own meeting challenges in the player's sight
String Function DebugAdvChallengeMake(Int aiKind, Int aiTemper, Int aiRank) Global Native  ; a road group made 1500-3500 away, out of sight (kind 0 alone, 1 a party of three), its voice fitting temper 2 Arrogant or 3 Brute, the leader at rank 0-4 (-1 drawn), made fight-minded: the game's own meeting challenges in the player's sight
String Function DebugAdvChallengeOutcome(Bool abPlayerWins) Global Native  ; the fight under way ends as if the other side were all down
String Function DebugAdvChallengeEnd() Global Native         ; the challenge called off: everyone stands down, nothing won or lost
String Function DebugAdvChallengeDescribe() Global Native    ; the challenge under way, the settings, and the last thing that happened
; tag along (a road party invites the player to a dungeon nearby, TagAlong.cpp). AdvTagChoice is the talk's fragment (AGAdvTagTIF)
Function AdvTagChoice(Int aiChoice) Global Native           ; 0 declined, 1 accepted, 2 the end's line said
String Function DebugAdvTag(Int aiCount, Int aiTemper) Global Native  ; a party of aiCount (2-4) on the road now, on its way to the nearest dungeon that may be picked; its leader's temper 0 Friendly, 1 Coin-minded, -1 as rolled (Friendly when it is neither)
String Function DebugAdvTagJump(Int aiState) Global Native   ; 2 the invitation now, 3 accepted, 5 at the door (put there), 6 inside, 7 the player left, 8 the Boss dead
String Function DebugAdvTagEnd() Global Native              ; the tag-along ended: the party taken away
String Function DebugAdvTagDescribe() Global Native         ; the tag-along under way, the setting, and the last thing that happened
; recruiting (a lone random adventurer asked to join the player, Recruit.cpp). AdvRecruitChoice is the answers' fragment (AGAdvRecruitTIF)
Function AdvRecruitChoice(Actor akSpeaker, Int aiChoice) Global Native  ; 0 refused, 1 joins free, 2 the fee paid, 3 the fight first, 4 walked away from it, 5 not now
String Function DebugAdvRecruitMake(Int aiTemper, Int aiRank) Global Native  ; a lone adventurer about 300 units ahead, rolled at once: temper 0 Friendly, 1 Coin-minded, 2 Arrogant (-1 as rolled); rank 0-4 E-A (-1 as drawn)
String Function DebugAdvRecruitForce(Int aiOutcome) Global Native  ; the next roll: 1 agrees (an Arrogant one wants a fight first), 0 refuses, -1 rolled again
String Function DebugAdvRecruitNearest(Bool abPaid) Global Native  ; the nearest lone adventurer recruited now, without the talk (abPaid: joins as one who was paid)
; the random adventurers' SkyrimNet and CHIM actions (AdvActions.cpp): asWhat "Join", "Trade", "Offer", "Rejoin", "Lead" or "Abandon"; checked
; again as the menu would. Returns what is done ("trading": the caller opens their wares) or "refused: why"
String Function ActionAdv(Actor akSpeaker, String asWhat) Global Native
String Function DebugAdvActions() Global Native            ; what each random adventurer near the player may do now, as SkyrimNet and CHIM see it
String Function DebugAdvRecruitDismiss() Global Native       ; the nearest recruit following the player dismissed
String Function DebugAdvRecruitAge(Float afDays) Global Native   ; every dismissed recruit's dismissal moved this many days earlier
String Function DebugAdvRecruitDescribe() Global Native      ; every recruit: record, name, temperament, level, rank, follower state; the settings
; a party in trouble (Rescue.cpp) and fallen adventurers (Fallen.cpp). AdvRescueThanks and AdvRescueJoin are the lines' fragments (AGAdvRescueTIF)
Function AdvRescueThanks(Actor akSpeaker) Global Native      ; the thanks begun: the gift handed over
Function AdvRescueJoin(Actor akSpeaker) Global Native        ; the yes to "Why don't you join me?" said: they join the player free
String Function DebugAdvRescue(Int aiKind, Int aiRank, Int aiSize) Global Native  ; a group of aiSize (1-4) in trouble on the road 4000-6000 away (the road's near end; the standoff and the fight as for any), its leader at aiRank (0 E .. 4 A, -1 rolled); attackers aiKind 0 outlaws, 1 beasts, 2 undead and vampires, 3 mages, 4 Thalmor, -1 drawn; the log names each attacker's record, level and strength and the totals
String Function DebugAdvRescueWin() Global Native            ; the player's side wins the fight: as if the player helped, every attacker struck down
String Function DebugAdvRescueEnd() Global Native            ; the party in trouble and its attackers taken away now
String Function DebugAdvRescueDescribe() Global Native       ; the party in trouble on the road, the settings, and the last thing that happened
String Function DebugAdvFallenRoad() Global Native           ; a fallen adventurer by the road ahead now, out of sight
String Function DebugAdvFallenDungeon() Global Native        ; a fresh adventurer's body in the dungeon cell the player is in, out of sight
String Function DebugAdvFallenDescribe() Global Native       ; the fallen adventurers' bodies kept, a dungeon waiting for one, the settings
Function DebugAddMerit(Int aiAmount) Global Native  ; Merit and Reputation
Function DebugAddRep(Int aiAmount) Global Native    ; Reputation only (as kills pay)
String Function DebugHoldDungeons() Global Native   ; every dungeon of this hold: zone rank beside its bosses as read from here (also logged)
String Function DebugThreat() Global Native         ; threat-rank breakdown of actors near the player (also logged)
String Function DebugKill(Int aiFormId) Global Native  ; kill credit as if the player killed that actor
Function DebugReset() Global Native
Function DebugBoard() Global Native                        ; as if walking up to a Missives board
Function DebugHallRoll() Global Native                     ; the Guild Hall rolls every hold now (in the great hall)
Function DebugCompleteMissive(String asFormId) Global Native
String Function DebugAdventurer(Actor akActor) Global Native
Function OpenCounter() Global Native                       ; the guild counter window (registered players)
Function OpenGuildBoard() Global Native                    ; the Guild Hall's board page, as activating the board does (2.0)
Function OpenLeaderBoard() Global Native                   ; the hall's party leader board page, as activating it does (2.0)
Int Function LeaderBoardRank() Global Native               ; the player's active party's place on the leader board (1 = first; 0: none)
Int Function LeaderBoardRivalRank() Global Native          ; the Golden Hand's place (0 once he is done)
Function LeaderBoardEndRival(Int how) Global Native        ; the Golden Hand is done: 1 he fell, 2 he left Skyrim (struck out, "dishonored"); 3 he died before his quest ("disbanded")
String Function DebugLeaderBoard() Global Native           ; DevBench: the leader board's rows and the rival's state
String Function DebugHeroesPlaque() Global Native          ; DevBench: the Heroes plaque's entry as it would be carved, and the pieces in place
String Function DebugLevelLabel(Int aiMode, Float afMargin) Global Native ; level-label fit: 0 auto, 1 shift, 2 shrink (-1 keeps); returns the measurements
String Function DebugLevelDump(Float afAvail) Global Native  ; the level strip's clips and bounds (call twice); afAvail > 0 forces the shrink room
Function DebugToast() Global Native                        ; shows a test notice (for checking the notice panel in VR)
Function DebugSetAppraisal(Int aiTier) Global Native       ; 0 = none, 1..3
Int Function GetAppraisalLevel() Global Native
Function DebugAddReport(String asTitle, Int aiGold, Int aiMerit) Global Native
String Function DebugWareMake(Int aiTier) Global Native     ; makes a Guild Ware of tier 0..3 (Guild, Blessed, Cursed, Heroic) for the player, free
String Function DebugWaresDump() Global Native             ; the enchantment families and their vanilla ranges
String Function DebugRollWares(Int aiCount) Global Native  ; rolls aiCount Guild boxes without making them: the spread of materials, slots, enchantments
String Function DebugBuy(String asId) Global Native         ; buys a counter service by id ("perk", "train:0", ...) and returns its status line
Function SetNameMode(Int aiMode) Global Native
Int Function GetNameMode() Global Native
Function NameSiteAllow(Int aiRva, Bool abOn) Global Native
Function NameSiteReset() Global Native
String[] Function GetNameSites() Global Native
Int Function DayOfWeek() Global Native                     ; the calendar's weekday: 0 Sundas ... 6 Loredas (-1 before the calendar exists)
