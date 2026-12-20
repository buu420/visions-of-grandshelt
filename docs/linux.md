# Linux with Steam Proton

Visions of Grandshelt uses the Windows version of FINAL FANTASY RESONANCE. Start Orca on your Linux desktop and use **Proton 11** in Steam. Close the game before you install or update the mod.

## Using Accessibility Mod Manager

In the Linux manager, refresh **Buu’s Mods**, select **Visions of Grandshelt** for **FINAL FANTASY RESONANCE** and choose the beta. The manager prepares the Windows package for Proton, adds the speech bridges, handles the Windows .NET runtime and sets the Steam launch option. Launch the game through Steam. Leave the manual launch script out of this setup.

## Installing by hand

1. Open the game’s local files in Steam. Back up any existing loader at `FFRS/Binaries/Win64/dwmapi.dll`.
2. Extract the **Windows ZIP** beside `FFRS.exe`. It includes all three Linux speech bridges.
3. Install the [Windows x64 .NET 9 Desktop Runtime](https://dotnet.microsoft.com/en-us/download/dotnet/9.0) inside the game’s Proton prefix for Steam app 3259780.
4. In the game's properties in Steam, enter the launch option below. Replace the example path with the full path to your game folder. Keep the quotes and `%command%`.

```sh
sh "/path/to/FINAL FANTASY RESONANCE/ResonanceAccess/linux/resonance-access-proton.sh" %command%
```

## If you hear nothing

Check `ResonanceAccess/Reloaded-II/Mods/Resonance.Access/ResonanceAccess.log` after launching. If the log has no new startup line, check the launch option and the Windows runtime in the game’s prefix.

Look for `Wine detected` and then `Prism ready`. The reader tries Orca, Speech Dispatcher and Spiel in that order. It retries once per second when no bridge is available. If the log says `no available speech backend`, check that Orca is running on your desktop. The Steam container may lack the shared libraries required by Speech Dispatcher or Spiel.

If you need help, include your Proton version, screen reader, installation method and the log from that session. The last session is kept as `ResonanceAccess.previous.log`.

## Release checks

Every release uses [the package verification command](BUILD.md#required-release-checks-for-windows-and-proton). Test the manual launch option with a path containing spaces and with existing Wine settings. Confirm that the command passes through unchanged when the reader is absent. Test the manager’s automatic conversion on Linux and check its loader override, runtime and bridges.

- The reader detects Wine through `wine_get_version` in `ntdll`. Under Wine it selects a Linux bridge explicitly. Windows uses Prism’s normal automatic selection. A silent Windows speech backend in Wine can otherwise accept text without reaching the Linux desktop.
- The manual ZIP puts each Prism placeholder DLL beside `prism.dll` and each matching Linux library in the mod’s `wine` folder. The launcher adds that folder to `WINEDLLPATH` and sets `dwmapi=n,b`.
- The Amethyst ZIP keeps the Windows target. The manager supplies the same three bridge pairs. Both archives omit the unused SpeechCore, SRAL, Tolk and UniversalSpeech compatibility DLLs. Amethyst rejects a mixed Prism and Tolk package.

## Test history

For 0.2.114, the speech tests passed on Windows and under Wine 11.0 on Ubuntu 24.04. The Windows worker selected NVDA. Under Wine 11 the same compiled speech worker sent a sentence through the official Prism 0.18.3 bridge to Speech Dispatcher’s silent test output. These checks did not include listening to the game in Steam. An older Wine 9.0 test stalled during simulated speech recovery with Wine’s built-in C++ runtime and passed with Microsoft’s runtime.

The [PR #9 contributor](https://github.com/buu420/visions-of-grandshelt/pull/9) reported a working Orca session in the game on Proton 11 with the pre-release build. Their test used Steam’s container and recorded 63 accepted lines with speech confirmed by the player. They also tested the manager 2.0.14 adapter with a repackaged 0.2.112 ZIP and ran 40 tests under Wine 11.23.

## Earlier issues reported with 0.2.88

- Proton Experimental (experimental-11.0-20261203b) crashed with a speech bridge active. The same tester could launch on Proton 11.0-3.
- The tester reported a crash with Linda answering as Orca on Proton Experimental. Linda’s automatic Wine helpers could also keep the prefix open after the game closed and interfere with the next launch.
