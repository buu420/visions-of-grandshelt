# Visions of Grandshelt controls

The game must have focus. The mod reads selected state and visible text. F5 reviews the current ready selection or dialogue and otherwise repeats the last capture, F9 reads the current Options value or captured visible screen text, and F10 reads help and availability status. The game's own movement, menu, dialogue and Confirm controls remain usable.

Item and skill tips and gear stats follow the highlighted entry when the game displays them. F5 rereads the selection and its tip. F9 also reads the displayed shortcut prompts with their current bindings. In Items and Recovery, the target readout includes the highlighted party member's displayed HP when available. In Quests, use Up and Down to select a quest. Use Page Up and Page Down or move the right stick vertically to scroll the summary and hear the passage in view. F5 rereads the current passage.

The Main Menu announces your gil, the selected entry and the Quick Heal shortcut. Press **Home** or **End** to choose a party member for review. **F1** reads their displayed status, **F2** reads HP and **F3** reads MP. These shortcuts are available when their keys are unassigned in the game.

During battle, speech names the acting character and reads the current target and selected command. Displayed damage and recovery results are read for each hit. Press **F4** or click the **right stick** to interrupt the announcements for the current attack. Navigating the battle menus also interrupts them. If unassigned in the game, **F11** reads the displayed timeline, including next-round entries when shown. When you target an enemy, F9 reads the actor and the focused enemy's visible details, including the stagger gauge, affinity icons and any HP revealed by Libra. Outside enemy targeting, F9 reviews the presented party and enemies.

On the victory screen, use **Up/Down** on the keyboard or **D-pad Up/Down** to review the displayed rows. **F5** repeats the current row. **F9** reads the page.

Moving through a menu prioritizes the current selection. If you move quickly through several rows, speech can skip rows you already passed. In Equipment & Abilities, the readout pairs the selected slot type with its equipped item or ability.

When you browse gear for a slot, the reader announces the item, its displayed effect, and only the character stats that change. “Physical Defense 358, plus 10” means the new total would be 358, up 10. **F5** reads the full comparison, including visible gear values and unchanged character totals. **F9** also reads the control hints. Turn on the game’s tips to hear item effects.

When you change battle speed with Y or Tab, the reader announces the setting shown by the game, from 1 to 3. While controller status is open, Y still reads the Limit gauge.

## Battle status

The review starts on the acting ally when their party row is visible. You can change the review selection independently of the combat cursor.

| Keyboard | Readout |
| --- | --- |
| Home and End | Previous or next displayed ally |
| H | HP |
| M | MP |
| L | Limit gauge |
| F2 | Buffs |
| F3 | Debuffs and harmful conditions |

Click the left stick to open controller status. D-pad Left and Right choose a displayed ally, Up reads HP and MP, Down reads buffs and debuffs, and Y reads the Limit gauge. Press B or click the left stick again to close. Review uses information presented by the battle HUD. F9 also reviews the currently displayed Libra details.

## Accessibility Options

Open the Main Menu and choose System, then choose Accessibility Options directly below Options. You can also find it on the separate System screen opened by the System Menu shortcut. Move up and down to choose a setting. Left and right adjust volume in ten-percent steps or turn a cue off and on. Confirm also toggles a switch. Back returns to the System menu.

Choose **Reset Battle Descriptions** and press Confirm twice to clear the current save's battle description history. The reset becomes available once the mod identifies the loaded or newly saved game.

Turn on **Repeat Resonance and Limit Burst Descriptions** to hear available descriptions for those moves every time their cinematics play. The switch is off by default and the mod remembers it across launches.

The screen reader reads the game's displayed subtitles during Vision Resonance movies. Set the game's text language to English for spoken English subtitles.

The beacon, wall tones, NPC sounds, and object sounds have independent volumes. Wall tones, NPC sounds, and object sounds also have separate switches. Settings apply immediately and are saved in `AudioSettings.ini` next to the mod DLL. Beacon volume controls sound only.

### Xbox controller vibration

