# Visions of Grandshelt 0.2.115 Beta

**Mog Tag now follows the same moogle until you catch it.** The audio and vibration beacons update as it moves, whether you steer or use auto-walk.

## How to chase a moogle

1. During Mog Tag, open **People** or track Mog Tag in the Journal and open **Side Quests**. Choose a numbered moogle with Page Up or Page Down.
2. Press **Delete** for the manual beacon or **Right Shift + Delete** for auto-walk. On a controller, hold **RB/R1** and click the **left stick** for the beacon or the **right stick** for auto-walk. Release both controls to start walking.
3. When you hear **"Tag now"**, press the game's interaction button. Auto-walk pauses while you can tag the moogle. If it gets away, the chase resumes automatically.
4. After a catch, guidance stops. Select another moogle to chase it. To cancel early, press the same keyboard shortcut again or use **RB + B** on Xbox or **R1 + Circle** on PlayStation.

Auto-walk waits for a safe approach if a moogle flies off a walkway. You still have three minutes to catch all three.

## Install or update

Close the game first. In [Accessibility Mod Manager](https://github.com/RealAmethyst/AccessibilityModManager), refresh [Buu’s Mods](https://github.com/buu420/buu-s-mods) and select **Visions of Grandshelt 0.2.115 Beta**. The Linux manager prepares the same package for Proton and sets the launch option.

For a manual install on either system, extract **Visions-of-Grandshelt-0.2.115-Windows.zip** beside `FFRS.exe`. Back up any other loader at `FFRS/Binaries/Win64/dwmapi.dll` first. You need the [Windows x64 .NET 9 Desktop Runtime](https://dotnet.microsoft.com/en-us/download/dotnet/9.0). On Linux, install it inside the game's Proton prefix.

**Manual Linux installs only** need this Steam launch option. Replace the path with your game folder. Keep the quotes and `%command%`.

```sh
sh "/path/to/FINAL FANTASY RESONANCE/ResonanceAccess/linux/resonance-access-proton.sh" %command%
```

Use **Proton 11** and start Orca before launching. A tester reported crashes with an earlier build on Proton Experimental. See the [Linux guide](https://github.com/buu420/visions-of-grandshelt/blob/v0.2.115/docs/linux.md) for troubleshooting.

Supported Steam builds are **27109489** (1.0.2.0) and **24250053** (1.0.1.0).

## What to test

Please try letting a moogle get away once, then catching it on the next pass. Does the beacon turn with it? Is the tag cue early enough? If you use vibration, please try the chase with a physical controller.

If guidance drops, send the moogle number, whether you used People or Side Quests, your beacon setting and the session's `ResonanceAccess.log` from `ResonanceAccess/Reloaded-II/Mods/Resonance.Access`. The startup line for this beta says `0.2.115-dev`.
