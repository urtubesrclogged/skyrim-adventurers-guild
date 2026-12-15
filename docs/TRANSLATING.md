# Translating the Adventurers Guild

Everything the player reads can be translated without touching code or the plugins. A translation is a small patch mod
with up to three parts, all optional:

## 1. The interface text: one file

`Interface/Translations/AdventurersGuild_ENGLISH.txt` holds every line of the DLL's text (notices, HUD messages,
counter messages, Intel descriptions, rank labels), the guild counter window and the MCM.

1. Copy it to `AdventurersGuild_<LANGUAGE>.txt` in the same folder, where `<LANGUAGE>` is the game's language
   (Skyrim.ini `sLanguage`): `FRENCH`, `GERMAN`, `ITALIAN`, `SPANISH`, `POLISH`, `RUSSIAN`, `JAPANESE`, `CHINESE`...
2. Translate the text after the TAB on each line. Never change the `$AG_...` key before it.
3. Keep the placeholders: `{}` is filled in order; `{0}`, `{1}` by position, so you may reorder them
   (`Toward Rank {0}` -> `Vers le rang {0}`). `\n` is a line break.
4. Save as **UTF-16 LE with BOM** (the Skyrim translation file format; in Notepad++: Encoding > UCS-2 LE BOM).

Lines you leave out simply stay English, so a partial translation works. The game picks the file for its language
automatically; MCM Helper reads the same file for the mod's menu.

## 2. Dialogue, notes, quest and spell names: the Strings files

Innkeeper and world dialogue, topic choices, the Guild Missive notes, the registration missive, Appraisal and training
names are the text of `AdventurersGuild.esp`. Since 2.0 the plugin is **localized**, like `Skyrim.esm`: its text is not in
the plugin but in its Strings files, three per language:
`Strings/AdventurersGuild_<Language>.STRINGS`, `.DLSTRINGS` and `.ILSTRINGS`. The mod ships the English set and a copy of
it for each language the game ships in, so a game in any language shows the text.

1. Open `AdventurersGuild.esp` in **xTranslator** (it reads the Strings files beside the plugin), translate, and save the
   Strings files for your game's language (`sLanguage`; a game run in English uses the `_English` files).
2. Ship **only the Strings files**, never a copy of the plugin. A plugin copy made for one version replaces every record
   of the next one and takes back whatever came since. Your Strings files replace ours for your language and nothing else.
3. Each string keeps its ID from one version to the next (the ID is made from the record's FormID and the field), so a
   translation made for an older version still fits every line that is still there; a line added since shows blank
   until you update. A saved xTranslator dictionary re-applies to updates.

Dynamic String Distributor works as well: ship a `SKSE/Plugins/DynamicStringDistributor/AdventurersGuild.esp/<name>.json`.

## 3. Voices (optional)

Voice files are `Sound/Voice/AdventurersGuild.esp/<VoiceType>/<name>.fuz`. A translated voice pack ships files with
the same names. The names come from fixed dialogue FormIDs, so they stay stable between versions.

## Also translatable

* **Trophies other mods add** (`SKSE/Plugins/AdventurersGuild/trophies.json`, `byName`): `name` may be a list, so add
  your language's item name, e.g. `"name": ["Troll Hide", "Peau de troll"]`. Trophies matched against vanilla items
  need nothing: the game already names both in your language.
* **SkyrimNet lore** (`SKSE/Plugins/SkyrimNet/external/adventurersguild.skyrimnet/`): plain text, if you want the
  NPCs' background knowledge in your language (SkyrimNet's AI can answer in other languages regardless).

Item, book and spell names in the counter come from the game's own records and are already in your language.
Rank letters (E to S) are the same in every language.

## Since 1.1.0

* **Room for your language.** The counter is wider, buttons and tabs grow with their text, and a label that still
  does not fit is tightened and shown slightly smaller (never below 90%) before it is ever cut. You should not need
  to shorten a translation to make it fit; if something is cut, please report it with a screenshot.
* **New keys**, all optional (English is shown for any you leave out):
  * `$AG_City_Whiterun`, `$AG_City_Solitude`, `$AG_City_Windhelm`, `$AG_City_Riften`, `$AG_City_Markarth`,
    `$AG_City_Falkreath`, `$AG_City_Morthal`, `$AG_City_Dawnstar`, `$AG_City_Winterhold`: the branch city shown on
    the counter ("Whiterun Branch").
  * `$AG_RankLabel` (`[Rank {}]`): the label added after quest and note names, e.g. `[Rang {}]`.
  * `$AG_MissivePrefix` (`Missive:`): set this to the prefix YOUR translation of Missives puts before its quest
    titles (e.g. `Missive :`), so the counter can leave it out of its lists.
  * `$AG_Title_GuildMissive`, `$AG_Title_GuildNotice`, `$AG_Party_AndOthers`, `$AG_Toast_ClearedReportPlain`.
