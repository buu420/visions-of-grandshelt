# Visions of Grandshelt

Visions of Grandshelt is an accessibility mod for FINAL FANTASY RESONANCE on Windows and Linux with Steam Proton. It adds screen reader access to menus, equipment, tutorials, dialogue and combat. Story navigation, auto-walk and an audio or vibration beacon help you explore. Audio descriptions cover selected movies and scripted scenes.

## Install

This beta supports the 64-bit Windows Steam builds 24250053 (game version 1.0.1.0) and 27109489 (game version 1.0.2.0). On Windows, install the [Microsoft .NET 9 Desktop Runtime for Windows x64](https://dotnet.microsoft.com/en-us/download/dotnet/9.0).

In [Accessibility Mod Manager](https://github.com/RealAmethyst/AccessibilityModManager), choose **Visions of Grandshelt** for **FINAL FANTASY RESONANCE** from [Buu's Mods](https://github.com/buu420/buu-s-mods) and select the beta. Close the game before installing or updating. Start your screen reader and launch the game from Steam.

For manual installation, open the game's local files from Steam. Extract the Windows ZIP into that folder so `FFRS` and `ResonanceAccess` are beside `FFRS.exe`. The package places its loader at `FFRS/Binaries/Win64/dwmapi.dll`. Back up an existing loader at that path before replacing it.

The Windows and Amethyst downloads both include the game-local Reloaded loader, Prism, localization and description assets.

### Linux (Steam with Proton)

Start Orca before you launch the game. Use **Proton 11** for this beta. An earlier build crashed with speech enabled on Proton Experimental. In the Linux Accessibility Mod Manager, select the same beta as on Windows. The manager sets up the Windows runtime, the speech bridges and the Steam launch option.

For a manual install, extract the Windows ZIP as above. Install the .NET 9 Desktop Runtime for Windows x64 into the game's Proton prefix, then set this as the game's launch option in Steam, replacing the example path with your own game folder. Keep the quotes and `%command%`.

```
sh "/path/to/FINAL FANTASY RESONANCE/ResonanceAccess/linux/resonance-access-proton.sh" %command%
```

The details and what has been tested are in [Linux support](docs/linux.md).

## Start playing

- **F5** reviews the current selection or dialogue. **F9** reviews the screen or the presented battle status. **F10** reads controls and availability.
- In the field, **Home/End** change category and **Page Up/Page Down** choose a target. **Delete** starts the directional beacon. **Right Shift+Delete** starts auto-walk.
- On a controller, hold **RB/R1** and use the **D-pad** to browse categories and targets. Click the **left stick** for guidance or the **right stick** for auto-walk. In battle, click the left stick for the party status panel.
- Open **System → Accessibility Options** to choose Audio, Vibration or Both for the route beacon. Use **Try directions** to learn the patterns on an Xbox controller. Wall, NPC and object sounds keep their own settings.

Use the game's interaction button when Story guides you to a door, switch or person. See the [full control guide](docs/controls.md) for combat review, automatic route continuation and how to steer on the supported airship and boat legs.

## Languages and beta testing

The mod follows the game's Text Language setting. French, German, Spanish (Spain), Japanese, Korean, Simplified Chinese and Traditional Chinese use the screen reader for displayed subtitles and audio descriptions. English audio descriptions use recordings.

Version 0.2.126 adds landmark names and intermediate stops for **Tablet Shards** in **Wind Shrine** and the **Cave of Waters** and improves routes in ten other areas. See the [Tablet Shard navigation notes](docs/release-notes-0.2.126.md).

Version 0.2.125 improves chest and save point routes in **Dragon’s Maw** and **Forest Path**. If a monster blocks the trail in Dragon’s Maw, guidance names it as your next stop. See the [navigation notes](docs/release-notes-0.2.125.md).

Version 0.2.124 adds routes between the three castle clues and around the broken bridge in **The Shield of the Weak**. See the [quest navigation notes](docs/release-notes-0.2.124.md).

Version 0.2.123 improves routes to chests, Tablet Shards and the inn in **Sian**. Guidance on **Mt. Thunderclap** changes as you lower the rope ladders. See the [object and shard navigation changes](docs/release-notes-0.2.123.md).

Version 0.2.122 narrows chest, shard, save point and exit lists to the part of **Sanctissimus Shrine** you are exploring. See the [shrine navigation changes](docs/release-notes-0.2.122.md).

Version 0.2.121 adds **Merchant Ships** in flight and checks for reachable ladders and passages on the way to field objects and back to exits. See the [navigation changes](docs/release-notes-0.2.121.md).

Version 0.2.120 routes the Zoldaad Inn marker to the entrance, identifies the castle clues in **The Shield of the Weak**, and adds intermediate stops for missed Tablet Shards and Arcane Library chests. See the [navigation changes](docs/release-notes-0.2.120.md).

Version 0.2.119 adds guidance for **More Mog Tag** and **Even More Mog Tag**. Follow the beacon to a tagging spot, then press the interaction button when you hear “Tag now.” In Duggle, **Objects** distinguishes the chest behind the rock from the one by the shops. [0.2.119 beta notes](docs/release-notes-0.2.119.md)

Version 0.2.118 restores world map route checks and browsing order on foot and on a chocobo. Nearby exits and objects are easier to find. Airship navigation, quests, Regions and treasure guidance are unchanged. [0.2.118 beta notes](docs/release-notes-0.2.118.md)

Version 0.2.117 adds an optional guide to the Enterprise’s 13 radar treasures, directions to the Ifrit rumor in Zoldaad and its revealed volcano, and all 12 active Chamber of Arms pedestals under Objects. Thanks to TheBlindOni for the contributions to quest giver lists, manual direction fallback, walking routes, flight navigation and optional DualSense feedback. [Navigation controls](docs/controls.md)

Version 0.2.116 adds Tablet Shards and world map Regions to the navigation list. It improves Dragon’s Maw, announces battle speed changes, shortens Vision narration and adds descriptions for Limit Bursts and story scenes in Chapters 3 through 8. [0.2.116 beta notes](docs/release-notes-0.2.116.md)

Version 0.2.115 adds a chase to Mog Tag. The beacon and auto-walk follow your chosen moogle. Press the interaction button when you hear "Tag now". If you miss, guidance resumes. A catch ends the chase. [0.2.115 beta notes](docs/release-notes-0.2.115.md)

Version 0.2.114 adds Linux speech under Steam Proton. See the [Linux setup instructions](docs/linux.md) or the [0.2.114 beta notes](docs/release-notes-0.2.114.md).

Version 0.2.113 improves the route to the broken sword and the return through the Nameless Ruins in Iron Splitter. Story guides you from the Veritas camp through Fina’s Psyche to the Battlefield. You can also follow the stairs to the weapon shop aboard the airship. [0.2.113 beta notes](docs/release-notes-0.2.113.md)

Version 0.2.112 adds the moving moogles in Mog Tag to People and Side Quests. It also fixes the second visit to Fina’s Psyche and routes for four character quests, including the way back to the library save point. [0.2.112 beta notes](docs/release-notes-0.2.112.md)

Version 0.2.111 keeps Destinations available in flight when the minimap is hidden. You can use the beacon to reach places the game marks as known or visited. [0.2.111 beta notes](docs/release-notes-0.2.111.md)

Version 0.2.110 restores navigation on the ice in the Village of Sunioo. It also fixes five places where the beacon could cut out on long paths and corrects directions near the lifts in Sanctissimus Shrine. [0.2.110 beta notes](docs/release-notes-0.2.110.md)

Version 0.2.108 adds spoken airship directions, distance and landing updates, plus two optional farming destinations under Landing Spots. It also fixes routes for Errand’s End and Victoria Revivified. [0.2.108 beta notes](docs/release-notes-0.2.108.md)

Version 0.2.107 improves guidance for Nichol’s Duty, Beyond the Blue, Mechabo Evolved and Iron Splitter. It also restores routes to Ayaka in Sian, adds clearer NPC names and reduces pauses while browsing Mobliz Shipyard. [0.2.107 beta notes](docs/release-notes-0.2.107.md)

Version 0.2.106 adds an optional Xbox controller vibration beacon, keeps tracked side quests available across detours, and fixes the last approach to El in Old Town and missing items in long Sell lists. [0.2.106 beta notes](docs/release-notes-0.2.106.md)

Version 0.2.103 reads gear effects before changed stats and restores guidance to Gronoa, through the Research Center Ruins and to both shrines. [0.2.103 beta notes](docs/release-notes-0.2.103.md)

Version 0.2.102 restores Story guidance from lower Mysidia to the Arcane Library, through Fina's psyche, and from town to the tower summit. [0.2.102 beta notes](docs/release-notes-0.2.102.md)

Version 0.2.101 reads equipment totals and changes together, announces gil and Vision rewards, and restores guidance for Beyond the Blue. [0.2.101 beta notes](docs/release-notes-0.2.101.md)

Version 0.2.100 guides you through the Arcane Library's lifts and stairs to all five Monster Tomes and into the Forbidden Text Wing. [0.2.100 beta notes](docs/release-notes-0.2.100.md)

Version 0.2.99 fixes the route past the Nameless Ruins guardians and helps the beacon and auto-walk recover at the upper ramp turn. [0.2.99 beta notes](docs/release-notes-0.2.99.md)

Version 0.2.98 reads the displayed subtitles during Vision finishers and adds a setting to repeat available Resonance and Limit Burst descriptions. [0.2.98 beta notes](docs/release-notes-0.2.98.md)

Version 0.2.97 fixes guidance to the sandworm hunting area in Mechabo Evolved. [0.2.97 beta notes](docs/release-notes-0.2.97.md)

Version 0.2.96 restores the mod after the Steam update to game version 1.0.2.0. [0.2.96 beta notes](docs/release-notes-0.2.96.md)

In 0.2.95, Side Quests guides you to the Phantom Train passengers and through the next-car passage in The Call from Beyond. [0.2.95 beta notes](docs/release-notes-0.2.95.md)

In 0.2.91, you can browse destinations, revealed map markers and tracked side quests while flying the Enterprise. Shop menus read prices in gil, owned counts and the selected quantity. [0.2.91 beta notes](docs/release-notes-0.2.91.md)

In 0.2.90, Story guides you through the Weapons Factory rotation puzzle. Equipment reads the equipped marker and the previewed stat changes, and auto-walk can cross the reported narrow ramp in Kolobos Ruins. [0.2.90 beta notes](docs/release-notes-0.2.90.md)

In 0.2.87, Story guides you back to the king’s doors from the burning castle’s treasure rooms. This beta also adds the Rebel Hideout tunnel ladder to Exits, repairs several routes near Mitra and Grandshelt, and adds two interactions in Rain’s house to Objects. [0.2.87 beta notes](docs/release-notes-0.2.87.md)

In 0.2.85, Water Shrine guidance can recover from detours near the basin stairs, floating crates, and lower lift. Story leads to the upper pedestal and the Water Crystal chamber. [0.2.85 beta notes](docs/release-notes-0.2.85.md)

In 0.2.84, Objects and Exits cover more of the Water Shrine and Cave of Waters. This beta adds descriptions for Esper summons, Vision finishers and three story scenes. Reset Battle Descriptions in Accessibility Options lets you hear recorded battle descriptions again on the loaded save. [0.2.84 beta notes](docs/release-notes-0.2.84.md)

In 0.2.83, Story guides you from the Dwarven Forge entrance to the lift, then to Borin after the ride. [0.2.83 beta notes](docs/release-notes-0.2.83.md)

In 0.2.82, Side Quests and the beacon keep the game's visible tracked pin when you return from battle. Moving through menus replaces the previous announcement, empty ability slots read their number and status, and reachable Vision Crystals appear in Objects. [0.2.82 beta notes](docs/release-notes-0.2.82.md)

In 0.2.80, navigation target browsing has shorter stalls near the rooftop save point in Mobliz Shipyard. Route checks resume between frames and reuse verified walking segments. [0.2.80 beta notes](docs/release-notes-0.2.80.md)

In 0.2.79, you can browse navigation targets and use the beacon with the Deluxe Magitek Armor chocobo appearance. World-map landmarks use named entrances, Story guides you from Felicitas to Kolobos Ruins and through the Wind Shrine, and the beacon's pace follows distance to the target. [0.2.79 beta notes](docs/release-notes-0.2.79.md)

In 0.2.75, opening Objects in Mobliz Shipyard causes shorter stalls, the manual beacon updates sooner around turns at running speed, and Village of Kol paths are easier to follow near the pond and buildings. [0.2.75 beta notes](docs/release-notes-0.2.75.md)

In 0.2.72, Story guides you through Rain’s house in Mitra and the room transitions in Grandshelt Castle. The world-map route to Sanctum of Light follows a walkable approach around the steep ground near the capital. [0.2.72 beta notes](docs/release-notes-0.2.72.md)

In 0.2.71, Story guides you through Mobliz Shipyard, Borin’s rescue, and the timed escape. Objects lists reachable pickups as you explore the Shipyard. The manual beacon resumes toward its selected destination when field control returns after a battle. [0.2.71 beta notes](docs/release-notes-0.2.71.md)

In 0.2.70, the route to Onion Knight's Sanctum of Light continues through Thunderclap's lower exit. The Esper map marker carries guidance through the high trail to Ramuh's encounter. [0.2.70 beta notes](docs/release-notes-0.2.70.md)

In 0.2.69, Story and Destinations take you to the Dwarven Forge from Mt. Thunderclap’s east exit. The Esper map marker leads to the high-trail entrance, and Objects finds chests and medal pickups from the trails that reach them. [0.2.69 beta notes](docs/release-notes-0.2.69.md)

In 0.2.68, Story guides you across Mt. Thunderclap, and Oblivion Palace has routes through the reward doors and back to the world map. Map Markers and Side Quests appear when the game shows a supported marker. [0.2.68 beta notes](docs/release-notes-0.2.68.md)

In 0.2.65, People and Exits can find reachable targets around buildings while you are still at a town entrance. Felicitas’s inn and shop doors also appear right after you return to the street. [0.2.65 beta notes](docs/release-notes-0.2.65.md)

In 0.2.64, town navigation improves routes through Grandport and Felicitas, adds reachable bulletin boards, streetcar stops and portals, and keeps target browsing responsive when NPCs move. [0.2.64 beta notes](docs/release-notes-0.2.64.md)

In 0.2.63, Story guides you through Siren’s Tower. Exits lists reachable lifts, and Objects gives you routes to reachable pickups, chests and the pot. See the [0.2.63 beta notes](docs/release-notes-0.2.63.md).

In 0.2.62, Story guides you through Kolobos Ruins and back to the route after a side-room detour. Auto-walk resumes after the bridge fight and after you climb the ladder. See the [0.2.62 beta notes](docs/release-notes-0.2.62.md).

In 0.2.61, Story guides you through the Village of Kol, and target browsing, F8 directions, the beacon and auto-walk work while riding a chocobo. The Mobliz Shipyard service elevator has a verified approach. See the [0.2.61 beta notes](docs/release-notes-0.2.61.md).

In 0.2.60, Story guides you up the west staircase at Grandshelt Castle, and auto-walk warns and pauses before the Antlion quicksand. See the [0.2.60 beta notes](docs/release-notes-0.2.60.md).

In 0.2.59, exit browsing refreshes when you return from a shop, treasure chests require a verified approach, and guidance recalculates after detours and when field controls return. See the [0.2.59 beta notes](docs/release-notes-0.2.59.md).

In 0.2.58, enemy targeting reads the visible stagger gauge and elemental affinities. While targeting an enemy, F9 reads the acting character and the focused enemy's details. See the [0.2.58 beta notes](docs/release-notes-0.2.58.md).

In 0.2.57, copied-save controller tests reached the Earth Shrine entrance from the merchant and from the far side of the approach, and reached the nearby save point. In-game logs verified French and Japanese caption delivery to NVDA. See the [0.2.57 beta notes](docs/release-notes-0.2.57.md) for release details.

If a route fails, report the area, Story objective, selected target and last announcement in [GitHub Issues](https://github.com/buu420/visions-of-grandshelt/issues). The mod log is at `ResonanceAccess/Reloaded-II/Mods/Resonance.Access/ResonanceAccess.log`.

## Source and credits

Created by buu420 with development assistance from Codex and Claude Teammate. See [build instructions](docs/BUILD.md), the [software license](LICENSE) and [third-party notices](docs/THIRD-PARTY.md).
