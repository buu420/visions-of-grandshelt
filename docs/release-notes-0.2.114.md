# Visions of Grandshelt 0.2.114 Beta

You can now use Visions of Grandshelt on Linux with Steam Proton. Thanks to [Lethal-Lawnmower](https://github.com/buu420/visions-of-grandshelt/pull/9) for the Linux support.

Under Proton, the reader tries Orca first, then Speech Dispatcher and Spiel. If none is available, it keeps trying. Windows keeps its usual screen reader selection. All the navigation fixes from 0.2.113 are included.

## Install or update

Close the game first. In [Accessibility Mod Manager](https://github.com/RealAmethyst/AccessibilityModManager), refresh [Buu’s Mods](https://github.com/buu420/buu-s-mods) and select **Visions of Grandshelt 0.2.114 Beta**. The Linux manager prepares the same package for Proton and sets the launch option.

For a manual install on either system, extract **Visions-of-Grandshelt-0.2.114-Windows.zip** beside `FFRS.exe`. Back up any other loader at `FFRS/Binaries/Win64/dwmapi.dll` first. You need the [Windows x64 .NET 9 Desktop Runtime](https://dotnet.microsoft.com/en-us/download/dotnet/9.0). On Linux, install it inside the game's Proton prefix.

**Manual Linux installs only** need this Steam launch option. Replace the path with your game folder. Keep the quotes and `%command%`.

```sh
sh "/path/to/FINAL FANTASY RESONANCE/ResonanceAccess/linux/resonance-access-proton.sh" %command%
```

Use **Proton 11** and start Orca before launching. A tester reported crashes with an earlier build on Proton Experimental. See the [Linux guide](https://github.com/buu420/visions-of-grandshelt/blob/v0.2.114/docs/linux.md) for troubleshooting.

Supported Steam builds are **27109489** (1.0.2.0) and **24250053** (1.0.1.0).

## What to test

Please check that you hear Continue at the title screen, your current objective after loading, and directions when you press F8. On Linux, please include your Proton version, screen reader and whether you used the manager or the manual ZIP.

If speech goes quiet, send the session’s `ResonanceAccess.log` from `ResonanceAccess/Reloaded-II/Mods/Resonance.Access`. The startup line for this beta says `0.2.114-dev`.