* **Do not rely on spaces** at the start or end of a text: some editors remove them.
* **Testing without changing the game's language:** in `SKSE/Plugins/AdventurersGuild.ini`, under `[Debug]`, set
  `Language = FRENCH` (your language's name). Only this mod's text changes.

## For the mod author

`tools/make_translations.py` regenerates the English file from every `Loc::T`/`Loc::F` call in the DLL, `t()` and
`data-t` in the counter page, and `config/lang/mcm_english.json` (`build.ps1 -Only lang`). New player-facing text
must go through those, never as a bare string, or it cannot be translated.

## Since 1.6.0

New key for CHIM: `$AG_Chim_News`, how a line of the player's Guild ledger reaches the NPCs nearby (`{}` = the player's
name, then the ledger line).

New keys in the interface file, all optional, for Perk training (Services > Guild Skills):

* `$AG_Svc_PerkName` (the row's name) and `$AG_Svc_PerkDesc` (`{}` = the first rank that offers it, then how many
  bought, then how many the player's rank allows).
* `$AG_Buy_Perk` (bought), `$AG_Buy_PerkRank` (`{}` = the rank it needs) and `$AG_Log_Perk` (the Records line, `{}` =
  the Merit paid).
* `$AG_UI_ChipPerks`: the chip on the Guild Card once a point is bought (`{0}` = how many).

New keys for the Guild Boxes (Services > Guild Boxes): a strongbox bought for Merit, Reputation and gold, opened on
the spot on a piece of gear enchanted for the buyer.

* The tiers: `$AG_WareTier_guild`, `$AG_WareTier_blessed`, `$AG_WareTier_cursed`, `$AG_WareTier_heroic` (one word each:
  it leads the item's name), and what each is: `$AG_WareDesc_guild`, `$AG_WareDesc_blessed`, `$AG_WareDesc_cursed`,
  `$AG_WareDesc_heroic`.
* `$AG_Ware_Offer` (`{} Box`: the row's name, `{}` = the tier) and `$AG_Ware_Name` (`{} {}`: the item's new name, the
  tier then the item's own name; reorder them if your language puts the word after).
* The counter: `$AG_Sec_GuildBoxes` (the section), `$AG_UI_NoteBoxes` (its note: that a box costs Reputation),
  `$AG_Note_NoRep`, and the strongbox notice that shows what was in the box: `$AG_Ware_ToastTier` (`{} Item`, `{}` = the
  tier) and `$AG_Ware_Price` (the price paid: Merit, Reputation, gold, in that order).
* `$AG_UI_BuyQ`: the question a box's card asks before it is bought (`Buy {0}?`, `{0}` = the box, e.g. "Cursed Box").
* Messages: `$AG_Buy_Ware`, `$AG_Buy_WareRank`, `$AG_Buy_WareRep`, `$AG_Buy_WareGold`, `$AG_Buy_WareNone`, `$AG_Log_Ware`
  (the Records line) and `$AG_Why_Ware` (the reason shown when the Reputation is taken).

New text in the plugin (section 2): the curses. Six abilities named `Curse: ...` (`AG_Ab_WareCurse_*`) with their
descriptions, and twelve effects whose only purpose is a line in a cursed item's description (`AG_MGEF_WareCurseNote_*`,
"But you take <mag>% more damage from fire."). Keep `<mag>`: the game fills in the number. The line follows the
enchantment's own sentence, so it starts a new sentence.

New keys for the Guild Hall's counter, which lists every hold's work, and for the filters every counter's lists now
have:

* The holds' names: `$AG_Hold_Whiterun`, `$AG_Hold_Haafingar`, `$AG_Hold_Eastmarch`, `$AG_Hold_Rift` ("The Rift"),
  `$AG_Hold_Reach`, `$AG_Hold_Falkreath`, `$AG_Hold_Hjaalmarch`, `$AG_Hold_Pale`, `$AG_Hold_Winterhold`,
  `$AG_Hold_Solstheim`.
* The hall counter: `$AG_UI_HallBranch` (its subtitle), `$AG_UI_Missives` (the section that is "Local Missives" at an
  inn), `$AG_UI_HoldPick` ("Hold:", the button that opens the holds), `$AG_UI_ChooseHold` (the line above them),
  `$AG_UI_AllSkyrim`, `$AG_UI_HallPostDetail` (`{0}` = the rank, `{1}` = the hold, `{2}` = the town whose board it is on),
  `$AG_UI_HallBountyDetail` (`{0}` = the rank, `{1}` = the hold), `$AG_UI_HallBoardEmpty` and `$AG_UI_HallBountyEmpty`
  (`{0}` = the hold, or "All Skyrim"), `$AG_UI_HallBoardEmptyAll` (no hold picked) and `$AG_UI_HallBoardEmpty2` (the
  line under both, also on the Guild Board: Missives posts a hold's work only when someone visits its board). The
  player's own bounty in the hall's list: `$AG_UI_HallBountyYours` (taken), `$AG_UI_HallBountySlain` (`{0}` = who pays)
  and `$AG_UI_HallBountySlainJarl` (no payer known). "A new bounty?", first in the hall's Bounties on the counter and
  the Guild Board: `$AG_UI_NewBounty` (its title), `$AG_UI_NewBountyDetail` (the line under it: nothing about the
  bounty is told before it is taken), and `$AG_Hall_NoBounty` (the status line when no hold could post one).
* What only the Guild Hall does (2.0, MCM > Guild Hall): `$AG_UI_AtGuildHall` (the note on a service an inn's counter
  shows greyed, and on its Register buttons), `$AG_Hall_OnlyThere` (the status line if one is asked for anyway),
  `$AG_UI_FoundAtHall` and `$AG_UI_RegistryAtHall` (the Party tab at an inn: founding, and renaming or disbanding),
  `$AG_UI_EligibleHall` (the card's promotion note naming the hall), and the alerts `$AG_Hud_ReadyHall`,
  `$AG_Toast_ReadySubHall` and `$AG_Hud_RegOnlyHall` (the same as `$AG_Hud_Ready`, `$AG_Toast_ReadySub` and
  `$AG_Hud_RegOnly`, sending the player to the hall's clerks). The MCM page is `$AG_MCM_Hall` and its `$AG_MCM_Hall_*`
  keys.
* Followers registered by hand (2.0): the Party tab's Register section, `$AG_UI_RegisterTab`, `$AG_UI_RegisterIntro`,
  `$AG_UI_RegisterFee` (`{0}` = gold), `$AG_UI_RegisterBtn`, with `$AG_UI_FoundRegisterFirst` and
  `$AG_UI_NoRecruitsRegister` where nobody can join a party until registered; its status lines `$AG_Party_Registered`,
  `$AG_Party_RegGold`, `$AG_Party_RegCannot` (`{0}` = the follower), `$AG_Party_RegNotHere`, and `$AG_Party_RegQuest`
  (`{0}` = someone with the player for one quest only, as Erandur in Waking Nightmare: not registered while it lasts).
* The Guild Hall's map marker: `$AG_Hall_MapName` (the name on the world map and in the discovery message).
* Every counter: `$AG_UI_AllRanks`, `$AG_UI_SortHigh` and `$AG_UI_SortLow` (the rank filter and the sort).
* The Guild Board in the hall (its own page, `board.html`, sharing the counter's keys where the words are the same):
  `$AG_UI_GBoardTitle`, `$AG_UI_GBoardYourRank`, `$AG_UI_GBoardPosted` (`{0}` = how many), `$AG_UI_GBoardEmpty`,
  `$AG_UI_GBoardNotRegHall` (only the hall signs adventurers up), `$AG_UI_GBoardNotRegAny` (the inns do too), `$AG_UI_GBoardBack`, `$AG_UI_GBoardRank` (`{0}` = the rank letter) and
  `$AG_UI_GBoardRowRankHold` (a bounty's line: `{0}` = the rank, `{1}` = the hold). And `$AG_Hud_BoardNoPrisma`, the
  message shown when PrismaUI is missing.
* Random adventurers' parties (2.0) each go by a name drawn when they meet: a place and a band word ("the Rorikstead
  Blades") or the leader's name and a band word ("Elphiron's Blades"). The band words are `$AG_Band_<Word>` (31 of
  them, plural nouns). How they are put together: `$AG_BandName_Place` (`the {0} {1}`, `{0}` = the place, `{1}` = the
  band word), `$AG_BandName_PlaceOwn` (`{0} {1}`, for a place whose own name carries its article: in English the Reach,
  the Pale and the Rift), `$AG_BandName_Leader` (`{0}'s {1}`, `{0}` = the leader's name) and `$AG_BandName_LeaderS`
  (`{0}' {1}`, a name ending in s). The places' names come from the game, in your language; reorder the placeholders
  as your language needs (`les {1} de {0}`). The leader's rank label `$AG_Name_PartyLeader` (`, party leader`, as
  `$AG_Name_Retired`), and on a member's guild card `$AG_UI_CardMember` (`Member of`, beside `$AG_UI_CardLeader`).
* Crimes against the Guild's members (2.0) are reported to the Guild and cost Reputation as a hold's bounty does: the
  reason shown, `$AG_Why_BountyGuild` (`a crime against the Guild`, beside `$AG_Why_BountyIn`).
* Townsfolk Requests (2.0, with SkyrimNet): the Quests sub-tab `$AG_UI_Petitions`, a request's heading
  `$AG_UI_Petition` (when it has no title of its own), `$AG_UI_PetitionMeta` (`{0}` = who asks, `{1}` = where they
  live), `$AG_UI_PetitionMetaNoPlace` (`{0}` = who asks), both with "Unranked" (the Guild sets a request no rank), `$AG_UI_PetitionPlaceHold` (`{0}` = the place, `{1}` = its
  hold, in the hall's list), `$AG_UI_PetitionHint` (the line under the list), `$AG_UI_ReadingPetition`,
  `$AG_UI_ChooseHoldPetitions`, and the empty list: `$AG_UI_PetitionsEmpty` (`{0}` = the hold), `$AG_UI_PetitionsEmptyAll`
  and `$AG_UI_PetitionsEmpty2`. The status lines `$AG_Petition_Taken`, `$AG_Petition_Gone`, `$AG_Petition_Full` (`{}` =
  how many may be carried), `$AG_Petition_Lost` (`{}` = the person) and `$AG_Petition_Withdrawn` (`{}` = the person: a
  taken request cancelled because they no longer offer the work); `$AG_Petition_Title` (`{}` = the person: a
  request's title when none was written); the journal line `$AG_Petition_Objective` (`{}` = the request's title, then
  the person); and the request seen through: `$AG_Toast_Petition`, `$AG_Hud_PetitionDone`, `$AG_Report_Petition` and
  `$AG_Log_Petition` (`{}` = the rank, then the title). The requests themselves are written by SkyrimNet's AI from
  the prompt `prompts/adventurersguild_petition.prompt` in the SkyrimNet folder, in English. To have them written in
  your language, ask for it in that prompt (plain text), but keep its answer form exactly: the labels `REQUEST:`,
  `TITLE:` and `NOTICE:` and the words `yes` and `no` stay English, or the requests cannot be read.
* Guild Secrets (2.0, the hall's quest): its objective for a hold stamp not yet on the card says what the stamp still
  needs. `$AG_Obj_StampClear` (`{}` = the city, then how many more dungeon reports), `$AG_Obj_StampClearOne` (the
  same for one, `{}` = the city), and `$AG_Obj_StampAt` once it is earned (`{}` = the city, then the inn). The inns:
  `$AG_Inn_Whiterun`, `$AG_Inn_Solitude`, `$AG_Inn_Windhelm`, `$AG_Inn_Riften`, `$AG_Inn_Markarth`, `$AG_Inn_Falkreath`,
  `$AG_Inn_Morthal`, `$AG_Inn_Dawnstar` and `$AG_Inn_Winterhold` (`the Bannered Mare`; write the article your sentence
  needs). A stamped hold's objective is the plugin's own text. A hold with no one left alive to stamp the card (its
  counter's keeper and whoever took the inn over all dead) is no longer asked for: its objective, shown done, is
  `$AG_Obj_StampNoOne` (`{}` = the city), and its stamp, once earned, is put on the card by the Guild Hall's clerks.
  Handing in the report that earns it shows `$AG_Hud_StampEarnedHall` (`{}` = the city). In the hall's plugin, the
  player's ask for it is the topic `AGHallClerkTopicStampRest` (`Can you stamp my card for the holds that can't?`); the
  clerks answer with the game's own "Of course.".

The Guild Hall has a plugin of its own, `AdventurersGuild - Guild Hall.esp` (a full plugin, localized like the main
one): translate its Strings files, `Strings/AdventurersGuild - Guild Hall_<Language>.*`, with xTranslator the same way, and
ship only those. The Riverwood and Solitude halls share the plugin's name: their `.DLSTRINGS` and `.ILSTRINGS` are the
same, and their `.STRINGS` differ in two names, so a translation ships a `.STRINGS` for each hall (made from each hall's
plugin) beside the shared two. Its text: the hall's people (the twelve NPCs' names, and Old Henriette's
short name Henriette), its cells' names, and the clerks' dialogue (topic `AGHallClerkTopicBusiness`, the player's `I
have guild business.` and the two clerks' replies). Their voice files are
`Sound/Voice/AdventurersGuild - Guild Hall.esp/<VoiceType>/<name>.fuz`, named from the plugin's fixed FormIDs like the
main plugin's. The people's SkyrimNet bios are in the SkyrimNet folder (`prompts/characters/`), plain text.

## Since 1.5.0

New keys in the interface file, all optional, for the hold stamps on the Guild Card:

* `$AG_Hud_StampEarned`: the plain notification when handing in reports earns a hold's stamp that is collected at
  another counter (`{}` = that counter's city).
* `$AG_Hud_StampEarnedKeeper`: the same, for a hold whose counter has closed (`{}` = who keeps the stamp, then the city).
* `$AG_Toast_StampAdded`, `$AG_Toast_StampAddedSub`, `$AG_Log_Stamp`: the notice and the Records line when the card is
  stamped (`{}` = the city).
* `$AG_UI_StampProgress`: under the rank medallion at a counter, `{0}` = the city, `{1}` of `{2}` dungeons reported.
* `$AG_UI_StampWaiting`: added to that line when cleared dungeons of the hold are still to be reported (`{0}` = how many).

New text in the plugin (section 2) for the hold stamps:

* Fourteen lines `AG_Info_stampsaid_<NPC>`: what a representative says, unasked, when she has stamped the card, and
  fourteen `AG_Info_stampsaid_<NPC>_first`: the same the first time her hold stamps a card, with a word that the
  merchants there might think the better of it. Nobody promises a discount before a merchant does: keep the "might".
* Fourteen replies `AG_Info_replace_<NPC>_stamped`: her answer to the replacement request when her hold's stamp is
  earned (the new card is stamped at once).
* The player's line `I've earned this hold's stamp for my guild card. (Show Guild Card)` (topic `AG_TopicStampAsk`)
  and ten replies `AG_Info_stampask_<NPC>` and `..._first`: whoever inherited an inn whose counter closed still keeps
  its stamp.
* Seventeen greetings `AG_Info_world_stamp_<name>`: a merchant notices the hold's stamp on the card and gives a better
  price. Ten greetings `AG_Info_world_stampwant_<name>`: someone tells an adventurer the hold's stamp is worth earning.
* The hidden perk `AG_Perk_HoldStampStanding` is named `Hold Stamp`; the game does not show it.

New keys in the interface file, all optional, for the Jarls' bounties (the game's own bounty quests, now ranked and
listed at the counter; their letters and the innkeepers' and stewards' lines are the game's and are not ours to
translate):

* `$AG_UI_Bounties`: the new first sub-tab of Quests. `$AG_UI_BountyDetail`, `$AG_UI_BountyMeta`: `{0}` = the rank,
  `{1}` = the counter's city. `$AG_UI_AboveRank` is added to the row of a bounty ranked above the player.
* `$AG_UI_BountyEmpty`, `$AG_UI_BountyEmpty2`: no bounty in this hold (`{0}` = the city). `$AG_UI_BountyTaken`,
  `$AG_UI_BountyTaken2`: the player already has it (`{0}` = the bounty, then the city). `$AG_UI_BountySlain`,
  `$AG_UI_BountySlain2`, `$AG_UI_BountySlain3`: the target is dead and the gold is still to collect (`{0}` = the
  bounty, then who pays; the third is used when nobody is named).
* `$AG_UI_BountyHint`, `$AG_UI_JarlsBounty`, `$AG_UI_ReadingBounty`, `$AG_Title_Bounty`.
* `$AG_Hud_BountyTaken` (`{}` = the rank letter), `$AG_Bounty_Taken` (`{}` = the bounty), `$AG_Bounty_Gone`,
  `$AG_Toast_Bounty`, `$AG_Hud_BountyDone`, `$AG_Log_Bounty` and `$AG_Report_Bounty` (`{}` = the rank, then the bounty).
* `$AG_UI_NoReports2` now names bounties as well.
* The Local Missives tab's line about this town's board: `$AG_UI_BoardDue` (it is due a refresh, `{0}` = the town),
  `$AG_UI_BoardNext` (`{0}` = the town, `{1}` = how long: `$AG_UI_InDays` with `{0}` days, `$AG_UI_InOneDay`,
  `$AG_UI_InHours` with `{0}` hours, `$AG_UI_InOneHour`). Missives itself refreshes a board when the player walks up to it.
* Paying bounties at a counter (Services, a Bounties section shown only while there is one): `$AG_UI_SvcBounties`,
  `$AG_UI_PayBounties`, `$AG_UI_PayBountiesDesc` (`{0}` = each hold with its gold, `{1}` = the fee in percent),
  `$AG_UI_NGold`, `$AG_UI_Pay`, `$AG_UI_NotEnoughGold`; the replies `$AG_Bounty_NoneToPay`, `$AG_Bounty_NeedGold`,
  `$AG_Bounty_Paid` (`{}` = gold) and the Records line `$AG_Log_BountiesPaid`.
* `$AG_UI_PromoHoldWhere`: the counter's promotion-on-hold note, now saying where the bounty is (`{0}` = the hold or
  holds, each with its gold, e.g. "Whiterun (40 gold)"). `$AG_UI_PromoHold` stays for when it cannot say.

New keys for the MCM's Audio page: `$AG_MCM_Audio`, `$AG_MCM_Audio_Sounds_Header`, `$AG_MCM_Audio_Voices_Header`;
the notices' sounds `$AG_MCM_Audio_iSoundSet_Text` / `_Help` with its three choices `$AG_MCM_Audio_SoundSet_Drums`,
`_Skyrim` and `_None`; their volume `$AG_MCM_Audio_iSoundVolume_Text` / `_Help` with its three choices
`$AG_MCM_Audio_SoundVolume_Quieter`, `_Default` and `_Louder`; the warning shown under them when Skyrim is chosen and
another mod replaces some of those sounds, `$AG_MCM_Audio_Replaced_Text` / `_Help`; and four switches for the voiced lines, each with its
`_Text` and `_Help`: `$AG_MCM_Audio_bGreetings`, `$AG_MCM_Audio_bFollowerComments`, `$AG_MCM_Audio_bInteractions`,
`$AG_MCM_Audio_bRepLines`. The 1.4 switch `$AG_MCM_System_bNoticeSounds` (`_Text`, `_Help`) is gone: the sound set
replaces it.
With the representatives' lines switched off they answer with the game's own "Of course.", which is the game's to
translate, not ours: nothing new in the plugin's text.

New keys for the MCM's Audio page (2.0), the Guild Hall's tavern chatter: the header `$AG_MCM_Audio_Hall_Header` and
the switch `$AG_MCM_Audio_bTavernChatter_Text` / `_Help`.

New keys for the MCM's NPC Adventurers page (2.0): the page `$AG_MCM_Adv`, its headers `$AG_MCM_Adv_Frequency_Header`
and `$AG_MCM_Adv_Interactions_Header`, and the switches `$AG_MCM_Adv_bChallenges_Text`, `$AG_MCM_Adv_bRecruit_Text`,
`$AG_MCM_Adv_bRescue_Text`, `$AG_MCM_Adv_bTagAlong_Text` and `$AG_MCM_Adv_bTrade_Text` (labels only, with no `_Help`).
The earlier betas' `$AG_MCM_Adv_Encounters_Header` and their switches' `_Help` keys are gone.

New keys for the MCM's Debug page (2.0): the button `$AG_MCM_Debug_LogStatus_Text` / `_Help`, and in the interface file
`$AG_Debug_StatusWritten`, the message it shows.

New keys in the interface file, all optional, for the other adventurers' guild cards:

* `$AG_Item_GuildCardOf`: the name of the player's own card (`{}` = the player's name). It replaces
  `$AG_Item_GuildCardRank`, which is gone: the item's name no longer says the rank.
* `$AG_UI_WornCard`: the note laid over a worn card when it is read.
* `$AG_MemberCard_Name` (`{}` = the holder's name) and `$AG_MemberCard_NameNo` (the name, then their ledger number,
  for two people of the same name): the name of the item. A card made before the translation was installed keeps the
  name it was given.
* On the card's face, the player's and anyone else's: `$AG_UI_CardParty` (the label before a party's name),
  `$AG_UI_Retired` (the stamp on a retired adventurer's card).
* `$AG_UI_TodoCards`: a Field Notes line on the player's card, shown only while they carry someone else's card.
* Handing a card in: `$AG_Log_CardHandedIn`, `$AG_Log_CardFallen`, `$AG_Log_CardDead`
  (Records lines, `{}` = the name on the card), `$AG_Log_CardWorn`, `$AG_Log_CardsWorn` (`{}` = how many),
  the reasons shown with the Reputation `$AG_Why_CardHandedIn`, `$AG_Why_CardsHandedIn`,
  and `$AG_Hud_DrinksOnHouse` (the drink's name, then how many).

New text in the plugin (section 2) for the other adventurers' guild cards:

* Two items: `AG_MemberCard` (`Adventurers Guild Card (NPC)`) and `AG_WornCard` (`Adventurers Guild Card (NPC) -
  Unreadable`, with its one line of text). All three kinds of card start with the same words, `Adventurers Guild Card`,
  so an inventory lists them together: keep the three names alike in your language too.
* The player's line `I have a guild card to hand in.` (topic `AG_TopicCardHandIn`; the plugin words it for one card
  or several from the interface file: `$AG_Dlg_CardHandIn`, `$AG_Dlg_CardsHandIn`) and four replies from each of the
  fourteen representatives, `AG_Info_cardhandin_<NPC>_alive`, `_dead`, `_fallen` (the card of a fallen member of the
  player's party) and `_worn` (a card nobody can read). In `_fallen` twelve of them stand the party a round; Ysolda
  and Elda do not, and their lines say so: keep that difference.

New text in the plugin (section 2) for a dead adventurer's card: two items, `AG_MemberCardBloody` and
`AG_MemberCardMorrowindBloody`, both named `Adventurers Guild Card (NPC)` with the same text as `AG_MemberCard`: keep
all of them alike. The game shows the name the plugin gives each copy (`$AG_MemberCard_Name`), so the record's own
name is rarely seen.

A new party affinity, `Obviously a Coincidence` (at least four followers, all of the other sex to the player's):

* Its name, unlock line and effect are in `SKSE/Plugins/AdventurersGuild/traits.json` (`"id": "uhhuh"`), like every
  other affinity's. The word "suspiciously" in its unlock line is the joke: keep its sense.
* `$AG_Why_Opposite`: the line under it while it holds (`{}` = the followers' names). It says "suspiciously" too.
* In the plugin (section 2), its effect `AG_MGEF_Trait_uhhuh_Stamina` carries the same name.

New text in the plugin (section 2), all of it for Show Guild Card:

* The player's line `I'm with the Adventurers Guild. (Show Guild Card)`: the name of four topics
  (`AG_TopicShowCardRiften`, `...Whiterun`, `...College`, `...Treasury`): keep them the same.
* The player's line `I'm a high-rank adventurer. (Show Guild Card)`: the name of the two stronghold topics
  (`AG_TopicShowCardOrcs`, `AG_TopicShowCardOrcGate`): keep those two the same. Only rank A and up are offered it.
* The player's line `You're robbing a ranked adventurer of the Adventurers Guild. Walk away.`: the name of the topic
  `AG_TopicShowCardRobber`.
* Nine replies, by editor ID: `AG_Info_showcard_college_E`, `AG_Info_showcard_college` (Faralda),
  `AG_Info_showcard_treasury` (Rhiada), `AG_Info_showcard_orcs`, `AG_Info_showcard_orcs_gate` (a stronghold's gate
  guard: the same line twice), `AG_Info_showcard_riften`, `AG_Info_showcard_whiterun` (the two gate guards),
  `AG_Info_showcard_robber_AS`, `AG_Info_showcard_robber_B`.
* All of those replies sit in topics of the mod's own. Earlier 1.5.0 test builds carried copies of six vanilla topics;
  the plugin no longer contains any vanilla dialogue record, so there is nothing of the game's own to translate here.

## Since 1.4.0

New keys, all optional (English is shown for any you leave out):

* `$AG_UI_NoDungeonsAtRank`: shown on Intel's Dungeons tab when the hold has none at the player's rank;
  `$AG_UI_NoDungeonsAtRankHall` at the Guild Hall, showing every hold.
* Intel's two tabs: `$AG_UI_IntelDungeons`, `$AG_UI_IntelPoi`, and the short note beside them: `$AG_UI_NoteDungeons`,
  `$AG_UI_NotePoi`; at the Guild Hall, which sells every hold's, `$AG_UI_NoteDungeonsHall`, `$AG_UI_NotePoiHall`, and
  `$AG_UI_ChooseHoldIntel` over its grid of holds.
* Points of Interest categories: `$AG_Poi_outpost`, `$AG_Poi_orc`, `$AG_Poi_camp`, `$AG_Poi_daedric`, `$AG_Poi_stone`,
  `$AG_Poi_landmark`, `$AG_Poi_wreck`. A category someone adds to `guild.json` is keyed `$AG_Poi_<its id>`.
* Buying one: `$AG_Poi_Bought` (place, Merit), `$AG_Log_Poi` (the ledger line: place, Merit).
* `$AG_City_RavenRock`: the tenth counter's town. Its counter is in Morrowind's region, not Skyrim's:
  `$AG_UI_BranchMorrowind` (`{0}` is the town) and `$AG_UI_RegionMorrowind`.
* MCM, System page, the level of rank S: `$AG_MCM_System_Ranks_Header`, `$AG_MCM_System_iSLevel_Text`,
  `$AG_MCM_System_iSLevel_Help`, `$AG_MCM_System_RankLevels_Header`, and the five rows `$AG_MCM_System_RankD_Text` to
  `$AG_MCM_System_RankS_Text`.
* The one-time notice on a game started before 1.4.0: `$AG_Toast_BandsKept`, `$AG_Toast_BandsKeptSub` (the first `{}` is
  the level this game keeps, the second the level new games use).
* Guild Augments (Services): the section `$AG_Sec_GuildAugments` and its note `$AG_UI_NoteAugments`; each Augment's name
  and what it does, `$AG_Aug_<id>` and `$AG_AugDesc_<id>` (packhorse, haggler, quickstudy, hardy, vigor);
  `$AG_Svc_AugDesc` (what it does, then the hours it lasts), `$AG_Note_AugActive` (hours left), `$AG_Buy_Augment`,
  `$AG_Log_Augment`, `$AG_Hud_AugmentOver`.
* A spell tome one rank above your own: `$AG_Svc_TomeAbove` (the tome's rank, then the multiple of Merit).

Changed text, same key: `$AG_MCM_Debug_RankReset_Help` no longer lists the level of each rank (they are a setting now).

The innkeeper's spoken lines for the new counter at Raven Rock are in the plugin file, like the rest of the dialogue.

## Since 1.3.0

New keys, all optional (English is shown for any you leave out):

* Conduct: `$AG_Hud_RepLost`, `$AG_Log_RepLost`, `$AG_Toast_RepLost`, `$AG_Toast_RepLostSub` (the first `{}` is the
  amount, the second the reason), and the reasons themselves: `$AG_Why_Bounty`, `$AG_Why_BountyIn` (`{}` is the hold),
  `$AG_Why_Abandoned` (`{}` is the missive's title).
* Promotion on hold: `$AG_Hud_PromoHold`, `$AG_UI_PromoHold`, `$AG_UI_TodoPromoHold`.
* MCM, Debug page: `$AG_MCM_Debug_Rank_Header`, `$AG_MCM_Debug_RankReset_Text`, `$AG_MCM_Debug_RankReset_Help`, and the
  messages it shows: `$AG_RankReset_Confirm`, `$AG_RankReset_Done`, `$AG_RankReset_NotRegistered`, `$AG_Log_RankReset`
  (keep every `{}`, in order).

Changed text, same keys: `$AG_Svc_Appraisal1`, `$AG_Svc_Appraisal2`, `$AG_Svc_Appraisal3` now say what each level of
Appraisal reads. A translation of the 1.2.0 text still works, but describes the old skill.

## Since 1.2.0

New keys, all optional (English is shown for any you leave out):

* The physical Guild Card: `$AG_Item_GuildCardRank` (the item's name, `{}` is the rank letter), `$AG_Hud_CardIssued`,
  `$AG_Card_HaveOne`, `$AG_Card_NoGold`, `$AG_Card_Replaced`, `$AG_Card_NotCarried`.
* A lost card at the counter (1.4.0): `$AG_UI_CardLost` (the heading over the greyed card), `$AG_UI_CardLostNote`,
  `$AG_UI_CardReplaceBuy` (the button; `{0}` is the fee) and `$AG_UI_CardReplaceNoGold`.
* The Guild Card's chips (1.4.0): `$AG_UI_ChipTimed` shows a running Guild Augment (`{0}` its name, `{1}` whole hours
  left). `$AG_UI_ChipMissives` is gone: the missive counts moved to the stats row long ago.
* `$AG_Dlg_ReplaceCard`: the player's line asking an innkeeper for a replacement card (`{}` is the fee). The
  innkeepers' spoken replies are in the plugin file, like the rest of the dialogue.
* Field Notes on the card: `$AG_UI_TodoHead`, `$AG_UI_TodoQuests`, `$AG_UI_TodoReports`, `$AG_UI_TodoTrophies`,
  `$AG_UI_TodoPromotion`.
* MCM: `$AG_MCM_System_Card_Header`, `$AG_MCM_System_iCardKey_Text`, `$AG_MCM_System_iCardKey_Help`,
  `$AG_MCM_CardKeyConflict` (keep the `
` line breaks and the `{}`).
* MCM Debug page, optional integrations: `$AG_MCM_Debug_Mods_Header`, and the states `$AG_MCM_Int_None`,
  `$AG_MCM_Int_Active`, `$AG_MCM_Int_Inactive`. Mod names themselves are not translated.
