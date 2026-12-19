#!/usr/bin/env python3
"""Make a release package work for Linux players as well as Windows players.

  add-linux-support.py PACKAGE.zip PRISM_LINUX.zip OUT.zip

PACKAGE is the Windows ZIP or the Amethyst (mod manager) ZIP of a release. PRISM_LINUX is
Prism 0.18.3's official prism-linux-x64.zip. Both packages get two changes:

1. Prism's four compatibility DLLs (SpeechCore, SRAL, tolk, UniversalSpeech) are left out.
   They let programs written for those libraries speak through Prism; prism.dll itself never
   loads them, and the mod no longer does either. The Accessibility Mod Manager refuses
   to set up a Windows package for Proton when it contains both Prism and Tolk.
2. The Windows ZIP also gets Prism's official Linux bridges and the Steam launch script, so a
   hand install works under Proton. The Amethyst ZIP does not need them: the manager adds the
   same bridges and sets the launch option itself.
"""
import hashlib, pathlib, sys, zipfile

PRISM_LINUX_SHA256 = "2b3050c89eaa4fb6c452377ec155ec7b71f444b424b547e04da238575d98a31c"  # v0.18.3 prism-linux-x64.zip
BRIDGES = ("prism_orca_bridge", "prism_speech_dispatcher_bridge", "prism_spiel_bridge")
COMPATIBILITY = {"speechcore.dll", "sral.dll", "tolk.dll", "universalspeech.dll"}
MOD = "ResonanceAccess/Reloaded-II/Mods/Resonance.Access"
HERE = pathlib.Path(__file__).resolve().parent


def add(target, name, data, mode=0o644):
    entry = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
    entry.external_attr = (0o100000 | mode) << 16
    target.writestr(entry, data, zipfile.ZIP_DEFLATED)


def main(package, prism_linux, out):
    if hashlib.sha256(prism_linux.read_bytes()).hexdigest() != PRISM_LINUX_SHA256:
        sys.exit("PRISM_LINUX is not the official Prism 0.18.3 prism-linux-x64.zip.")
    with zipfile.ZipFile(package) as source:
        names = source.namelist()
        manager = any(name.startswith("files/") for name in names)  # the Amethyst package keeps its files under files/
        root = "files/" if manager else ""
        if f"{root}{MOD}/prism.dll" not in names:
            sys.exit("This is not a Visions of Grandshelt package with Prism.")
        dropped = 0
        with zipfile.ZipFile(out, "x", zipfile.ZIP_DEFLATED) as target:
            for entry in source.infolist():
                if entry.filename.rsplit("/", 1)[-1].lower() in COMPATIBILITY:
                    dropped += 1
                    continue
                target.writestr(entry, source.read(entry))
            added = 0
            if not manager:
                with zipfile.ZipFile(prism_linux) as prism:
                    for name in BRIDGES:
                        add(target, f"{MOD}/{name}.dll", prism.read(f"dynamic/release/wine/placeholders/{name}.dll"))
                        add(target, f"{MOD}/wine/{name}.dll.so", prism.read(f"dynamic/release/wine/{name}.dll.so"))
                        added += 2
                add(target, "ResonanceAccess/linux/resonance-access-proton.sh", (HERE / "resonance-access-proton.sh").read_bytes(), 0o755)
                added += 1
    print(f"{out}: left out {dropped} compatibility DLLs, added {added} Linux files")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*map(pathlib.Path, sys.argv[1:]))
