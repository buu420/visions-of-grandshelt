#!/usr/bin/env python3
"""Make a release package work for Linux players as well as Windows players.

  add-linux-support.py PACKAGE.zip PRISM_LINUX.zip OUT.zip
  add-linux-support.py --verify WINDOWS.zip AMETHYST.zip PRISM_LINUX.zip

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
import hashlib
import json
from pathlib import Path, PurePosixPath
import sys
import zipfile

PRISM_LINUX_SHA256 = "2b3050c89eaa4fb6c452377ec155ec7b71f444b424b547e04da238575d98a31c"  # v0.18.3 prism-linux-x64.zip
BRIDGES = ("prism_orca_bridge", "prism_speech_dispatcher_bridge", "prism_spiel_bridge")
COMPATIBILITY = {"speechcore.dll", "sral.dll", "tolk.dll", "universalspeech.dll"}
MOD = "ResonanceAccess/Reloaded-II/Mods/Resonance.Access"
PRISM_DLL_SHA256 = "7c7d09c8c7306e8e1a0c46d603ccb2a391c194c77843400c11b746e7dd56a467"
LAUNCHER = "ResonanceAccess/linux/resonance-access-proton.sh"
HERE = Path(__file__).resolve().parent


def require(condition, message):
    if not condition:
        raise ValueError(message)


def linux_files(prism_linux):
    with prism_linux.open("rb") as stream:
        require(hashlib.file_digest(stream, "sha256").hexdigest() == PRISM_LINUX_SHA256,
                "Expected Prism 0.18.3 prism-linux-x64.zip")
        with zipfile.ZipFile(stream) as prism:
            files = {}
            for name in BRIDGES:
                files[f"{MOD}/{name}.dll"] = prism.read(f"dynamic/release/wine/placeholders/{name}.dll")
                files[f"{MOD}/wine/{name}.dll.so"] = prism.read(f"dynamic/release/wine/{name}.dll.so")
    script = (HERE / Path(LAUNCHER).name).read_bytes()
    require(script.startswith(b"#!/bin/sh\n") and b"\r" not in script, "The Proton launcher requires LF line endings")
    files[LAUNCHER] = script
    return files


def entries(archive):
    seen = set()
    for item in archive.infolist():
        name = item.filename.removesuffix("/")
        path = PurePosixPath(name)
        require(name and not path.is_absolute() and path.as_posix() == name and ".." not in path.parts
                and "\\" not in name and ":" not in name, f"Unsafe member {name!r}")
        require(name.casefold() not in seen, f"Duplicate member {name}")
        seen.add(name.casefold())
        if not item.is_dir():
            yield name


def record(name, data):
    return {"path": name, "length": len(data), "sha256": hashlib.sha256(data).hexdigest().upper()}


def main(package, prism_linux, out):
    additions = linux_files(prism_linux)
    with zipfile.ZipFile(package) as source:
        names = list(entries(source))
        manager = f"files/{MOD}/prism.dll" in names
        prefix = "files/" if manager else ""
        require(f"{prefix}{MOD}/prism.dll" in names and "manifest.json" in names
                and (manager or "package-info.json" in names), "Expected a Visions of Grandshelt ZIP")
        # Only replace files in this mod. A second pass refreshes the bridges without duplicating them.
        replaced = {f"{prefix}{MOD}/{name}".casefold() for name in COMPATIBILITY}
        replaced.update((prefix + name).casefold() for name in additions)
        rows = []
        with zipfile.ZipFile(out, "x", zipfile.ZIP_DEFLATED) as target:
            for name in names:
                if name.casefold() in replaced or (not manager and name == "manifest.json"):
                    continue
                data = source.read(name)
                target.writestr(source.getinfo(name), data)
                if not manager and name != "package-info.json":
                    rows.append(record(name, data))
            if not manager:
                for name, data in additions.items():
                    entry = zipfile.ZipInfo(name)
                    entry.create_system = 3  # Unix mode even when packaging on Windows
                    entry.external_attr = (0o100755 if name == LAUNCHER else 0o100644) << 16
                    target.writestr(entry, data, zipfile.ZIP_DEFLATED)
                    rows.append(record(name, data))
                rows.sort(key=lambda row: row["path"].casefold())
                target.writestr("manifest.json", json.dumps(rows, indent=2, ensure_ascii=False) + "\n")
    print(f"Prepared {out}")


def verify(manual, manager, prism_linux):
    """Check the actual release pair before computing release checksums or uploading."""
    expected = linux_files(prism_linux)
    with zipfile.ZipFile(manual) as win, zipfile.ZipFile(manager) as amm:
        windows, amethyst = set(entries(win)), set(entries(amm))
        manifest = json.loads(amm.read("manifest.json"))
        info = json.loads(win.read("package-info.json"))
        config = json.loads(win.read(f"{MOD}/ModConfig.json"))
        require(manifest["gameId"] == "final-fantasy-resonance" and
                manifest.get("targetPlatform") in (None, "windows") and not manifest.get("protonLaunch") and
                info["version"] == config["ModVersion"] == manifest["modVersion"], "Release metadata mismatch")
        require("ResonanceAccess/docs/linux.md" in windows, "Missing Linux setup instructions")
        require(not any(PurePosixPath(name).name.casefold() in COMPATIBILITY for name in windows),
                "Unexpected Prism compatibility DLL")
        shared = windows - {"manifest.json", "package-info.json"} - expected.keys()
        require(amethyst == {"manifest.json"} | {"files/" + name for name in shared},
                "Amethyst must contain just the common payload and its own manifest")
        require(hashlib.sha256(win.read(f"{MOD}/prism.dll")).hexdigest() == PRISM_DLL_SHA256,
                "Unexpected Windows Prism DLL")
        require(win.getinfo(LAUNCHER).external_attr >> 16 & 0o111, "Launcher lost its executable bit")
        rows = []
        for name in sorted(shared | expected.keys()):
            data = win.read(name)
            if name in expected:
                require(data == expected[name], f"Invalid Linux file {name}")
            else:
                require(data == amm.read("files/" + name), f"Packages differ for {name}")
            rows.append(record(name, data))
        require(sorted(json.loads(win.read("manifest.json")), key=lambda row: row["path"]) == rows,
                "Manual ZIP manifest does not describe the final payload")
        print(f"Verified {info['version']}, {len(shared)} common files and {len(expected)} manual Proton files")


if __name__ == "__main__":
    try:
        if len(sys.argv) == 5 and sys.argv[1] == "--verify":
            verify(*map(Path, sys.argv[2:]))
        elif len(sys.argv) == 4:
            main(*map(Path, sys.argv[1:]))
        else:
            sys.exit(__doc__)
    except (ValueError, OSError, KeyError, zipfile.BadZipFile) as error:
        sys.exit(f"Linux packaging failed: {error}")
