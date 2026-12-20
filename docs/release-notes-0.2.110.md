# Visions of Grandshelt 0.2.110 Beta

## Village of Sunioo

You can now browse targets, ask for directions and use the beacon on the ice. The game used to report the ice as a travel mode the mod didn’t recognize, even when you were standing still.

- On the keyboard, choose a category with **Home** or **End** and a target with **Page Up** or **Page Down**. Press **F8** for directions, **Delete** for the beacon or **Right Shift+Delete** for auto-walk.
- On a controller, hold **RB/R1** and use **D-pad Left or Right** for categories and **Up or Down** for targets. While holding **RB/R1**, click the **left stick** for the beacon or the **right stick** for auto-walk. Release both controls to start walking.

Auto-walk waits for the initial slide to finish before steering. Move the stick or press a movement key to take over. The ice still lets you coast after you release the controls.

## Long paths and shrine lifts

The beacon and auto-walk could lose the route halfway along a straight path. This update fixes five reported gaps across the Wandering Lands, Forest Path and the approach to Mt. Reizan. It also corrects directions that could send you back the way you came near the lifts in Sanctissimus Shrine.

## Update

Close the game. In [Amethyst Accessibility Mod Manager](https://github.com/RealAmethyst/AccessibilityModManager), refresh [Buu’s Mods](https://github.com/buu420/buu-s-mods) and choose **Visions of Grandshelt 0.2.110 Beta**.

For a manual install, extract the **Windows ZIP** into the Steam game folder beside `FFRS.exe`. Back up any separate loader at `FFRS/Binaries/Win64/dwmapi.dll` before extracting. If you are updating manually from 0.2.52, follow the [0.2.54 recording cleanup instructions](https://github.com/buu420/visions-of-grandshelt/releases/tag/v0.2.54).

Supported Windows x64 Steam builds are **27109489** (1.0.2.0) and **24250053** (1.0.1.0). Install the [Microsoft .NET 9 Desktop Runtime for Windows x64](https://dotnet.microsoft.com/en-us/download/dotnet/9.0), start your screen reader and launch the game from Steam.

## What to test

I tested with copied saves on Steam build 27109489. Try starting guidance while standing on the ice, then crossing between ice and dry ground. If guidance cuts out, please send the area, the target you selected and what you heard. A log helps if you have one.
