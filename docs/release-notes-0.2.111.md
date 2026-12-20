# Visions of Grandshelt 0.2.111 Beta

## Airship Destinations

While flying the Enterprise, **Destinations** now stays next to **Story** even when you hide the minimap. With the minimap hidden, you can choose active entrances to places the game marks as known or visited. The list may be shorter than it is with the minimap showing.

If the game can’t confirm any destinations, the reader tells you. If you hide the minimap while using the beacon, guidance continues for a place the game can still confirm. Otherwise the beacon stops and the reader explains that the map no longer shows the marker.

## What to test

1. Take off and hide the minimap. From **Story**, press **End** or hold **RB/R1** and press **D-pad Right**. You should hear **Destinations**.
2. Pick a place you’ve visited with **Page Up** or **Page Down**, or hold **RB/R1** and press **D-pad Up or Down**.
3. Press **F8** to hear the direction, distance and whether you can land where you are. Start the beacon with **Delete** or **RB/R1 plus left-stick click**.
4. Show the minimap, then hide it again. Check that the beacon still guides you to the same place. You steer and land the ship yourself.

If the category disappears or guidance cuts out, please tell me your chapter, the destination, whether the minimap was visible and what you heard. Please include the session’s `ResonanceAccess.log` from `ResonanceAccess/Reloaded-II/Mods/Resonance.Access`. The startup line for this beta says `0.2.111-dev`.

## Update

Close the game. In [Amethyst Accessibility Mod Manager](https://github.com/RealAmethyst/AccessibilityModManager), refresh [Buu’s Mods](https://github.com/buu420/buu-s-mods) and choose **Visions of Grandshelt 0.2.111 Beta**.

For a manual install, extract the **Windows ZIP** into the Steam game folder beside `FFRS.exe`. Back up any separate loader at `FFRS/Binaries/Win64/dwmapi.dll` before extracting. If you are updating manually from 0.2.52, follow the [0.2.54 recording cleanup instructions](https://github.com/buu420/visions-of-grandshelt/releases/tag/v0.2.54).

Supported Windows x64 Steam builds are **27109489** (1.0.2.0) and **24250053** (1.0.1.0). Install the [Microsoft .NET 9 Desktop Runtime for Windows x64](https://dotnet.microsoft.com/en-us/download/dotnet/9.0), start your screen reader and launch the game from Steam.
