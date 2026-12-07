"""Verify game signatures, loadable packages and SDK imports against supplied APKs."""

import argparse
import hashlib
import io
import json
import zipfile
from pathlib import Path

from elftools.elf.elffile import ELFFile


def require(condition, message):
    if not condition:
        raise ValueError(message)


def verify(game_apk, launcher_apk, dist):
    prefix = "lib/arm64-v8a/"
    with zipfile.ZipFile(game_apk) as game:
        data = game.read(prefix + "libminecraftpe.so")
    digest = hashlib.sha256(data).hexdigest()
    require(
        digest == "86311ef13fac65cfaa71d04d9d0cccaf45ac9a838879d3e5c362515727666d6e",
        "Unexpected game ELF",
    )
    elf = ELFFile(io.BytesIO(data))
    anchors = ((0xb805d24, 24), (0xb805dac, 24), (0x10200d28, 40))
    segments = [
        s for s in elf.iter_segments() if s["p_type"] == "PT_LOAD" and s["p_flags"] & 1
    ]
    signatures = {}
    for va, size in anchors:
        offset = next(elf.address_offsets(va))
        target = data[offset : offset + size]
        count = sum(
            data.count(target, s["p_offset"], s["p_offset"] + s["p_filesz"])
            for s in segments
        )
        require(count == 1, f"Signature at {va:#x} matched {count} times")
        signatures[va] = target
        print(f"VA {va:#x}, file {offset:#x}, matches {count}, bytes {target.hex(' ')}")
    with zipfile.ZipFile(launcher_apk) as z:
        sdk = ELFFile(io.BytesIO(z.read(prefix + "libpreloader.so")))
    exports = {
        s.name
        for s in sdk.get_section_by_name(".dynsym").iter_symbols()
        if s["st_shndx"] != "SHN_UNDEF"
    }
    for name in ("ItemDelayFix", "NoCamReset"):
        with zipfile.ZipFile(dist / (name + ".levipack")) as pack:
            require(pack.testzip() is None, name + " ZIP CRC")
            manifest = json.loads(pack.read(name + "/manifest.json"))
            require(
                manifest["type"] == "preload-native"
                and manifest["minecraft_versions"] == ["1.26.60.4"],
                name + " manifest",
            )
            require(
                pack.read(name + "/config/settings.ini").strip() == b"enabled=1",
                name + " config",
            )
            image = pack.read(name + "/" + manifest["entry"])
        elf = ELFFile(io.BytesIO(image))
        require(
            elf["e_machine"] == "EM_AARCH64" and elf["e_type"] == "ET_DYN",
            name + " ABI",
        )
        dependencies = {
            tag.needed
            for tag in elf.get_section_by_name(".dynamic").iter_tags("DT_NEEDED")
        }
        require("libpreloader.so" in dependencies, name + " Preloader dependency")
        for va in [0xb805d24, 0xb805dac] if name == "ItemDelayFix" else [0x10200d28]:
            require(signatures[va] in image, name + " missing runtime signature")
        symbols = list(elf.get_section_by_name(".dynsym").iter_symbols())
        for phase in ("Load", "Enable", "Disable", "Unload"):
            require(
                any(
                    s.name == "PLMod_" + phase and s["st_shndx"] != "SHN_UNDEF"
                    for s in symbols
                ),
                phase,
            )
        imports = {
            s.name
            for s in symbols
            if s["st_shndx"] == "SHN_UNDEF" and s.name.startswith("_ZN2pl")
        }
        require(
            len(imports) == 2 and imports <= exports, name + " Preloader SDK symbols"
        )
        print(name, "AArch64, four lifecycle exports, two SDK imports resolved")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_apk", type=Path)
    parser.add_argument("launcher_apk", type=Path)
    parser.add_argument(
        "--dist", type=Path, default=Path(__file__).resolve().parents[1] / "dist"
    )
    args = parser.parse_args()
    verify(args.game_apk, args.launcher_apk, args.dist)
