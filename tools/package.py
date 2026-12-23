#!/usr/bin/env python3
"""Makes the files to be delivered for this system from a finished build, with their SHA-256 sums.

  python tools/package.py --build build --out out/dist
Linux: an archive with its installation script. Windows: an installer (Inno Setup) and a zip.
macOS: a .pkg. Nothing is signed. Then each one is installed in a temporary place, where that is possible,
and what was put there is compared with the build.
"""
import argparse, filecmp, hashlib, os, platform, re, shutil, subprocess, sys, tarfile, tempfile, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PRODUCT = dict(re.findall(r'set\(HOULE_(\w+)\s+"([^"]*)"\)', (ROOT / "cmake/Product.cmake").read_text(encoding="utf-8")))
NAME, COMPANY, BUNDLE, VERSION = (PRODUCT[k] for k in ("NAME", "COMPANY", "BUNDLE_ID", "VERSION"))
PAPERS = {"License.txt": "LICENSE", "License of the content.txt": "tools/factory/LICENSE.txt", "Third-party licenses.md": "THIRD_PARTY.md",
          "Lisez-moi.md": "README.fr.md", "Guide.md": "docs/GUIDE.md", "Changes.md": "CHANGELOG.md"}  # name in the package: file here

GLIBC, GLIBCXX = (2, 35), (3, 4, 30)  # those of Ubuntu 22.04, announced in README.md


def run(*cmd, **k):
    print("+", *cmd, flush=True)
    subprocess.run([str(c) for c in cmd], check=True, **k)


def same(a, b):
    """Every file of a is in b, identical, and nothing else is there."""
    names = lambda d: sorted(p.relative_to(d) for p in Path(d).rglob("*") if p.is_file())
    if names(a) != names(b) or not names(a):
        sys.exit(f"{b} does not hold the files of {a}")
    for n in names(a):
        if not filecmp.cmp(a / n, b / n, shallow=False):
            sys.exit(f"{b / n} differs from the build")


def needs(f):
    """The most recent glibc and libstdc++ a file asks for."""
    text = subprocess.run(["objdump", "-T", str(f)], check=True, capture_output=True, text=True).stdout
    newest = lambda kind: max((tuple(map(int, v.split("."))) for v in re.findall(kind + r"_(\d+(?:\.\d+)+)", text)), default=(0,))
    return newest("GLIBC"), newest("GLIBCXX")


def linux(built, out, work):
    name = f"{NAME}-{VERSION}-Linux-{platform.machine()}"
    top = work / name
    top.mkdir()
    shutil.copytree(built / f"VST3/{NAME}.vst3", top / f"{NAME}.vst3")
    shutil.copy2(built / f"Standalone/{NAME}", top)
    for there, here in PAPERS.items():
        shutil.copy2(ROOT / here, top / there)
    script = (ROOT / "packaging/install.sh").read_text(encoding="utf-8").replace("@NAME@", NAME).replace("@ID@", NAME.lower())
    (top / "install.sh").write_text(script, encoding="utf-8")
    (top / "install.sh").chmod(0o755)
    for f in (top / f"{NAME}", *top.glob(f"{NAME}.vst3/Contents/*/*.so")):
        run("strip", "--strip-unneeded", f)
        c, cpp = needs(f)
        print(f"{f.name}: glibc {'.'.join(map(str, c))}, libstdc++ {'.'.join(map(str, cpp))}")
        if c > GLIBC or cpp > GLIBCXX:
            sys.exit(f"{f.name} asks for more than what README.md announces")
    archive = out / f"{name}.tar.gz"
    with tarfile.open(archive, "w:gz") as t:
        t.add(top, name)
    home = work / "home"
    with tarfile.open(archive) as t:
        t.extractall(work / "opened")
    env = {**os.environ, "HOME": str(home)}
    for k in ("VST3_DIR", "PREFIX", "XDG_DATA_HOME"):
        env.pop(k, None)
    for _ in range(2):  # a second time, over the first
        run(work / "opened" / name / "install.sh", env=env)
        same(top / f"{NAME}.vst3", home / f".vst3/{NAME}.vst3")
    if not os.access(home / f".local/bin/{NAME.lower()}", os.X_OK):
        sys.exit("the application is not installed")
    run(work / "opened" / name / "install.sh", "--remove", env=env)
    if [p for p in home.rglob("*") if p.is_file()]:
        sys.exit("something is left after the removal")
    return [archive]


