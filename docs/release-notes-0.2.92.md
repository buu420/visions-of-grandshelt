# Visions of Grandshelt 0.2.92 Beta

This beta supports FINAL FANTASY RESONANCE on Windows x64, Steam build 24250053.

- Ground checks reuse pointer validation while inspecting the same stretch of ground. Reader lookups also reuse type and property information. These changes reduce repeated work during navigation and screen reading.
- Auto-walk gives the ground inspection time to finish. If a slow turn check leaves the previous route expired, movement pauses while auto-walk finds a fresh route from where you are.
- The Weapons Factory walkway prompts now include translations for the centre and right pedestal instructions.
- Each launch starts a new `ResonanceAccess.log` and keeps the preceding session in `ResonanceAccess.previous.log`. The updated startup loader is included with the reader in both packages.
- Native and managed builds require explicit SDK paths. The reader log and DLL version now take their version from CMake.

## Update

Close the game. In Amethyst, refresh **Buu’s Mods** and select **Visions of Grandshelt 0.2.92 Beta**. [Amethyst Accessibility Mod Manager](https://github.com/RealAmethyst/AccessibilityModManager) · [Buu’s Mods catalog](https://github.com/buu420/buu-s-mods)

For a manual update, extract the full Windows ZIP into the Steam game folder. Back up an existing `FFRS/Binaries/Win64/dwmapi.dll` if you use a separate loader. Start your screen reader and launch from Steam. [Microsoft .NET 9 Desktop Runtime for Windows x64](https://dotnet.microsoft.com/en-us/download/dotnet/9.0)

If you are updating manually from 0.2.52, follow the instructions for cleaning up retired recordings. [0.2.54 upgrade notes](https://github.com/buu420/visions-of-grandshelt/releases/tag/v0.2.54)

## Beta testing

Try auto-walk on a slope or near a narrow turn where it previously stalled or stopped. If it still stops, share the starting location, selected target, and the log from that session. If you reopened the game after the issue, the preceding session is in `ResonanceAccess.previous.log`. The reader logs this beta as `0.2.92-dev`. [Report a problem](https://github.com/buu420/visions-of-grandshelt/issues)
