#!/bin/sh
# Steam launch option for FINAL FANTASY RESONANCE with Visions of Grandshelt under Proton:
#   sh "PATH/TO/resonance-access-proton.sh" %command%
# Not needed with the Accessibility Mod Manager, which sets the same things itself.
# - dwmapi=n,b makes Wine load the mod's loader (FFRS/Binaries/Win64/dwmapi.dll) instead of its own.
# - WINEDLLPATH lets Prism find its Linux bridges in the mod's "wine" folder, so speech reaches
#   Orca or Speech Dispatcher. Any existing WINEDLLPATH or override is kept.
# Without the mod installed, the game starts unchanged.
mod=
for arg do
  case $arg in */FFRS.exe) mod=$(dirname "$arg")/ResonanceAccess/Reloaded-II/Mods/Resonance.Access ;; esac
done
[ -n "$mod" ] && [ -f "$mod/ResonanceAccess.dll" ] || exec "$@"
export WINEDLLOVERRIDES="dwmapi=n,b${WINEDLLOVERRIDES:+;$WINEDLLOVERRIDES}"
export WINEDLLPATH="$mod/wine${WINEDLLPATH:+:$WINEDLLPATH}"
exec "$@"