def windows(built, out, work):
    name = f"{NAME}-{VERSION}-Windows"
    pack = out / f"{name}.zip"
    with zipfile.ZipFile(pack, "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted((built / f"VST3/{NAME}.vst3").rglob("*")):
            if f.is_file():
                z.write(f, f"{name}/{NAME}.vst3/{f.relative_to(built / f'VST3/{NAME}.vst3')}")
        z.write(built / f"Standalone/{NAME}.exe", f"{name}/{NAME}.exe")
        for there, here in PAPERS.items():
            z.write(ROOT / here, f"{name}/{there}")
    iscc = shutil.which("iscc") or r"C:\Program Files (x86)\Inno Setup 6\ISCC.exe"
    run(iscc, "/Q", f"/DName={NAME}", f"/DCompany={COMPANY}", f"/DVersion={VERSION}", f"/DBuild={built}", f"/DOut={out}", ROOT / "packaging/windows.iss")
    if os.environ.get("CI"):  # it installs for the whole machine
        run(out / f"{name}.exe", "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART")
        same(built / f"VST3/{NAME}.vst3", Path(os.environ["CommonProgramFiles"]) / f"VST3/{NAME}.vst3")
    return [pack, out / f"{name}.exe"]


def macos(built, out, work):
    root = work / "root"
    (root / "Library/Audio/Plug-Ins/VST3").mkdir(parents=True)
    (root / "Applications").mkdir()
    run("ditto", built / f"VST3/{NAME}.vst3", root / f"Library/Audio/Plug-Ins/VST3/{NAME}.vst3")
    run("ditto", built / f"Standalone/{NAME}.app", root / f"Applications/{NAME}.app")
    papers = root / f"Library/Documentation/{NAME}"
    papers.mkdir(parents=True)
    for there, here in PAPERS.items():
        shutil.copy2(ROOT / here, papers / there)
    # Otherwise the installer may follow a copy that was moved elsewhere.
    parts = work / "parts.plist"
    run("pkgbuild", "--analyze", "--root", root, parts)
    text = parts.read_text().replace("<key>BundleIsRelocatable</key>\n\t\t<true/>", "<key>BundleIsRelocatable</key>\n\t\t<false/>")
    parts.write_text(text)
    pkg = out / f"{NAME}-{VERSION}-macOS.pkg"
    run("pkgbuild", "--root", root, "--component-plist", parts, "--identifier", f"{BUNDLE}.installer", "--version", VERSION, "--install-location", "/", pkg)
    for f in (built / f"VST3/{NAME}.vst3/Contents/MacOS/{NAME}", built / f"Standalone/{NAME}.app/Contents/MacOS/{NAME}"):
        run("lipo", f, "-verify_arch", "arm64", "x86_64")
    if os.environ.get("CI"):
        run("sudo", "installer", "-pkg", pkg, "-target", "/")
        same(built / f"VST3/{NAME}.vst3", Path(f"/Library/Audio/Plug-Ins/VST3/{NAME}.vst3"))
    return [pkg]


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--build", default="build")
    a.add_argument("--out", default="out/dist")
    a = a.parse_args()
    built, out = (ROOT / a.build).resolve() / f"{NAME}_artefacts/Release", (ROOT / a.out).resolve()
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    with tempfile.TemporaryDirectory() as w:
        files = {"Linux": linux, "Windows": windows, "Darwin": macos}[platform.system()](built, out, Path(w))
    sums = "".join(f"{hashlib.sha256(f.read_bytes()).hexdigest()}  {f.name}\n" for f in files)
    (out / f"SHA256SUMS-{platform.system()}.txt").write_text(sums, encoding="utf-8")
    for f in files:
        print(f"{f.stat().st_size / 1e6:7.1f} MB  {f}")
    print(sums, end="")


if __name__ == "__main__":
    main()
