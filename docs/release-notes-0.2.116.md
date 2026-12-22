# Visions of Grandshelt 0.2.116 Beta

**Find Tablet Shards in your current area, browse regions on the world map and hear more of the action during battles and story scenes.**

## Finding a Tablet Shard

1. Use **Home** or **End** to choose **Tablet Shards**. Press **Page Up** or **Page Down** to browse active shards in the loaded area. On a controller, hold **RB/R1** and use D-pad left or right for the category, then up or down for the shard.
2. Press **F8** to hear how to get there. If the way is blocked, listen for the direction, distance and height difference.
3. Start the beacon with **Delete** or **RB/R1 + left stick click**. When you hear **“Direction only,”** it points straight at the shard, even through a wall or across floors. The beacon follows the walking route again when one becomes available.
4. Use **Right Shift + Delete** or **RB/R1 + right stick click** for auto-walk when there is a walking route. Press the game's interaction button to pick up the shard.

The list covers all 99 shard locations as you explore. Collected and inactive shards stay off the list. In **Dragon’s Maw**, look under **People** for the monsters at the entrance ramp and upper passage. You start each fight yourself. Check the shard route again after each fight.

## World map and battle speed

- Choose **Regions** on foot or in flight to find an island by a landmark the game has already revealed. Press **F8** for directions and **F9** to repeat your current region. The reader announces region changes. You steer and land the airship.
- When **Y** on the controller or **Tab** on the keyboard changes battle speed, the reader announces the displayed setting from 1 to 3. With controller status open, **Y** still reads the Limit gauge.

## Audio descriptions

- Shorter narration for 17 Vision finishers leaves more room for character voices.
- There are new descriptions for 17 Limit Burst animations. To hear them again, open **System**, then **Accessibility Options**, and turn on **Repeat Resonance and Limit Burst Descriptions**.
- English adds 144 cues for selected story scenes in Chapters 3 through 8 and the credits. The seven other supported languages include the new battle lines, the Chapter 5 reprise and the credits through the screen reader. The other 131 new story cues are English only.

## Install or update

Close the game first. In [Accessibility Mod Manager](https://github.com/RealAmethyst/AccessibilityModManager), refresh [Buu’s Mods](https://github.com/buu420/buu-s-mods) and select **Visions of Grandshelt 0.2.116 Beta**. The Linux manager prepares the same package for Proton and sets the launch option.

For a manual install on either system, extract **Visions-of-Grandshelt-0.2.116-Windows.zip** beside `FFRS.exe`. Back up any other loader at `FFRS/Binaries/Win64/dwmapi.dll` first. You need the [Windows x64 .NET 9 Desktop Runtime](https://dotnet.microsoft.com/en-us/download/dotnet/9.0). On Linux, install it inside the game's Proton prefix.

**Manual Linux installs only** need this Steam launch option. Replace the path with your game folder. Keep the quotes and `%command%`.

```sh
sh "/path/to/FINAL FANTASY RESONANCE/ResonanceAccess/linux/resonance-access-proton.sh" %command%
```

Use **Proton 11** and start Orca before launching. A tester reported crashes with an earlier build on Proton Experimental. See the [Linux guide](https://github.com/buu420/visions-of-grandshelt/blob/v0.2.116/docs/linux.md) for troubleshooting.

Supported Steam builds are **27109489** (1.0.2.0) and **24250053** (1.0.1.0).

## What to test

Please try the route through Dragon’s Maw after both fights, region changes in flight and the timing of descriptions during your favorite attacks. Reports from physical controller and Proton users are especially helpful.

If a route fails or a line gets cut off, include the map or attack name, what you heard and the session's `ResonanceAccess.log` from `ResonanceAccess/Reloaded-II/Mods/Resonance.Access`. The startup line for this beta says `0.2.116-dev`.
