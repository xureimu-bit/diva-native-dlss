"""Assemble the installer, built mods, and matching notices into one release ZIP."""

import argparse
import hashlib
from pathlib import Path
import re
import tempfile
import tomllib
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


SETUP = Path(__file__).resolve().parent
REPO = SETUP.parent
PHYSICS_SHA256 = "be8991d8a9d7a894750b2cae34471af9c538e303f7917d5131dc492e2554ad04"
NATIVE_VERSION = "0.2.13"
PANELS_VERSION = "0.1.8"
PHYSICS_VERSION = "0.1.18"

SETUP_FILES = (
    "Install.cmd", "Install.ps1", "RenderingStatus.ps1", "README.txt", "RELEASE_NOTES.md",
    "gui/Build.ps1", "gui/Installer.cs", "gui/Installer.xaml", "gui/RenderingStatusDialog.cs",
    "gui/ReleaseUpdate.cs", "gui/UpdateDialog.cs",
    "gui/ModSettingsTheme.xaml", "gui/art/stage.png", "gui/art/dlaa-card.png", "gui/art/physics-card.png",
)
PANEL_FILES = (
    "config.toml", "README.txt", "LICENSE", "Diva Mod Settings.exe", "DivaModPanels.dll",
    "Microsoft.Web.WebView2.Core.dll", "WebView2Loader.dll", "WebView2-LICENSE.txt",
    "ui/index.html", "ui/panel.js", "ui/panel.css", "ui/fonts.css",
    "ui/fonts/chakra-petch-600.woff2", "ui/fonts/chakra-petch-700.woff2",
    "ui/fonts/font-1.woff2", "ui/fonts/font-2.woff2", "ui/fonts/font-3.woff2", "ui/fonts/font-4.woff2",
    "licenses/MaterialSymbols-LICENSE.txt", "licenses/chakrapetch-OFL.txt",
    "licenses/jetbrainsmono-OFL.txt", "licenses/notosans-OFL.txt", "licenses/outfit-OFL.txt",
)
PHYSICS_LICENSES = (
    "ImGui-LICENSE.txt", "LICENSE-MMPlusMods.txt", "LICENSE-ReDIVA.txt",
    "MinHook-LICENSE.txt", "ReShade-LICENSE.md",
)


def require_version(config: bytes, version: str, component: str) -> None:
    if tomllib.loads(config.decode("utf-8-sig")).get("version") != version:
        raise ValueError(f"Expected {component} {version}")


def add_physics(files: dict[str, bytes], release: Path) -> None:
    if hashlib.sha256(release.read_bytes()).hexdigest() != PHYSICS_SHA256:
        raise ValueError(f"Expected the published DivaPhysicsTiming-0.1.18.1.zip")
    module = "mods/Diva Physics Timing/"
    with ZipFile(release) as bundle:
        for name in ("DivaPhysicsControls.addon64", module + "DivaPhysicsTiming.dll", module + "config.toml"):
            files["payload/" + name] = bundle.read(name)
        require_version(files["payload/" + module + "config.toml"], PHYSICS_VERSION, "physics")
        preset = bundle.read(module + "physics.ini")
        # Integrated installs enable 30 Hz clothing while the standalone release starts in passthrough.
        for setting, old, new in ((b"Mode", b"0", b"1"), (b"HairEnabled", b"1", b"0")):
            pattern = rb"(?m)^" + setting + b"=" + old + rb"(?=\r?$)"
            preset, count = re.subn(pattern, setting + b"=" + new, preset)
            if count != 1:
                raise ValueError(f"Unexpected default in physics.ini: {setting.decode('ascii')}")
        files["payload/" + module + "physics.ini"] = preset.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        for name in ("LICENSE", "THIRD-PARTY-NOTICES.md"):
            files["licenses/diva-physics-timing/" + name] = bundle.read(name)
        for name in PHYSICS_LICENSES:
            files["licenses/diva-physics-timing/" + name] = bundle.read("licenses/" + name)


def collect(args: argparse.Namespace) -> dict[str, bytes]:
    files = {name: (SETUP / name).read_bytes() for name in SETUP_FILES}
    files["Diva Mod Installer.exe"] = args.installer.read_bytes()
    files["LICENSE"] = (REPO / "LICENSE").read_bytes()

    native = "mods/Diva Native DLSS/"
    for name in ("config.toml", "settings.ini"):
        files["payload/" + native + name] = (REPO / "dist" / native / name).read_bytes().replace(b"\r\n", b"\n")
    require_version(files["payload/" + native + "config.toml"], NATIVE_VERSION, "native renderer")
    renderer = (args.render_build / "Release/DivaNativeDLSS.dll").read_bytes()
    if f"DivaNativeDLSS {NATIVE_VERSION} ".encode("ascii") not in renderer:
        raise ValueError("Build the current native renderer before packaging")
    files["payload/" + native + "DivaNativeDLSS.dll"] = renderer
    files["payload/" + native + "nr-shim/nvngx.dll"] = (args.render_build / "nr-shim/Release/nvngx.dll").read_bytes()
    for name in ("LICENSE", "THIRD-PARTY-NOTICES.md"):
        files["licenses/diva-native-dlss/" + name] = (REPO / name).read_bytes()
    for name in ("AeonSR-LICENSE.txt", "MinHook-LICENSE.txt", "NVIDIA-RTX-SDK-LICENSE.txt"):
        files["licenses/diva-native-dlss/" + name] = (REPO / "licenses" / name).read_bytes()

    panels = "payload/mods/Diva Mod Panels/"
    for name in PANEL_FILES:
        files[panels + name] = (args.panels / name).read_bytes()
    require_version(files[panels + "config.toml"], PANELS_VERSION, "panels")
    add_physics(files, args.physics_zip)
    return files


def write_release(files: dict[str, bytes], output: Path) -> None:
    files["SHA256SUMS.txt"] = "".join(
        f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in sorted(files.items())
    ).encode("ascii")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=output.parent, suffix=".tmp", delete=False) as staging:
        staged = Path(staging.name)
    try:
        with ZipFile(staged, "w") as archive:
            for name, data in sorted(files.items()):
                archive.writestr(ZipInfo(name), data, compress_type=ZIP_DEFLATED, compresslevel=9)
        with ZipFile(staged) as archive:
            error = archive.testzip()
            if error:
                raise OSError(f"ZIP verification failed: {error}")
        digest = hashlib.sha256(staged.read_bytes()).hexdigest()
        staged.replace(output)
    finally:
        staged.unlink(missing_ok=True)
    output.with_suffix(".zip.sha256").write_text(f"{digest}  {output.name}\n", encoding="ascii")
    print(f"{output.name} | {len(files)} files | SHA-256 {digest}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--render-build", type=Path, required=True, help="CMake build folder")
    parser.add_argument("--panels", type=Path, required=True, help="output from panels/Build.ps1")
    parser.add_argument("--installer", type=Path, required=True, help="output from gui/Build.ps1")
    parser.add_argument("--physics-zip", type=Path, required=True, help="published physics 0.1.18.1 ZIP")
    parser.add_argument("--output", type=Path, required=True, help="destination ZIP")
    args = parser.parse_args()
    if args.output.suffix.lower() != ".zip":
        parser.error("--output must end in .zip")
    write_release(collect(args), args.output)


if __name__ == "__main__":
    main()