Choose **Beacon output** and press left, right or Confirm to switch between **Audio** (the default), **Vibration** and **Both**. Set **Vibration strength** in ten-percent steps. It starts at 60 percent. Choose **Try directions**, use left and right to select a direction, then press Confirm to hear its name and feel one example. This works even in Audio mode and never starts a route.

Move the stick toward the grip that vibrates. The length and number of taps tell you whether to push up, sideways or down.

- One short tap on both grips means up. A short tap on one grip means up-left or up-right.
- One long pulse on the left or right grip means left or right.
- Two short taps on both grips mean down. Two on one grip mean down-left or down-right.

Patterns repeat faster as the remaining route gets shorter. In Both mode each sound starts with the first tap. Vibration works with beacon volume at zero. The game’s own rumble takes priority. Use one vibration-capable XInput controller or enable **PS5 fine haptics over USB** with a single wired DualSense or DualSense Edge. The reader uses the controller’s four-channel audio device when available and falls back to standard controller vibration when possible. When vibration is unavailable or set to zero, Both keeps the sound if available. If neither selected output is available, the reader speaks turns. Your saved choice stays in place.

**Feel each vibration** lets you practice eight cues. Use left or right to choose, then Confirm to feel the example. The samples cover a person, an object, a Tablet Shard, a chest, a save point, a wall, a possible airship landing and your battle turn. In play, switch on the cues you want in Accessibility Options. People and objects, walls, landing and battle turns have separate switches. They start off and use the same strength as the navigation beacon. Select **Both** or **Vibration** to receive them. In Audio mode only deliberate practice can vibrate. Setting strength to zero also silences practice.

## Dialogue, tutorials, and field controls

Automatic dialogue speech follows the game's Text Language setting. With English text, lines with verified native voice playback stay quiet and unvoiced or unverified lines read automatically. With any other supported text language, displayed subtitles read even when the game voices the line. F5 reviews the current ready selection or dialogue and falls back to the last capture. F9 reviews the screen. Opening English recordings describe the eight colored crystals.

Some sequence-audio-only and battle-sequence captions can still be read twice. Unknown, pre-reflect or inactive native voice state preserves readable text when no successful voice result was captured for that line. A proven voiced line stays quiet across a recorded-description delay. This update does not claim complete voiced-caption detection.

Tutorial speech includes the current page and the game's displayed page/close hints with current bindings. Closing is available on the final page once its animation finishes. In the checked keyboard setup, Q/E changes pages and C, Backspace or Escape closes the final page; Enter advances earlier pages and does not close the final page. The mod never presses these controls. Field HUD hints such as Mini-Map/System Menu stay available through F9 without blocking navigation as a synthetic menu.

| Field key | Action |
| --- | --- |
| Home | Previous category, wrapping at the beginning |
| End | Next category, wrapping at the end |
| Page Up | Previous target in the current category |
| Page Down | Next target in the current category |
| Delete | Toggle manual guidance to the selected target |
| Right Shift + Delete | Toggle automatic walking to the selected target |
| F6 / F7 | Previous / next target aliases |
| F8 | Read a route once |

Hold **RB/R1** during ordinary field play for the familiar controller layout:

| While holding RB/R1 | Action |
| --- | --- |
| D-pad left / right | Previous / next category |
| D-pad up / down | Previous / next target |
| Left stick click (L3) | Start manual guidance |
| Right stick click (R3) | Start automatic walking |
| B / Circle | Stop navigation |
| Y / Triangle | Read controller help and availability |

RB's direct Quests shortcut is reserved while field navigation is available. Open Quests from the Main Menu. LT keeps its native Track Quest and other actions, including while the replacement modifier is held. Pressing LT takes priority over controller navigation. Menus, battle and unsupported traversal keep native controller behavior. Release a held field RB press before using RB in a menu.

Release RB and the right-stick click to begin automatic walking. The mod waits for both controls to be up, even when you release one before the other. Release any held movement controls before starting. Use a movement control or RB+B to stop the walk. Captured closing controls remain withheld until released. Returning to the field, restoring focus, reconnecting or changing bindings never starts navigation from a held chord. One active XInput controller is supported. F10 explains controller availability.

