# Changelog

## 2.0.0-beta.4.2

**Fixes & Improvements**
- Fixed a crash in NPC pathing near the guild hall.
- Random adventurers now attack things they should.
- Willem, Marius, and Ylva looks updated.
- Hall NPC faces are now baked into the mod.
- On a controller, left and right on the guild board/counter stay on the row you're on.
- Adjusted the number of NPCs needed in the tavern before the background loops kick in.
- NPCs who sit down in the wrong spot get up and sit properly.
- Hall visitors no longer vanish when you step outside and come straight back.
- Hall touch-ups: tavern seating, the guild counter, items on the tables, and more.
- Bounty requests are only offered for holds that have a bounty to post (better HeadHunter support, too).
- Updated for Missives for the Good Guys 1.41 and Missives for the Bad Guys 1.25: their new missives have Guild ranks too.
- Support for Missives 2026 (but NOT the ESL version)
- Bug: Missives you never took no longer cost reputation or land you a bounty, and you only lose reputation for the ones you fail yourself.
- Adventurers with certain personalities now answer correctly when you try to recruit them.

## 2.0.0-beta.4.1

**Fixes & Improvements**
- NPCs, the registration notice and the Party board no longer place the guild hall in Riverwood when it's at Solitude.
- Fixed a crash at a guild counter or when saving with mods that use accented letters in names not encoded in UTF-8 (e.g. Kingdom of the Pale).
- Guild bounties now work with HeadHunter.
- Townsfolk requests that NPCs no longer offer are taken down (or cancelled if you already took them.)
- Promotion trial creatures that wander off are replaced, and a cancelled trial can be started again.
- Various guild hall touch-ups: mainly the hearths and plaster.
  - Includes a new plaque honoring the Guild's heroes in the main hall

## 2.0.0-beta.4

**New**
- More randomly generated NPC adventurers and parties - more visit the guild hall and more out on the roads.  
- New NPC adventurer interactions:
 - Recruit: they may turn you down based on your rank & speech skill, their temperament, and whether they're willing to leave their own party if they're in one.
 - Assist: adventurers or parties may be found fighting a battle out in the wilds; help them for a reward.
 - Tag-along: join another party for a job.
 - Challenge:  More rarely, some adventurers may challenge you to a fight.
 - Trade: Fellow adventurers may be willing to trade items and sell/buy adventuring gear.
- SkyrimNet & CHIM: New actions with NPC adventurers: Ask them to join you, trade, or if they have a job you can tag along on (or back out of one).
- New named parties on the Leader Board.  You can also find and meet all the active parties on the board now.
- More lively tavern with new dialog, idles, and sounds.
- New MCM menu page for the NPC Adventurer features
- Magelight UI: the Guild Card is listed in Magelight's Mods panel while you carry it (reqs Magelight UI 1.11+).
- Townsfolk Requests (reqs SkyrimNet 1.4+): a new tab on the counter's Quests page lists people in each hold who have work for an adventurer (vanilla side quests with some extra flair and guild rewards). - thanks to Min!
- The jarl of Whiterun now recognizes the guild hall in Riverwood during the main quest.
- Installer: the hall's own textures or your own texture mods.  New 4k texture pack too.
- Crimes against the guild now work... killing a fellow adventurer in front of everyone in the guild hall now plays out as you'd expect.

