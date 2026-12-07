"""Build both packages with NDK r28c. Run from any directory."""

import hashlib
import json
import os
import shutil
import subprocess
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
DIST = ROOT / "dist"


def run(*args):
    print(" ".join(map(str, args)), flush=True)
    subprocess.run(args, cwd=ROOT, check=True)


def main():
    ndk = Path(os.environ["ANDROID_NDK_HOME"]).resolve()
    if "Pkg.Revision = 28.2.13676358" not in (ndk / "source.properties").read_text():
        raise SystemExit("Set ANDROID_NDK_HOME to NDK 28.2.13676358")
    BUILD.mkdir(exist_ok=True)
    sdk_binary = BUILD / "libpreloader.so"
    if not sdk_binary.is_file():
        launcher = BUILD / "launcher.apk"
        urllib.request.urlretrieve(
            "https://github.com/LiteLDev/LeviLauncher-Android/releases/download/"
            "v1.7.2/LeviLauncher-v1.7.2-release.apk",
            launcher,
        )
        with zipfile.ZipFile(launcher) as apk:
            sdk_binary.write_bytes(apk.read("lib/arm64-v8a/libpreloader.so"))
    if hashlib.sha256(sdk_binary.read_bytes()).hexdigest() != (
        "27879afa43167230ca826a2b399ac993c8703136fb6b756460148f0146cd9db8"
    ):
        raise SystemExit("Incorrect 1.7.2 ARM64 preloader library")
    run(
        "cmake",
        "-S",
        ROOT,
        "-B",
        BUILD,
        "-G",
        "Ninja",
        f"-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake",
        "-DANDROID_ABI=arm64-v8a",
        "-DANDROID_PLATFORM=android-28",
        "-DANDROID_STL=c++_shared",
        "-DCMAKE_BUILD_TYPE=Release",
    )
    run("cmake", "--build", BUILD)
    DIST.mkdir(exist_ok=True)
    sums = []
    for package in sorted((ROOT / "mods").iterdir()):
        name = package.name
        manifest = json.loads((package / "manifest.json").read_text())
        library = BUILD / "stripped" / manifest["entry"]
        library.parent.mkdir(exist_ok=True)
        shutil.copyfile(BUILD / library.name, library)
        strip = next(
            (ndk / "toolchains/llvm/prebuilt").glob(
                "*/bin/llvm-strip" + (".exe" if os.name == "nt" else "")
            )
        )
        run(strip, "--strip-unneeded", library)
        files = [library, package / "manifest.json", package / "config/settings.ini"]
        archive = DIST / f"{name}.levipack"
        with zipfile.ZipFile(archive, "w") as out:
            for file in files:
                rel = (
                    library.name
                    if file == library
                    else file.relative_to(package).as_posix()
                )
                info = zipfile.ZipInfo(f"{name}/{rel}")
                info.compress_type = zipfile.ZIP_DEFLATED
                info.create_system = 3
                info.external_attr = 0o100644 << 16
                contents = (
                    file.read_bytes()
                    if file == library
                    else file.read_text(encoding="utf-8").encode("utf-8")
                )
                out.writestr(info, contents)
        sums.append(
            f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}"
        )
    (DIST / "SHA256SUMS").write_text(
        "\n".join(sums) + "\n", encoding="ascii", newline="\n"
    )
    print("\n".join(sums))


if __name__ == "__main__":
    main()