In the **Village of Sunioo**, you can browse targets, ask for directions and follow the beacon on the ice. Auto-walk waits through the initial slide before steering. Use a movement control to take over. You may glide a little farther before you stop.

Categories include All, People, Objects, Exits/doors/ladders, Save points, Story, Destinations, Tablet Shards and Regions. The available categories depend on your location. On the world map, on foot or riding a chocobo, the reader checks walking routes before listing ordinary targets. More reachable places may appear as those checks finish. Active Tablet Shards can remain listed across a barrier. Listen for the next stop. Interaction prompts come first, then other targets by distance. Some active targets stay in the list across floors. When you hear **Next stop**, follow the directions to the named crossing. Offscreen moving actors update their positions live. Visible inn and shop icons distinguish those attendants. Each selection is remembered for its category and area, and navigation checks the target again when you start.

**Map Markers** appears when the game shows supported minimap icons, such as the Vision shop.

**Quest givers** lists offers associated with displayed characters. Choose the quest and person, then use F8, the beacon or auto-walk. Starting an offer still takes a conversation. **Side Quests** keeps the Journal objective and nearby offers.

When you select an **Object** or **Tablet Shard**, the beacon and auto-walk check for a walking route to the interaction or the next crossing. If you hear “Waiting for a walking route,” your request stays active for a few seconds. You can cancel with the same command. If the check fails, guidance stops and tells you why. Try again after moving past an obstacle, opening a door or changing floors.

Other targets can still give a straight-line bearing when no walking route is available. If you hear “Direction only,” you control movement. Start auto-walk again once a path is available.

Choose **Tablet Shards** with Home or End, or RB and D-pad Left or Right. Page Up and Page Down, or RB and D-pad Up and Down, cycle through active shards in the loaded area. When you hear **Next stop**, the bearing and distance refer to that stop. Press F8 to hear the route. If you reach a door, ladder, lift or other crossing, use the game controls to continue. Request guidance again on the other side. If the list changed, select the shard again first. Use Delete or RB and left-stick click for the beacon. Pick up the shard with the game's interaction button.

In **Sian**, open the inn door yourself and restart guidance to walk through it. On **Mt. Thunderclap**, a shard can be on a ledge above you. Listen for the next stop. Hold the announced direction to climb an available ladder. If the rope is tied above you, follow the route to a save point and use Teleport to check the entrance shortcut. If the shortcut is closed, enter from the high trail and lower the rope from above.

For a chest or another visible object on a different level, listen for **Next stop**. Use the ladder, passage or elevator yourself, then request guidance again. After collecting an item, choose an exit under **Exits, doors and ladders** or a save point under **Save points**. On Mt. Reizan, the lower chest is down a ladder. The Resonance Stone chest is on the upper path.

In **Dragon’s Maw**, select a chest, shard or exit. If a monster blocks the trail, follow guidance to the named monster and start the fight yourself. Select your target again after the battle. Both monsters also appear in **People** while active.

In **Forest Path**, guidance to a target in the other section leads to **Passage within Forest Path** first. Select your target again after crossing.

In the Wind Shrine, call the first elevator down when prompted.

**Side Quests** keeps the objective marked **Tracked** in the game's Journal available when you leave the area or lose sight of its marker. Use the category and target controls to review the objective. Press F8 for directions, Delete for the beacon, or Right Shift+Delete for auto-walk. When the game identifies a reachable destination, guidance leads you to the next exit. Use the game's interaction button if prompted. Guidance checks the objective again after you cross and picks up the local marker when available.

You can keep the minimap hidden. When the Journal identifies a specific person or object and the game marks it for the current step, **Side Quests** can still guide you to it. **People** uses a character's name or role when the mod can identify them. For example, look for Fishermen in Olderion and Verun at the Dwarven Forge.

For **Iron Splitter**, keep the quest tracked and follow **Side Quests** down to the broken sword in Gronoa. On the return trip through the Nameless Ruins, choose **Save points** to reach the save point by the ramp. Switch back to **Side Quests** to continue to the sword’s owner.

While walking aboard the Chapter 6 airship, select **Weapon shop** in **Map Markers** or **Weapon shop attendant** in **People** to follow the stairs to the counter.