**Fixes & Improvements**
- The Guild Hall's exterior gets some Nordic touches so it doesn't look out of place as much in Skyrim.
- City Missives boards should no longer empty out after a visit to the Guild Hall.
- Hall windows no longer glare.
- NPCs leave the hall properly and no longer get stuck on the decks or the basement stair.
- Vampire missives point the right way after Dawnguard. (in-mod patch for Missives bug)
- Miraak can now join the guild if you have a mod that turns them into a follower.
- The rank C trial's armored troll now fights you if you're in the Dawnguard (Vohd in Caralion's quest too).
- Trial creatures and Vohd now stay near their spot instead of wandering off.
- The hall's barkeeper counts as an innkeeper for other mods that look for it (by request)
- Other mods' decorations that clipped with the hall are now properly hidden. For example, Ancient Land's Snow Elf archway no longer clips with the Riverwood hall.
- Vanilla's roadside adventurers no longer count as Guild members (since the mod now has its own).
- Number of dungeons left to clear and report now shown in Guild Secrets quest.
- Cleaned-up logging.
- Misc. stability improvements.

## 2.0.0-beta.3

**Fixes & Improvements**
- Notices that sit untaken on The Notice Board now get refreshed (MCM option for how often).
- Fixed a rare crash when adventurers leave the hall.
- Followers no longer get stuck around Riverwood's west street (navmesh cleanup).
- Serana can now be registered at the counter during the Dawnguard questline.
- Hall windows no longer glare white with Lux installed.
- AG hall plugin is now fully translatable with just Strings files, so translations no longer need to replace the plugins.

## 2.0.0-beta.2

**Fixes & Improvements**
- Fix for hang on game load issue
- Reduced zip size
- Small performance improvements inside of the hall

## 2.0.0-beta.1

**New**
- New Quest: For those who reach the very top of the Guild. What's next after S?
- New Quest: Nessa has a story of her own; can you help her become an adventurer?  (HINT: ask her about her bow once you're at least rank C.)
- Appraisal II now gives additional info about dungeons (enemy types and numbers)
- New console commands: `ag show`, `ag add`, and `ag set`.  Now you can use the console to adjust your rep, merit, and more!

**Changes**
- Promotion trials rebalanced.
- Rework of random adventurers in Skyrim, and now some of them visit the hall.
- Rework of bounties at all Guild counters.

**Fixes & Improvements**
- Complete rework of the front, back, and basement doors.  They work correctly now!
- NPCs can correctly navigate in and out of the guild hall now.
- Weather outside is correctly carried inside.
- Better controller navigation on the board and counter.
- Fixed the dragon's anchor for the S-rank trial; now stays where it's supposed to be.
- Complete rework of guild box generation - item types, quality, & blessings all improved (and more quickly).
- Followers no longer drop through the hall's front steps on the way out and NPCs outside shouldn't get trapped by the mesh either.
- Various navmesh fixes and improvements.
- Numerous tweaks & fixes to the hall itself.

## 2.0.0-alpha.4

**New**
- Second optional location for the guild hall. The same hall on the snowy hillside on the road to the Thalmor Embassy north of Solitude.
- Rerun the FOMOD to switch. Switching the hall's location on an existing save takes the old hall down and puts the new one up.
- The Guild Hall has a map marker.
- New MCM toggle (System > Work one rank above): take missives, notices and dungeon intel one rank above your own. Off by default.
- Various improvements to the hall.
- Hall residents walk to the training room before practice, and Marius coaches them at the dummies and targets.
- Marius finally looks his age.

**Fixes**
- Better hall lighting for vanilla setups without Light Limit Fix.
- Followers path more reliably on the hall's outside stairs.
- Fixed the hall's timber frame poking up through the roof at the eaves.
- Hall folk no longer get stuck in a conversation that never ends (e.g. when the other speaker walked off).
- Followers no longer get pulled into hall banter, and seated banter waits until both are sitting.
- Misc. fixes for coc and the doors.

## 2.0.0-alpha.3

**Fixes**
- Fixed guild hall navmesh compatibility with tree and rock mods that change how NPCs path around them.
- Fixed and optimized some issues with the hall clean-up code which removes trees, rocks, and objects which would conflict with the guild hall.
- Footsteps and music fixed inside the guild hall.

## 2.0.0-alpha.2

**Fixes**
- Fixed a crash near the Guild Hall with tree or rock mods that change how NPCs path around them (common in large load orders).
  - With those mods, followers can't use the hall's outside stairs and terrace for now; a proper fix is in the works.

## 2.0.0-alpha.1

**New**
- The Guild Hall: the Adventurers Guild's own hall next to Riverwood
- New guild NPCs
- New guild quests (more to come!)
  - includes trials for being promoted to the next rank (w/ guild hall only)
- Other adventuring parties (including a leaderboard in the guild hall)

**Other Changes**
- FOMOD installer lets you choose: the dedicated Guild Hall, or no standalone hall.
  - With the hall installed, registration and promotions happen at the hall. Without it, the inns handle everything as before.
- New voice pipeline for high quality voiced lines
  - not all voiced lines re-recorded yet; guards for example still have the recordings from 1.6 at the moment
- Supports Magelight UI now.
  - You can use this instead of Prisma UI now; but the mod should continue working with either

## 1.6.3

**Balance Changes**
- Reputation needed for each rank raised: D 150, C 550, B 1400, A 2800, S 5000.
- Dungeon reports pay less Reputation: E 8, D 15, C 30, B 55, A 65, S 100.

**Improvements & QoL**
- New MCM slider (System > Reputation for ranks): scale the Reputation each rank needs, 50% to 200%, for games that level faster or slower.
- New MCM toggle (System > Work one rank above): take missives, notices and dungeon intel one rank above your own. Off by default.

**Changes**
- Innkeepers and NPCs across Skyrim re-voiced, each in a voice cloned from their own lines.
- Fewer NPC lines: about 350 of the weaker and repetitive ones are cut, so what is left comes up less often and sounds fresher.

**Fixes/Bugs**
- Fixed Elda's inn being called Candlelight Hall instead of Candlehearth Hall.
- Fixed a crash opening a guild counter, or saving, when a mod gives a name an accented letter its plugin doesn't store as UTF-8 (Kingdom of the Pale's Thane Begjær at the Dawnstar counter).

## 1.6.2

**Fixes/Bugs**
- Fixed SkyrimNet 29.2 warning that the Guild's rank prompt has no render mode check.

## 1.6.1

**Fixes/Bugs**
- Fixed the Whiterun, Windhelm, Solitude, Markarth and Riften missive boards staying empty with Missives for the Good Guys or the Bad Guys installed.
- Fixed a crash when a guild card's model could not load: highlighting the card in an inventory now shows a plain note instead.

**Changes**
- Serana's Guild lines are re-voiced, closer to her own voice.

## 1.6.0

**New**
- Guild Boxes: Powerful items from the Guild's vaults, opened at the counter, with a random enchanted weapon, armor or jewelry inside.
  - Guild Box from D rank, basic gear with a minor enchantment
  - Blessed Box from C, better quality gear with a better enchantment
  - Cursed Box from B: better gear with a powerful enchantment plus a meaningful curse
- Perk training: one perk point for each rank from D to S, paid in Merit.
- Missives for the Good Guys and Missives for the Bad Guys count as Guild missives, ranked E to C. (new optional integration)

**Fixes/Bugs**
- Whiterun's "Gather Common Ore" missive is gone. A bug in Missives meant it could never be handed in. If you already took it, discard the note at no cost.
- A new game no longer shows the "Rank levels kept" notice.

**AI Frameworks**
- SkyrimNet Optimizations
  - NPCs know about Guild Boxes, perk training and the new missives.
  - Ranks, your record and parties now use SkyrimNet's native decorators. Lighter on the game, and the "Decorator 'ag_join_status' not found" errors after loading are gone.
  - Much smaller prompts: the Guild guidelines went from about 1,600 tokens to about 150, and only NPCs with a tie to the Guild get them. Everyone else gets the details from world knowledge when the Guild comes up.
- CHIM integration: NPCs know the Guild's lore, their own rank and party, and counter keepers know your record. They can also do Guild business: open the counter, register you, hear your promotion case, take your reports and more.

## 1.5.1

**Fixes/Bugs**
- Fixed a crash when opening the Guild counter on load orders where another mod empties the game's default Gold object.
- Summoned and raised followers (conjurations, Raise Zombie, Dead Thralls...) no longer register with the Guild.
- The MCM now shows English text instead of `$AG_MCM_...` keys when the game runs in a language with no translation installed. On a save made before 1.5.1, the mod's name in the MCM list may still show the key: type `setstage SKI_ConfigManagerInstance 1` in the console once to refresh it.

## 1.5.0

**Guild Cards**
- Guild Cards now have thier own in-game model.
- Stamps! Clear and report enough dungeons in a hold to earn its crest stamp on your card. Merchants of a stamped hold
  might offer you a discount.
- Show Guild Card: flash your card to certain NPCs such as the Whiterun and Riften gates to get in (just like in a real Ikesai).
- Every other adventurer now carries a card of their own.  Return the guild card of a fallen adventurer for additional rep.  Cards taken/stolen can be returned as well.  You may even find the occational lost & worn guild card out in the wild now too.

**New Guild Stuff**
- Jarls' bounties are Guild work now: ranked, listed at the counter under the new Bounties tab, and worth Merit and
  Reputation when you report them. The steward still pays the gold.  More Guild quests!
- Missives - Voice and Quest Expansion: its missives are Guild missives too (optional).  Even more Guild quests!!  
- One new party affinity added
- Monster Hunt Missives: its hunt contracts are Guild missives too (optional), ranked by what you hunt.
- Pay off all of your bounties at any Guild counter (Services), for a small Guild fee. No jail, and you keep the loot.
- Missive boards refresh after you register or rank up, and the counter tells you when the local board has new work waiting (or how long until it does).
- Missives from other mods are tagged at the counter: [VQE] and [MH].
- SkyrimNet: adventurers can show you their guild card, and NPCs know about the dungeon dead 

**Audio**
- Guild notices come with sound: the Guild Drums (new, made for the mod), Skyrim's own sounds, or none. Volume is
  adjustable.
- New Audio page: notification sounds and volume, plus switches for NPC greetings, follower comments, NPC
  interactions and the Guild reps' voiced lines.  

**Fixes/Bugs**
- A dungeon entered through a cell with no zone of its own is ranked by the dungeon, not by your level.
- Guild Cards dropped no longer fall through floors.
- Fewer hunters are Guild members: one in five instead of three in five.
- Fixed the infinite loading screen on older Skyrim versions (before 1.6.629).
- Dogs and other animal followers no longer join the Guild. (goodbye favorite bug)
- Followers say each of their Guild lines only once per playthrough (and less often while travelling with you).
- Only a bounty you can actually pay (in a hold) puts promotion on hold or costs Reputation, and the counter now says where it is.
- The "Join the Guild" missive leaves your inventory once you register.
- SkyrimNet: NPCs bring up the Guild only when it fits the conversation.
- The MCM's Audio page warns when another mod has replaced the Skyrim notice sounds; its Debug page now lists Missives - Worldspace Additions and Monster Hunt Missives.

## 1.4.3

**Fixes/Bugs**
- The MCM opened on an empty panel until you clicked System or Debug. It now opens on the System page.

## 1.4.2

**Fixes/Bugs**
- Registering, promotions, the Guild counter and replacement cards did nothing for some players: the mod now
  recognizes its own lines as they are spoken as a backup instead of relying on a list made at start-up.
- Wrye Bash encountered a number of semantic errors when attempting to build a Bashed Patch with this mod. Fixed.
- Ysolda, Sorex Vinius, Nils and Talen-Jei could be treated as running a Guild counter while the real innkeeper was
  alive and well. They no longer are, and saves where it already happened fix themselves on load.
- Jobs above your rank are no longer taken off the boards while a save is loading unless the Guild's own save data
  was read without a problem. They still come down when you walk up to a board.

**Support**
- The log says more when something goes wrong (and nothing extra when it doesn't). If you report a problem, please
  attach `AdventurersGuild.log`.

## 1.4.1

**Fixes/Bugs**
- For VR players using SteamVR: the laser pointers work again with Prisma UI 1.5.1. That version only points under
  OpenComposite, so the Guild counter opened but could not be used or even closed. Adventurers Guild now includes its own
  fix (dynamically applied only if needed) which gives Prisma UI what it was missing for SteamVR users.
  This *may* bring the lasers back for other Prisma UI mods too.

## 1.4.0

**World Building and NPCs**
- The Adventurers Guild now has a counter on Solstheim: Geldis Sadri at the Retching Netch in Raven Rock!
- With Missives - Worldspace Additions installed, the Raven Rock missive board is a Guild board too (new integration)
- Hundreds of new and reworked voiced lines for NPCs: Solstheim, the Dawnguard, housecarls, jarls, stewards, and many
  others all across Skyrim.
- Named adventurers who travel with you rise in rank as they level, and say so

**Balance Changes**
- Rank S is actually rare now. In a new game it starts at level 80, not 60, and level alone is no longer enough: only
  the oldest dragons, dragon priests and a few legends are S. Wildlife capped at B.
  - No more A-rank skeevers!
  - Other adventurers stop at A. Only you and your companions can be S
- Nobody loses a rank or gets the rug pulled. A playthrough already under way keeps its old levels (S at 60) until you
  change the new setting yourself or start a new game.
- Trophies earn less Merit across the board, the big game most of all (a dragon bone is 6, down from 15). Trophies
  from other mods' creatures pay 1 Merit per 25 gold of value, up to 4
- Guild training costs more Merit from rank C up. What you have already trained is untouched.

**New Guild Stuff**

*Intel*
- New Points of Interest tab: the Guild sells the whereabouts of Orc strongholds, standing stones, Daedric shrines,
  camps, landmarks, shipwrecks and more

*Services*
- New Guild Augments: a boon for the road that lasts a day, one at a time (carry more, better prices, faster skill
  gains, hardier, or a little more Health, Stamina and Magicka)

*Shop*
- Spell tomes one rank above your own can now be bought, at twice the Merit
- A lost Guild Card can be bought again on the counter's Guild Card tab, as well as by asking the rep

**Improvements & QoL**
- A little polish on the look of the Prisma UI; better theming with Skyrim's palette and aesthetic.
- A running Guild Augment shows on the Guild Card with the hours it has left
- New MCM setting, Level for rank S (60 to 120), for games that level far past 80 or scale their enemies up. The same
  levels apply to your promotions, threats, dungeons and other adventurers
- An empty Dungeons tab now says why: nothing in this hold at your rank
- Stendarr's Beacon and the Hall of the Vigilant are Points of Interest now, not dungeons
- Dawnstar's lines change correctly once the nightmares end

**Fixes/Bugs**
- The Guild counter, Guild Card and notices now scale up on screens larger than 1080p (they were tiny at 4K)
- Places a quest has not yet put on the map are no longer sold as intel
- A rank A guild quest (The Notice Board's dragon bounty) paid no Merit or Reputation on its report. It now pays 30
  Merit and 65 Reputation
- Followers who also work at an inn (Immersive Wenches and the like) no longer offer Guild dialogue while they travel
  with you
- "Jarl" is pronounced the way Skyrim says it in every voiced line
- A few voiced lines that opened with a distorted first word were re-recorded

**Misc.**
- SkyrimNet: NPCs know about the Guild on Solstheim, what rank S means now, and Guild Augments and tomes
- Translations: new text for the Points of Interest tab, Guild Augments, the rank S setting and the lost Guild Card
  (the keys are listed in docs/TRANSLATING.md). Anything not yet translated shows in English

## 1.3.1

**Fixes**
- Loading the game took far longer with 1.3.0 on large load orders (minutes on the biggest). The search for trophies
  from other mods' creatures is now quick and no longer happens while the game loads

## 1.3.0

**Threat Ranks Reworked**
- Threat ranks should now reflect how dangerous a creature is, not based only on its level
- Works for creatures added or changed by other mods (may not be perfect for some added creatures without deeper
  integration/awareness, but much improved over previous logic)
- No more E-rank giants!

**Appraisal**
- Each level of Appraisal now reads more of what is out there; what you cannot read yet shows as [?]
- Small nerf to Merit bonus on trophies

**Conduct**
- Having a bounty on you now costs you Reputation and can put promotion on hold (the Guild only cares what you do
  outside of the guild if you get caught and risk their relationships with the local jarls)
- Abandoning a missive costs you some Reputation now as well

**World Building and NPCs**
- Additional active adventurers (Sinmir, Mjoll, Annekke, etc.)
- Erik/Erik the Slayer guild integration
- Random adventurer encounters on the roads
- Inn Keeper Contingency Protocol (Nils might be the best guild rep now)

**Trophies**
- The Guild buys trophies from hostile creatures added by other mods

**Other**
- The Guild's notice is handed out when you use a Missives board, not when you walk past one and fixed the
  "register first" reminder repeating near a Missives board
- MCM Debug page: recalculate rank from level
- SkyrimNet: updated lore and NPC bios to match all other changes here

## 1.2.0

**Guild Card**
- You now carry a physical Guild Card. Read it from your inventory anywhere in Skyrim to see your Guild Card page:
  rank, progress toward the next rank and career record, without a trip to a hold capital.
- The innkeeper hands it over when you register, and it is updated to your new rank at each promotion. Members from
  earlier versions receive theirs when they load their save.
- Read away from a counter, the card carries Field Notes: reports ready, quests in progress, trophies to sell, and
  a note when you are eligible for promotion.
- The first card is free. If you sell or lose it, ask the innkeeper at any Guild counter for a replacement (25 gold).
- Optional key to open the card (MCM, System page). None is set by default. In VR, VRIK's gesture
  menu offers "Adventurers Guild: Guild Card" as an action.

**Other**
- MCM, Debug page: the optional mods Adventurers Guild works with (Missives, The Notice Board, SkyrimNet) and
  whether each is Active, Inactive or Not Detected.
- SkyrimNet: NPCs know what each rank is trusted with, and about the guild card; an innkeeper can hand over a
  replacement card in conversation.

## 1.1.0

**Parties**
- A party can now have up to nine companions (it was four). The Party tab pages its list, and the Analysis chart shows
  everyone at once.
- The Party Bond armor bonus is a flat +20 while at least one member is with you. It was +10 for each member present.

**Fixes**
- Followers that another mod edits (for example Jenassa with Interesting NPCs installed) were not recognised as party
  members: no "With you", no Bond, no Affinities. Fixed. Existing saves are repaired when they load, and the log
  (`AdventurersGuild.log`) says how many saved entries were corrected.
- Dungeon notices no longer appear before you have joined the Guild.
- A dungeon's threat rank is now part of Appraisal, like the ranks on names and health bars: without Appraisal I a
  member is still told to report a cleared dungeon, but not its rank.

**Guild counter**
- The window is wider (1280 instead of 1080), and it scales down to fit a smaller screen.
- Buttons and tabs grow with their text, and nothing is shown below 90% of its size before it would be cut.

**Translations**
- The branch city names, the "[Rank X]" label on quest titles and a few more texts can now be translated.
- Accents on capital letters are no longer cut off on the Guild Card.
- Translators can test a language without changing the game's own: `[Debug] Language` in `AdventurersGuild.ini`.
- See `docs/TRANSLATING.md` ("Since 1.1.0") for the new keys.

## 1.0.1

- Licensing only: the plugin is GPL-3.0-or-later (it is built on CommonLibSSE-NG). The download includes the license
  text and notices. No functional changes.

## 1.0.0

- First release.
