"""Run the renderer's production control flow with deterministic CPU-only graphics stubs.

    python3 tests/run_render_recovery.py
    python3 tests/run_render_recovery.py --compare <base-commit>

Requires Python 3 and a C++17 compiler (CXX, default c++). The optional baseline
uses the same fixture and reports its failures; the working tree must pass.
This is not a replacement for gpu_test.exe or in-game testing.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "tests" / "render_recovery.cpp"


def source(name, ref):
    if ref is None:
        return (ROOT / "src" / name).read_text(encoding="utf-8")
    return subprocess.check_output(
        ["git", "show", f"{ref}:src/{name}"], cwd=ROOT, encoding="utf-8"
    )


def extract(ref, directory):
    # Keep the actual methods intact; all D3D, NGX and file I/O belongs to the
    # fixture. Missing markers must fail loudly rather than run a stale copy.
    common = source("common.hpp", ref)
    layout = source("scene_layout.hpp", ref)
    renderer = source("render.hpp", ref)
    inputs = common[common.index("class Dlss {"):] + "\n" + layout[layout.index("struct SceneRect {"):]
    (directory / "inputs.inc").write_text(inputs, encoding="utf-8")
    fragments = []
    for start, stop in (
        ("    Surface motion,input,", "    ComPtr<ID3D11Texture2D> depthCopy"),
        ("    size_t historyBytes=", "    ColorGrade colorGrade,"),
        ("    void CacheScene(", "    bool GradeUnfilteredScene("),
        ("    static float Halton(", "    void UpdateFrameConstants("),
        ("    void UseWindowKeyEvents(", "    void Initialize("),
        ("    unsigned int PanelStatus(", "    void AfterDraw("),
        ("    bool OutputRect(", "    void ReleaseScene("),
    ):
        first = renderer.index(start)
        fragments.append(renderer[first:renderer.index(stop, first)])
    (directory / "renderer.inc").write_text("\n".join(fragments), encoding="utf-8")


def run(ref):
    print(f"=== {ref or 'working tree'} ===", flush=True)
    with tempfile.TemporaryDirectory(prefix="diva-render-") as temporary:
        directory = Path(temporary)
        extract(ref, directory)
        executable = directory / ("recovery.exe" if os.name == "nt" else "recovery")
        compiler = os.environ.get("CXX", "c++")
        if Path(compiler).stem.lower() == "cl":
            command = [compiler, "/nologo", "/std:c++17", "/EHsc", "/utf-8",
                       f"/I{directory}", str(FIXTURE), f"/Fe:{executable}"]
        else:
            command = [compiler, "-std=c++17", "-I", str(directory), str(FIXTURE), "-o", str(executable)]
        subprocess.run(command, cwd=directory, check=True)
        result = subprocess.run([str(executable)], cwd=directory)
        if result.returncode not in (0, 1):
            result.check_returncode()
        return result.returncode


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compare", metavar="REF", help="Also run against this Git revision first")
    args = parser.parse_args()
    if args.compare:
        run(args.compare)
    raise SystemExit(run(None))