During **Mog Tag**, **More Mog Tag** or **Even More Mog Tag**, open **People**, or track the quest in the Journal and open **Side Quests**. Choose a numbered moogle with Page Up or Page Down. Press Delete for the manual beacon or Right Shift+Delete for auto-walk. F8 describes the route. Both modes use your audio and vibration settings.

In the first round, guidance follows the moving moogle. In the two faster rounds, **Tagging spot** leads to a place where that moogle passes. Stay there when you hear **Wait here for the tag prompt**. If you hear **Portal to upper Mysidia** or **Portal to lower Mysidia**, follow the route, use the portal yourself, then select the moogle again and restart guidance.

To use the portal just once, try these orders from the starting point.

- **More Mog Tag** — Catch Moogle 1 downstairs, then use the portal for Moogle 2 and continue to Moogle 3.
- **Even More Mog Tag** — Catch Moogle 3 downstairs, then use the portal for Moogle 1 and continue to Moogle 2.

When you hear **Tag now**, press the game's interaction button. Auto-walk pauses while the prompt is available. If you miss it, guidance stays with that moogle and announces the next opportunity. A catch ends the chase. Choose another moogle to start again, or press the same navigation shortcut to cancel. The game's timer keeps running.

In **Sanctissimus Shrine**, **Objects**, **Tablet Shards**, **Exits, doors and ladders** and **Save points** follow your current room and landing. After a door, ladder or elevator, browse again to hear what is available on this side. Use **Story** to find the next trial.

In **Duggle**, **Objects** distinguishes the chest by the shops from the one behind the rock. The Tablet Shard is also available under **Tablet Shards**.

In the **Arcane Library**, **Objects** names the section for each closed chest and **Tablet Shards** separates the entrance desks from the Forbidden Text Wing balcony. For a different floor, follow the named ramp or platform. After each landing, press F8, Delete or Right Shift + Delete again for the next section. Inside the Forbidden Text Wing, climb the ladder to the balcony to reach the chest and shard.

In the **Forbidden Text Wing** of the Arcane Library, select **Save points**. From the upper ledge, follow the directions to the ladder and climb down. Ask for directions again at the bottom to reach the save point. Use the game's teleport option to return to the entrance.

Guidance can take a detour if the direct approach to an exit is blocked. For a hunt marked as an area, it can lead to a walkable spot inside the area. If the route is blocked or the game gives no precise destination, you can still review the objective. After taking a different exit, request guidance again from your new location. To track a different quest, select it in the Journal.

The navigator lists targets with an interaction available first, including ground pickups. You can browse while other routes are checked quietly. Treasure chests appear when the game offers an interaction or the mod verifies a walking route to the interaction point.

Use Exits to travel between rooms, areas, and towns. Choose a named entrance or exit, start guidance or auto-walk, and follow the game's interaction prompt if the door or gate requires it. The category carries into the new area so you can choose the next exit. If there is only one reachable exit, you can start guidance or auto-walk directly.

On Mt. Thunderclap, Story follows the far-side passage from the main trail. On the upper trails, it points to the rope or the climbable end of the ladder as the game enables it. In Oblivion Palace, browse People to find the palace resident. Use Exits for open reward passages and Objects for reachable chests in the chamber you enter.

Use **Destinations** to pick a town or area once. Select it with Page Up/Down or RB and D-pad Up/Down. Start the beacon with Delete or RB and the left-stick click. Start automatic walking with Shift+Delete or RB and the right-stick click. The selected mode continues after you enter the expected room or area. Automatic walking also resumes after a battle when field controls return. Press the game's Interact button when a door or gate asks for it. RB+B stops the trip.

In **Fina’s Psyche**, use **Story** to choose a marked Veritas, then follow the objectives to Umbra’s tent and back to the gate. If the Journal says **Multiple Regions** for the Battlefield, press F8 in Story for the next local passage. After the crossing, follow Story to the save point and onward.

Story reads the current main objective and the game's available quest destinations. In the opening Battlefield, active continuations appear as Story events. Select the exit to the next Battlefield section when that is the active step. Control-relative direction and straight-line distance distinguish the available points before you request a route.

