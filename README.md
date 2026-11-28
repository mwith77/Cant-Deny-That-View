# Can't Deny That View

Hides parts of the HUD and of the prompts in The Last of Us Part I and The
Last of Us Part II, and silences the sounds some prompts make. Each setting
covers one thing: the sound of the look prompt, of the hint prompt, of a
conversation becoming available or of one being accepted; the glow on pickups
and collectibles, or the light sweep across a special item's prompt; or one
kind of prompt, from pick-ups and doors to stealth kills, lock picks and
minigames. Hide HUD hides the HUD elements chosen on a list, always or by a
key that hides and shows them.

Of the HUD elements, the ones the game's own HUD page has a setting for are
hidden by switching that setting OFF while the HUD is hidden, and back to the
player's value when it is shown again. The others, such as button prompts and
on-screen messages, the mod hides itself.

Version 1.0.0, for The Last of Us Part I 1.1.5.0 (`tlou-i.exe`) and The Last
of Us Part II 1.6.10721.105 (`tlou-ii.exe`), both from Steam, with the version
numbers each game's Options menu shows. In any other version of the games it
does nothing, and says so in its log.

It loads through
[Endure and Survive: Universal Mod Loader](https://github.com/mwith77/Endure-and-Survive)
(called TLOU Plugin Loader up to version 1.1.0), version 2.0.0 or later, and
does nothing without it. Its settings page is drawn by
[Mod Menu Framework](https://github.com/mwith77/Mod-Menu-Framework), version
1.3.0 or later; without the framework the same settings are edited in the ini
directly.

The release ZIPs, one for each game, are on this repository's Releases page and
on Nexus Mods:
[The Last of Us Part I](https://www.nexusmods.com/thelastofuspart1/mods/288),
[The Last of Us Part II](https://www.nexusmods.com/thelastofuspart2/mods/972).
The loader is on Nexus Mods for
[The Last of Us Part I](https://www.nexusmods.com/thelastofuspart1/mods/226)
and [The Last of Us Part II](https://www.nexusmods.com/thelastofuspart2/mods/868),
and the framework for
[The Last of Us Part I](https://www.nexusmods.com/thelastofuspart1/mods/227)
and [The Last of Us Part II](https://www.nexusmods.com/thelastofuspart2/mods/869).

## Files

| File | Contents |
| --- | --- |
| `cant_deny_that_view.cpp` | The mod: the silenced sounds, the removed effects, the hidden prompts and HUD elements, and the game's HUD settings switched while they are hidden. |
| `cant_deny_that_view.rc` | The version resource, and each game's `cant_deny_that_view.ini` built into the DLL as its default settings. |
| `tlou_plugin_sdk.h` | The loader header the mod includes (Endure and Survive 2.0.0's). |
| `build_view.bat` | Builds the DLL. |
| `LICENSE` | The MIT License. |
| `The Last of Us - Part 1\Mods\Can't Deny That View\cant_deny_that_view.ini`, `The Last of Us - Part 2\Mods\Can't Deny That View\cant_deny_that_view.ini` | Each game's settings, with their defaults. |
| `The Last of Us - Part 1\Mods\Mod Menu Framework\Mod Menus\cant_deny_that_view.menupage`, `The Last of Us - Part 2\Mods\Mod Menu Framework\Mod Menus\cant_deny_that_view.menupage` | The settings page, one for each game. |

The folders `The Last of Us - Part 1` and `The Last of Us - Part 2` are laid
out as their files go into each game's folder.

## Building

From the x64 Native Tools Command Prompt for Visual Studio, which provides
`cl` and `rc`, run `build_view.bat` in this folder. It builds
`cant_deny_that_view.dll` and its map, `cant_deny_that_view.map`. One DLL
serves both games, and takes the default settings of the game it runs in.

## Installing

Laid out as it goes into the game folder, under a folder of its own in `Mods`:

    Mods\Can't Deny That View\              cant_deny_that_view.dll
    Mods\Mod Menu Framework\Mod Menus\      cant_deny_that_view.menupage (that game's page)

Each game's release ZIP holds these files under `Mods`, and is extracted into
that game's folder, the one holding `tlou-i.exe` or `tlou-ii.exe`. It needs
Endure and Survive: Universal Mod Loader 2.0.0 or later in the same game, which
loads it, and Mod Menu Framework 1.3.0 or later for its settings page.

The ZIPs carry no ini. At its first start the mod writes
`cant_deny_that_view.ini` beside its DLL, with that game's defaults, where it
is missing or empty, and adds any setting it lacks, keeping every value
already set, so updating never resets it.

Uninstalling is deleting `Mods\Can't Deny That View` and
`Mods\Mod Menu Framework\Mod Menus\cant_deny_that_view.menupage`. No file of
the game's own is changed. While the mod has one of the game's settings
switched OFF, a save or the game's profile written meanwhile holds the player's
own value for it.

## Settings

Each game's page, CAN'T DENY THAT VIEW, has the settings below. They are kept
in `cant_deny_that_view.ini`, and a change, from the page or in the ini, takes
effect while the game runs.

### Sounds, effects and prompts

Each of these is a switch, OFF (`0`) by default, kept in the ini's `[sounds]`,
`[effects]` or `[prompts]` section.

| Setting | In the ini | What it does when ON (`1`) |
| --- | --- | --- |
| Silence Look Prompt Sound | `silenceLookPromptSound` | Silences the sound played when the look prompt appears. |
| Silence Hint Prompt Sound | `silenceHintPromptSound` | Silences the sound played when the hint prompt appears. |
| Silence Talk Chime | `silenceTalkChime` | Silences the chime played when a conversation becomes available, at a person or at an object. |
| Silence Accept Click | `silenceAcceptClick` | Silences the click played when a conversation is accepted. |
| Remove Object Glint | `removeObjectGlint` | Removes the pulsing glow from pickups and collectibles. It applies as an object is first loaded, so an object already in view when it is turned ON keeps its glow. |
| Remove Prompt Light Sweep | `removePromptSweep` | Removes the light sweep across a special item's yellow prompt; the prompt stays yellow. |
| Hide Look Prompt | `hideLookPrompt` | Hides the look prompt. |
| Hide Interact Prompts | `hideInteractPrompts` | Hides the prompts at pick-ups and doors, and the other prompts with no icon, but not conversation or inspect prompts, nor, in Part II, journal prompts. It also switches the game's own Pick-Up Prompts setting OFF. |
| Hide Conversation Prompts | `hideConversationPrompts` | Hides the prompts that start a conversation. |
| Hide Inspect Prompts | `hideInspectPrompts` | Hides the prompts that start an inspection of an object. |
| Hide Journal Prompts | `hideJournalPrompts` | Part II only: hides the prompts at journal entries. |
| Hide Stealth Kill Prompts | `hideStealthKillPrompts` | Hides the stealth kill prompts. |
| Hide Grab Prompts | `hideGrabPrompts` | Hides the grab and strike prompts, by switching the game's own Grab/Strike Prompts setting OFF. |
| Hide Dodge Prompts | `hideDodgePrompts` | Part II only: hides the dodge prompts, by switching the game's own Dodge Prompts setting OFF. |
| Hide Button Mash Prompts | `hideButtonMashPrompts` | Hides the button mash prompts. |
| Hide Weapon Cross Prompts | `hideWeaponCrossPrompts` | Hides the weapon cross's prompts, such as hold to craft and hold to swap. |
| Hide Inspect HUD | `hideInspectHud` | Hides the prompts shown while inspecting a collectible. |
| Hide Lock Pick Prompts | `hideLockPickPrompts` | Hides the lock pick prompts. |
| Hide Minigame Prompts | `hideMinigamePrompts` | Hides the minigame prompts. |
| Hide Reminders | `hideReminders` | Hides the reminder prompts; tutorial cards are kept. |

The last six, from Hide Button Mash Prompts to Hide Reminders, hide a prompt as
the game makes it, so a prompt already made when one of them is turned ON
stays until it is made again. In Part II, Hide Lock Pick Prompts turned OFF
while Hide Minigame Prompts is ON leaves the lock pick prompts it hid hidden
until they are made again, and the same holds the other way round.

### Hide HUD

| Setting | In the ini | Default | What it does |
| --- | --- | --- | --- |
| Hide HUD | `hideHud` | Off (`0`) | Hides the HUD elements chosen on the list below: Always (`1`), or By Key (`2`), where each press of HUD Key hides or shows them. |
| HUD Key | `hudKey`, `hudKeySecondary` | F6, no second key | The key, and a second key, that hide and show the chosen elements while Hide HUD is By Key. It is independent of the game's own Hide HUD key, and can be changed only while Hide HUD is By Key. |

Both are kept in the ini's `[hud]` section, a key as its Windows virtual-key
code in hexadecimal.

The list under Hide HUD can be changed only while Hide HUD is Always or By
Key. A row that is ON is hidden by Hide HUD; every row is ON at first except
Reticles. Each row is kept under its own key in the ini's `[hudElements]`
section, `1` for ON, and the page also lists the rows that are ON in
`hiddenElements`.

The rows under Hidden by the Game's Own Settings are the settings of the
game's own HUD page:

| Row | In the ini | What Hide HUD hides |
| --- | --- | --- |
| Reticles | `reticles` | The reticle. |
| Weapon Cross | `weaponCross` | The weapon cross. |
| Slot Prompts | `slotPrompts` | The weapon cross's slot prompts. |
| Damage Indicators | `damageIndicators` | Damage indicators. |
| Awareness Indicators | `awarenessIndicators` | Awareness indicators. |
| Hit Markers | `hitMarkers` | Hit markers. |
| Arc-Throw (Part II: Arc-Throw Path) | `arcThrow` | The arc-throw path. |
| Health and Weapon | `healthAndWeapon` | The health and weapon HUD as one setting: the health bar, the weapon and ammo display and status effects. |
| Health Bar | `healthBar` | The health bar. |
| Weapon and Ammo Display | `weaponAndAmmoDisplay` | The weapon and ammo display. |
| Status Effects (Part II) | `statusEffects` | Status effects. |
| Tutorial Messages | `tutorialMessages` | Tutorial messages. |
| Hints | `hints` | Hint prompts. |
| Speedrun Timer (Part II) | `speedrunTimer` | The speedrun timer. |
| Pick-Up Notifications | `pickUpNotifications` | Pick-up notifications. |
| Dodge Prompts (Part II) | `dodgePrompts` | Dodge prompts. |
| Grab/Strike Prompts | `grabStrikePrompts` | Grab/strike prompts. |
| Pick-Up Prompts | `pickUpPrompts` | Pick-up prompts. |
| Interact Prompts | `interactPrompts` | Interact prompts. |
| Collectible Tracking | `collectibleTracking` | Collectible tracking. |
| Boss Health (Part II) | `bossHealth` | Boss health bars in No Return. |
| Listen Mode Indicators (Part II) | `listenModeIndicators` | The listen mode markers for supply caches and dead drops in No Return. |
| Gambits (Part II) | `gambits` | Gambit messages in No Return. |
| Mods (Part II) | `mods` | Mod activations in No Return. |
| Encounter Display (Part II) | `encounterDisplay` | The encounter display in No Return. |
| Hideout Currency (Part II) | `hideoutCurrency` | The hideout currency display in No Return. |
| Enemy Markers (Part II) | `enemyMarkers` | Enemy markers in No Return. |
| Countdown (Part II) | `countdown` | Wave and encounter countdowns in No Return. |
| Performance HUD | `performanceHud` | The performance HUD. |

The rows under Hidden by Can't Deny That View, the same in both games, are
hidden by the mod itself:

| Row | In the ini | What Hide HUD hides |
| --- | --- | --- |
| Button Prompts | `buttonPrompts` | Button prompts, such as the look prompt. |
| Messages | `messages` | On-screen messages. |
| Stealth Kill Prompts | `stealthKillPrompts` | Stealth kill prompts. |
| Listen Mode Icons | `listenModeIcons` | Listen mode icons. |
| Inspect Pages | `inspectPages` | The prompts shown while inspecting a collectible. |
| Localization Text | `localizationText` | Text placed in the game world in the localised language. |
| Minigames | `minigames` | Minigame prompts. |
| Death Tips | `deathTips` | The tips shown after a death, and with them the continue prompt, so a death shows a black screen. |

### The game's own settings

The rows under Hidden by the Game's Own Settings, and the game's Pick-Up
Prompts, Grab/Strike Prompts and Dodge Prompts settings that Hide Interact
Prompts, Hide Grab Prompts and Hide Dodge Prompts use, are switched OFF on the
game's own HUD page while the mod needs them off, and back to the player's
values afterwards. A save or the game's profile written meanwhile holds the
player's values, not OFF.

A setting is switched only while the game's HUD page lets its row be changed.
On Grounded, where the game locks the rows of the health and weapon HUD and of
Grab/Strike Prompts, these stay as the game has them, unless
[You Can't Stop This](https://github.com/mwith77/You-Cant-Stop-This) shows
those parts of the HUD.

## Logs

The mod keeps one log, `Mods\Can't Deny That View\cant_deny_that_view.log`,
newest line first, at most 1 MB, and writes only failures and errors.
