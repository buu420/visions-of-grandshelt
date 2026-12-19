# Linux support

Visions of Grandshelt is a Windows mod. Under Steam's Proton it needs three things: Wine has to load the mod's loader, the loader needs the Windows .NET 9 runtime, and speech has to reach a Linux screen reader. This page explains how each is handled and what has been tested.

## Speech

Prism 0.18.3 chooses the first backend that starts. Under Proton that is UIA or Wine's SAPI. Both accept text, and nobody hears it. Prism also has Linux bridges for Orca, Speech Dispatcher and Spiel: a small Windows placeholder DLL beside `prism.dll` and a Linux library (`.dll.so`) that Wine finds through `WINEDLLPATH`.

`src/Speech.cpp` checks whether it runs under Wine (`ntdll` exports `wine_get_version`). On Windows nothing changes: Prism chooses as before. Under Wine the mod asks only for the bridges, in Prism's own order: Orca, Speech Dispatcher, Spiel. If none is available it logs `ERROR Prism has no available speech backend; retrying` and keeps trying every second, as it does on Windows. It never settles for a mute backend. The log says `Wine detected: speech uses Prism's Linux bridges` at start.

Speech Dispatcher works only when the game runs outside Steam's container, because the container has no `libspeechd`. Orca talks over D-Bus and works inside it.

## Packages

`tools/linux/add-linux-support.py PACKAGE.zip prism-linux-x64.zip OUT.zip` makes a release package work on both systems:

- Prism's compatibility DLLs (SpeechCore, SRAL, tolk, UniversalSpeech) are left out. They let programs written for those libraries speak through Prism. `prism.dll` does not import them (checked with `llvm-objdump`; their names do not even occur in it), and the mod no longer preloads them. The Accessibility Mod Manager refuses to adapt a Windows package that has both Prism and Tolk ("This Windows package mixes Prism and Tolk speech files").
- The Windows ZIP also gets Prism's official bridges (`prism_*_bridge.dll` beside `prism.dll`, `.dll.so` in the mod's `wine` folder) and `ResonanceAccess/linux/resonance-access-proton.sh` for the Steam launch option. On Windows these files do nothing.
- The Amethyst ZIP only loses the compatibility DLLs. The Linux manager adds the same bridges itself.

## Mod manager

The Linux manager adapts a Windows release for Proton by itself. For the 0.2.112 Amethyst ZIP it found `dwmapi.dll` as the loader (`dwmapi=n,b`), the .NET 9 requirement from Reloaded's runtime configuration, and Prism 0.18.3, for which it supplies matching bridges. It stopped only at Tolk.

## Tested, 2026-12-19

| Check | Result |
|---|---|
| Build with clang-cl on Linux; all 40 tests under Wine 11.23 | pass |
| Speech test under Wine: a bridge is used, `acquire_best` never | pass; the same test checks the reverse on Windows (not run on Windows) |
| Manager 2.0.14 adapter, official 0.2.112 Amethyst ZIP | refused: Prism and Tolk |
| Same ZIP after `add-linux-support.py` | converted: `dwmapi=n,b`, bridges for Orca, Speech Dispatcher and Spiel, .NET 9.0.20 |
| In the game under Proton 11, inside Steam's container, test build from this branch | works: log `Wine detected`, `Prism ready: Orca`, 63 lines accepted in the first 3 minutes, no crash; the tester confirmed speech |

The manager check ran the manager's own adapter code from source (commit f8fcf28) against a copy of the game's program files, offline. It did not install anything.

## Known problems from earlier tests (2026-12-06, 0.2.88)

- Proton Experimental (experimental-11.0-20261203b) crashed the game seconds after start whenever a Prism bridge was active. Proton 11.0-3 did not.
- With the Orca bridge, the game crashed while the screen reader answering as Orca was Linda; that was also on Proton Experimental. Orca on Proton 11 was not retested then. On 2026-12-19 it worked (see the table above).
- Linda's automatic Wine helpers could keep the prefix running after the game closed, so the next launch hung.