Use Page Up/Down or RB and D-pad Up/Down to choose a Story target. Start auto-walk with Shift+Delete or RB and the right-stick click. After the expected exit or a battle, auto-walk picks up when field control returns and Story can verify the next walking target. Press Interact at doors, gates, and controls when prompted. If several new routes are available, choose the next target and start again. RB+B or moving takes over from auto-walk.

In the Village of Kol, Story guides you to the inn door, the innkeeper, and the Chocobo Stablehand as the objective advances. While riding a chocobo on the world map, use the field controls for target browsing, F8 directions, the beacon, and auto-walk. The beacon recalculates from where you steer the chocobo, and manual movement cancels auto-walk.

While flying the Enterprise, use Home and End or RB with D-pad Left and Right to browse Story, Destinations, Map Markers, Side Quests, Landing Spots, Regions, Treasures, Merchant Ships, Quest givers, Farming spots and Espers. Choose a target with Page Up or Page Down, or RB with D-pad Up and Down. You can review a tracked objective even when it has no visible flight target.

**Farming spots** remembers world-map encounters in the current save session. An entry gives the enemy’s name and guides you back to where you encountered it. Encounters can vary. Check landing availability before descending. Loading a different save or returning to the title clears these entries. **Espers** groups revealed Esper markers. Both lists appear only when they have entries. Landing leaves the choice of a walking target to you.

**Destinations** stays next to Story in flight. If you hide the minimap, the list can still guide you to active entrances for places the world map marks as known or visited. If no destination can be verified, the reader says so. This does not change where you can land or use Fast Travel.

Press F8 for the steering direction, horizontal distance and current landing status. Up means push the stick up. F9 also reports whether the game currently allows landing under the ship. Delete or RB with a left-stick click starts the beacon. Listen for updates as your heading changes, as you get closer and when landing becomes possible near the target. Steer and land with the game's controls.

On the world map, **Regions** groups the places already revealed by the game. Choose a region and listen for the landmark used as its destination. On foot or in the air, use F8 to check the route or heading. The reader names the region when you enter it. F9 repeats the current region when the game identifies one. You still steer and land the airship yourself.

**Landing Spots** is an optional guide to two clearings. Choose Dirnado for Cactuars and MRP, or the snowy island in Mysidia for EXP. Encounters vary. Check the landing cue before trying to land.

**Treasures** appears in flight after you unlock the treasure radar. It guides you to the current search area, one of 13. An offshore location names the coast to aim for. Press F8 for a heading or Delete for a beacon. When you hear “In the search area,” slow down and use the game’s radar while airborne. Follow the radar clues if you drift past the spot. F5 repeats the current clue while it’s on screen. After collecting a treasure, press F9 for the next search or an upgrade reminder. Story still handles the initial crater signal.

**Merchant Ships** appears in flight when the game shows a trader. Choose a ship and press Delete or RB with a left-stick click. The beacon follows that ship as it sails. Press F8 to check the heading and distance. Fly to the ship and use the game’s interaction control to hear the offer. The list keeps ships in the same order as they move.

For **The Shield of the Weak**, track the quest in the Journal and open **Side Quests**. In Grandshelt, follow the castle exit. Inside, cycle through the soldier in the lower hall, the soldier in the upstairs guardroom and the clue upstairs as they become available. Let the automatic doors open. If you are walking manually, step through the doorway when prompted. Talk or examine with the game controls. After each clue, choose the next one from your current room.

In **Kolobos Ruins**, restart quest guidance after each passage. If the bridge is repaired, follow the narrow plank. If it is still down, check the entrance save point. Choose **Teleport** if available. From the lower hall, follow the passage to the far side of the bridge and select the quest again to reach the robed figure.

To find the **Ifrit rumor**, choose **Inn entrance** under **Map Markers** or **Exits, doors and ladders** in Zoldaad, then choose **Male Researcher. Ifrit rumor** under **People** inside. Speak to him yourself. Once the game marks the volcano, choose **Map Markers** in flight. Follow the beacon and use the game’s interaction control above the volcano. You can keep the minimap hidden.

In the **Chamber of Arms**, choose **Objects** to browse the active pedestals by equipment type. Press F8 for directions, Delete for a beacon or Right Shift+Delete for auto-walk. Inspect the pedestal with the game’s interaction control.

For **Errand’s End**, select Side Quests in Waterfall Way. Follow the passage behind the waterfall, climb the ladder with the game's controls and start guidance again on the upper path. For **Victoria Revivified**, listen for the destination to choose at the Mysidia warp. When the quest sends you to the island, select Side Quests in flight to find a clearing. Once on foot, start Side Quests guidance again to reach the lizards.

For the trip from Dirnado to Gronoa, select **Story** aboard the Enterprise and follow the route to the helm. In flight, start the Story beacon and steer toward Gronoa until the scene starts. You can leave the shrine destinations for later.

In Gaberada, choose the shop or inn under **Map Markers**. Open the door with the game’s interaction control. At the Research Center Ruins, take the portal after collecting the Level 3 card. Follow Story to the rolled ladder and lower it. At the top, hold Down to climb down. After reaching the floor, release the movement control and follow Story back to the hall.

For the later trip to Pharm, follow the deck door and the helm route. Select Story in flight and start the beacon for the tornado over Pharm. Story offers the entrance to Sian when field control returns after the encounter.

After Umbra, follow Story to the helm again. Once the Enterprise is airborne, press Delete or hold RB and click the left stick. Steer toward the Crystal Tower with the beacon. In the tower, Story announces the next passage or interaction as the game opens it. Use Exits to find the side chamber, the Middle Reach and Upper Reach landings, and the summit rest stop.

In Mitra, select Story after equipping a Vision to follow the route to Lasswell when his scene is available. After that conversation, Story guides you toward the next door or town exit for the Grandshelt Castle objective. The Exits category names Mitra's doors and the two world-map gates. Objects lists the mailbox by the inn while the game offers an unclaimed delivery.

During the Mobliz Shipyard escape, select Story to follow the return elevator, stairs and passages as the game opens them. The reader speaks the painted numbers as you pass them. At the elevator puzzle, use the Story target list for the memo and the numbered levers. F9 reviews the visible countdown and nearby floor marking. In the Wind Shrine, Story tells you when to call a lift and when it is ready to board. Use the game's interaction control at each stop. Start the beacon or auto-walk again when Story announces the next leg.

Story stays selected as an active objective carries into a new area. In Olderion it identifies the locals and the Warden of the Waters. In the Cave of Waters, interact with the pedestal and wait for Story to announce that you can board the boat.

On a Story raft crossing in the Cave of Waters or the Water Shrine, press Delete or hold RB and click the left stick to start the beacon. Steer with the game's movement controls. F8 reads the route and F9 repeats the current Story instruction. When the beacon announces the landing, use the game's interaction control to disembark. Start guidance again after the next crossing or passage loads.

At a ladder in Waterfall Way or the Water Shrine, follow the movement cue and start the next Story route after reaching the landing. In the Shrine crate room, use Story to reach the push side of the loose crate. Push it with the game's movement controls, then return to the pedestal when Story says the row is aligned. With Story selected, F9 includes its current instruction in screen review.

Use Right Shift with Delete. Left Shift is the game's Dash binding. Either Shift works only when the binding checks permit it; Dash is not remapped. Other modifiers, native binding conflicts and unreadable control state can make automatic walking unavailable. In a recognized field, Home/End, Page Up/Down and Delete explain unavailable field controls. They add no navigation messages in menus, maps, text entry or key assignment screens. F6/F7/F8 remain explicit commands that can explain unavailability; F6/F7 also remain separate aliases when a Page binding conflicts.

Walking is continuous on a 3D surface. F8 speaks the native horizontal walking-control directions and the game's world distances, for example “left 2 metres, then up 4 metres.” Up means pushing the up control. F8 describes route elevation separately. The native control heading can come from control rotation, the view target or the character camera. Guidance requires a fresh, complete route.

By default, manual guidance and auto-walk play a two-note HRTF beacon. Use stereo headphones to hear which way to move for the next turn. The beacon plays at a lower pitch when the turn is behind you, including behind and to either side. The pulse interval follows the remaining route distance. Manual guidance updates the cue sooner after a sharp change in direction. When you start the beacon on a long detour, speech gives the walking distance. If you leave the route during manual guidance, the mod recalculates from your current position. Arrival and route problems are spoken. F8 speaks directions at any time while a route is available. If a leg has no horizontal direction, guidance uses speech.

During field play, nearby NPCs and interactable objects repeat their distinct positional sounds from Echos of Gaia. Each sound follows its target relative to your movement controls and repeats faster as you get closer. You can hear multiple nearby targets with route guidance off. Selecting an entity reads its name, visible role or object type, along with its direction and straight-line distance when available.

Nearby solid walls produce continuous tones while you are on foot or riding a chocobo, even when you stand still. Each movement direction has its own pitch, and each sound comes from the direction of the wall. The tones get louder as you approach and fade as you move away. Use stereo headphones to hear where the sounds come from.

A second collision check distinguishes a doorway edge from a wall across the opening. The forward tone clears at an open entrance. Nearby walls and door frames can still sound to either side.

Delete turns manual guidance on or off. Shift+Delete turns automatic walking on or off. Selecting another target or category stops the current mode and requires starting again. Arrival stops the beacon and announces the target. Use the game's interaction or Confirm button at the destination.

Exit and event-trigger routes use the game's walking surface at the edge of the activation area. The mod checks that the player's capsule can reach the trigger there. The game handles the activation when you enter it.

When leaving Grandshelt Castle, Story offers the door or passage for the current leg. If the route ends at the hall door, walk through it with the game's controls, then start the next route. The save point and other targets with a complete route from the hall can also use this doorway as their first leg.

Automatic walking uses the game's normal movement animation and footsteps. Release RB and right-stick click to start moving. Use the game's Dash control with RB released to change pace according to your Dash setting. The mod slows for turns, limited clearance, and arrival.

Automatic walking yields to left-stick movement or movement through the game's current bindings, including the D-pad when it is bound to movement. You can also stop it with Shift+Delete or RB+B. You can use Interact, the camera stick, and other field buttons while walking. Field guidance and auto-walk pause when a menu or scene takes field control. When control returns, they check a fresh route from your current position to the selected target. Reaching the arrival point of a selected exit completes that route. Focus loss, missing speech, and a change of world or controlled character end field guidance. An active Destinations trip can resume at an expected exit or when field control returns from a battle.

Automatic walking has no fixed total-distance cutoff. It retains the full native route and checks a forward portion of ordinary ground, renewing that check as you progress. The checked portion is tied to that exact route; its end is never treated as arrival. Walking speed, current velocity, braking and nearby route geometry determine how much must be checked. Walkable slopes use the current character and selected mesh limits. Terrain breaks omitted by the native path's straight segments receive a surface-following check; horizontal progress and conservative stopping distances keep that check tied to the actual ground ahead. Steps, drops, steep or unreadable ground, ladders, jumps and special traversal may require manual movement when approached. A distant special section does not prevent starting on the currently supported ground. A visible ladder can be listed without being automatically traversable. Use the game's controls for unsupported movement.

On startup and after returning focus, release any held mod keys, then press a fresh command. A held key is synchronized without treating it as a new press. Returning focus or continuing to hold Shift+Delete never activates automatic walking.

Recorded descriptions play automatically only for reviewed cues in the package. Timed scenes follow playback; scenes that wait for the player follow captured scene events. Waiting for Confirm does not create an estimated scene clock. The game's voice/dialogue readiness gates the start of a description. Actual pause or loss of focus pauses audio; choices and menus cancel descriptions and read normally. Deferred dialogue waits for the current recording to finish. F10 reports availability. No description command advances dialogue or selects New Game.

The English description pack has 282 recordings in the newer engaged, conversational Echos delivery, with 188 timed cues and 94 scripted-scene cues. It includes selected cutscenes across Chapters 3–8 alongside the prologue and first two chapters. Selected Options speech, NVDA output, and the navigation beacon have been user-confirmed.
