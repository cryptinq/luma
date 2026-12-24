#!/usr/bin/env python3
"""The single entry point of the checks (SPEC section 11).

  python tools/verify.py             local tests, pluginval, VST3 validator
  python tools/verify.py --phase N   exit criteria of phase N and of all the previous ones
  python tools/verify.py --nova      scenarios of section 11.1
  python tools/verify.py --final     all of the above, plus the closing checks
  python tools/verify.py --quick     the quick tests only (after each change)
  python tools/verify.py --setup     downloads and builds pluginval and the validator, then stops
  python tools/verify.py --list      lists what is checked, without running anything

One line per check: measured value, threshold, result. The exit code is not 0 as soon as one
check fails, is missing or is skipped.
"""
import argparse, hashlib, json, os, platform, re, shutil, stat, subprocess, sys, tempfile, time
import urllib.request, xml.etree.ElementTree as ET, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CACHE = ROOT / ".cache"
SYSTEM = platform.system()  # Linux, Darwin, Windows
EXE = ".exe" if SYSTEM == "Windows" else ""
DONE_PHASE = 12  # last phase whose criteria are met; raised at the end of each phase

# (phase, measure, comparison, threshold, unit). The thresholds are those of SPEC 5.2 and of the
# phases' exit criteria. The tests hold the same numbers: a difference is a failure.
MEASURES = [
    (1, "alias_wavetable", "<=", -90, "dB"),
    (1, "block_invariance", "<=", -100, "dB"),
    (1, "cpu_idle", "<=", 0.3, "% of a core"),
    (1, "audio_thread_violations", "<=", 0, ""),
    (1, "saw_brightness", "<=", 1, "dB"),
    (1, "tuning", "<=", 1, "cents"),
    (1, "click_knobs", "<=", -60, "dB"),
    (1, "click_voice_stealing", "<=", -60, "dB"),
    (1, "click_table_change", "<=", -60, "dB"),
    (2, "click_osc_switch", "<=", -60, "dB"),
    (2, "click_unison", "<=", -60, "dB"),
    (2, "click_mod_wheel", "<=", -60, "dB"),
    (2, "destinations_without_effect", "<=", 0, ""),
    (2, "modulation_depth", "<=", 0.001, ""),
    (2, "state_roundtrip", "<=", -200, "dB"),
    (3, "filter_response", "<=", 0.5, "dB"),
    (3, "filter_tuning", "<=", 10, "cents"),
    (3, "filter_tuning_units", "<=", 10, "cents"),
    (3, "filter_routing", "<=", 0.3, "dB"),
    (3, "filter_stability", "<=", 60, ""),
    (3, "filter_sweeps", "<=", 16, ""),
    (3, "click_filters", "<=", -60, "dB"),
    (3, "cpu_filters", "<=", 50, "% of a core"),
    (3, "cpu_filters_fast", "<=", 100, "% of a core"),
    (4, "alias_warp_bend", "<=", -80, "dB"),
    (4, "alias_warp_asym", "<=", -60, "dB"),
    (4, "fm_tuning", "<=", 5, "cents"),
    (4, "click_warps", "<=", -60, "dB"),
    (4, "param_has_effect", "<=", 0, "without effect"),
    (4, "cpu_heavy", "<=", 25, "% of a core"),
    (5, "alias_drive", "<=", -60, "dB"),
    (5, "click_effects", "<=", -60, "dB"),
    (5, "effect_settings", "<=", 0, "without effect"),
    (5, "steps_skipped", "<=", -90, "dB"),
    (6, "wavetable_roundtrip", "<=", 0, ""),
    (7, "fuzz", "<=", 0, "faults"),
    (7, "preset_change", "<=", -60, "dB"),
    (7, "factory_presets", "<=", 0, "to correct"),
    (8, "mixer_routing", "<=", -100, "dB"),
    (8, "splitters", "<=", 0.1, "dB"),
    (8, "splitter_mid_side", "<=", -120, "dB"),
    (8, "convolution", "<=", -90, "dB"),
    (8, "click_mixer", "<=", -60, "dB"),
    (8, "lfo_kinds", "<=", -100, "dB"),
    (8, "filter_drawn", "<=", 0.5, "dB"),
    (9, "sample_loops", "<=", -60, "dB"),
    (9, "sample_tuning", "<=", 1, "cents"),
    (9, "sample_blocks", "<=", -100, "dB"),
    (9, "click_sample_change", "<=", -60, "dB"),
    (10, "granular_neutral", "<=", -50, "dB"),
    (10, "spectral_neutral", "<=", -40, "dB"),
    (10, "cpu_grains", "<=", 25, "% of a core"),
    (10, "cpu_spectral", "<=", 25, "% of a core"),
    (10, "cpu_spectral_start", "<=", 100, "% of the time of a block"),
    (10, "granular_blocks", "<=", -100, "dB"),
    (10, "spectral_blocks", "<=", -100, "dB"),
    (10, "click_granular", "<=", -60, "dB"),
    (10, "click_spectral", "<=", -60, "dB"),
    (11, "arp_timing", "<=", 0, "samples"),
    (11, "sequence_jumps", "<=", 1, "samples"),
    (11, "sequence_blocks", "<=", -100, "dB"),
    (11, "sequence_fuzz", "<=", 0, "faults"),
    (12, "reference_renders", "<=", -80, "dB"),
    (12, "old_projects", "<=", -80, "dB"),
    (12, "tuning_files", "<=", 1, "cents"),
    (12, "mpe", "<=", 1, "cents"),
    (12, "factory_content", "<=", 0, "faults"),
    (12, "text_contrast", ">=", 4.5, ":1"),
    (12, "accessible_controls", "<=", 0, "without"),
]
if SYSTEM == "Linux":  # counted by glibc
    MEASURES.append((12, "memory_presets", "<=", 2, "MB"))

SCENARIOS = {  # number: (phase from which it is required, title)
    1: (0, "find and load the plug-in"), 2: (0, "open, resize, close the editor 20 times"),
    3: (1, "MIDI sequence, same render as luma-render"), 4: (1, "sample rate and block size changes"),
    5: (2, "save, quit, reopen"), 6: (2, "write and read automation"), 7: (2, "tempo, loop, jumps"),
    8: (3, "real time against export"), 9: (5, "eight instances"), 10: (7, "preset changes for 10 minutes"),
    11: (11, "MIDI output to another track"), 12: (12, "MPE"),
}

PLUGINVAL = ("v1.0.4", {"Linux": "c01c49d8063965c4c2dea8324468336768f5c9139e0b1caebde14c2400b55352", "Darwin": "3c4c533bda0c5059eea3ddaea752d757ee2025041f0f47e6bcb0e87f6082b29f", "Windows": "c08e61ce3b96db41636f8ec7e76f4c7e2c13ebdac7fa1b5a1f52b4f32ec715ab"})
# On Linux, the same version is built from source with one fix that JUCE has made since: without it,
# pluginval itself crashes on closing a plugin (docs/DECISIONS.md). Its tests are not touched.
PLUGINVAL_COMMIT, PLUGINVAL_JUCE = "ed19c2c16b57a6d94db391bea3ef4a80b769d5bf", "5179f4e720d8406ebd1b5401c86aea8da6cc83c9"
PLUGINVAL_PATCH = ROOT / "tools/pluginval-juce.patch"
PLUGINVAL_RECIPE = [PLUGINVAL[0], PLUGINVAL_COMMIT, PLUGINVAL_JUCE, "Release", "JUCE_PLUGINHOST_LADSPA=0"]  # in the name of what is built: another recipe, another build
VST3SDK = ("v3.8.0_build_66", "9fad9770f2ae8542ab1a548a68c1ad1ac690abe0")

rows = []


def row(name, value, limit, ok, detail=""):
    rows.append((name, ok))
    print(f"{'PASS' if ok else 'FAIL'}  {name:<44} {value:>18}   {limit:<18} {detail}".rstrip(), flush=True)


def heavy(cmd):
    """On the developer's machine, heavy commands get their own memory-capped scope."""
    return [str(ROOT / "tools/contained"), *map(str, cmd)] if SYSTEM == "Linux" else [str(c) for c in cmd]


def screen(cmd):
    return [str(ROOT / "tools/headless"), *map(str, cmd)] if SYSTEM == "Linux" else [str(c) for c in cmd]


def run(cmd, timeout=3600, env=None, cwd=ROOT):
    try:
        p = subprocess.run([str(c) for c in cmd], cwd=cwd, env={**{k: v for k, v in os.environ.items() if k != "LUMA_SEED"}, **(env or {})}, timeout=timeout,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
        return p.returncode, p.stdout
    except subprocess.TimeoutExpired as e:
        out = e.stdout or b""
        return 124, (out.decode("utf-8", "replace") if isinstance(out, bytes) else out) + "\ntimed out"
    except OSError as e:
        return 127, str(e)


def tail(text, n=25):
    print("\n".join("      | " + l for l in text.strip().splitlines()[-n:]))


# --- External tools -------------------------------------------------------------------------------
def pluginval_path():
    d = CACHE / "pluginval"
    return {"Linux": d / ("pluginval-" + hashlib.sha256("".join([*PLUGINVAL_RECIPE, PLUGINVAL_PATCH.read_text("utf-8")]).encode()).hexdigest()[:12]), "Darwin": d / "pluginval.app/Contents/MacOS/pluginval", "Windows": d / "pluginval.exe"}[SYSTEM]


def validator_path():
    return next(iter((CACHE / "validator").glob(f"validator{EXE}")), CACHE / "validator" / f"validator{EXE}")


def build_pluginval():
    src, out = CACHE / "pluginval-src", CACHE / "pluginval-build"
    juce = src / "modules/juce"
    shutil.rmtree(src, ignore_errors=True)
    subprocess.run(["git", "-c", "advice.detachedHead=false", "clone", "-q", "--depth", "1", "--branch", PLUGINVAL[0], "https://github.com/Tracktion/pluginval.git", str(src)], check=True)
    subprocess.run(["git", "-C", str(src), "submodule", "-q", "update", "--init", "--depth", "1"], check=True)
    for d, wanted in ((src, PLUGINVAL_COMMIT), (juce, PLUGINVAL_JUCE)):
        head = subprocess.run(["git", "-C", str(d), "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
        if head != wanted:
            sys.exit(f"{d.name}: unexpected commit {head}")
    subprocess.run(["git", "-C", str(juce), "apply", str(PLUGINVAL_PATCH)], check=True)
    lists = src / "CMakeLists.txt"  # LADSPA, another format of plugins, needs a header that few systems have
    lists.write_text(lists.read_text("utf-8").replace("JUCE_PLUGINHOST_LADSPA=1", PLUGINVAL_RECIPE[4]), "utf-8")
    for cmd in (["cmake", "-S", src, "-B", out, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=" + PLUGINVAL_RECIPE[3]], ["cmake", "--build", out, "--target", "pluginval"]):
        code, text = run(heavy(cmd))
        if code:
            tail(text, 40)
            sys.exit("pluginval does not build")
    found = [p for p in out.rglob("pluginval") if p.is_file() and os.access(p, os.X_OK)]
    pluginval_path().parent.mkdir(exist_ok=True)
    shutil.copy2(found[0], pluginval_path())


def setup():
    CACHE.mkdir(exist_ok=True)
    if SYSTEM == "Linux" and not shutil.which("Xvfb") and not (CACHE / "xvfb/usr/bin/Xvfb").exists():
        d = CACHE / "xvfb"
        d.mkdir(exist_ok=True)
        run(["apt-get", "download", "xvfb"], cwd=d)
        for deb in d.glob("xvfb*.deb"):
            run(["dpkg-deb", "-x", deb, d])
    if SYSTEM == "Linux" and not pluginval_path().exists():
        build_pluginval()
    if not pluginval_path().exists():
        tag, sums = PLUGINVAL
        name = {"Linux": "Linux", "Darwin": "macOS", "Windows": "Windows"}[SYSTEM]
        data = urllib.request.urlopen(f"https://github.com/Tracktion/pluginval/releases/download/{tag}/pluginval_{name}.zip").read()
        if hashlib.sha256(data).hexdigest() != sums[SYSTEM]:
            sys.exit("pluginval: unexpected checksum")
        d = CACHE / "pluginval"
        d.mkdir(exist_ok=True)
        (d / "p.zip").write_bytes(data)
        with zipfile.ZipFile(d / "p.zip") as z:
            z.extractall(d)
        pluginval_path().chmod(0o755)
    if not validator_path().exists():
        tag, commit = VST3SDK
        src, build = CACHE / "vst3sdk", CACHE / "vst3sdk-build"
        if not src.exists():
            subprocess.run(["git", "-c", "advice.detachedHead=false", "clone", "-q", "--depth", "1", "--branch", tag, "https://github.com/steinbergmedia/vst3sdk.git", str(src)], check=True)
        head = subprocess.run(["git", "-C", str(src), "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
        if head != commit:
            sys.exit(f"vst3sdk: unexpected commit {head}")
        subprocess.run(["git", "-C", str(src), "submodule", "-q", "update", "--init", "--depth", "1", "base", "cmake", "pluginterfaces", "public.sdk"], check=True)
        for other in ("editorhost", "audiohost", "inspectorapp"):  # they need gtkmm, which the validator does not
            (src / "public.sdk/samples/vst-hosting" / other / "CMakeLists.txt").unlink(missing_ok=True)
        opts = ["-DSMTG_ENABLE_VSTGUI_SUPPORT=OFF", "-DSMTG_ENABLE_VST3_PLUGIN_EXAMPLES=OFF", "-DSMTG_ENABLE_VST3_HOSTING_EXAMPLES=ON", "-DCMAKE_BUILD_TYPE=Release"]
        gen = ["-G", "Xcode"] if SYSTEM == "Darwin" else [] if SYSTEM == "Windows" else ["-G", "Ninja"]
        for cmd in (["cmake", "-S", src, "-B", build, *gen, *opts], ["cmake", "--build", build, "--config", "Release", "--target", "validator"]):
            code, out = run(heavy(cmd))
            if code:
                tail(out, 40)
                sys.exit("the VST3 validator does not build")
        found = [p for p in build.rglob(f"validator{EXE}") if p.is_file() and os.access(p, os.X_OK)]
        (CACHE / "validator").mkdir(exist_ok=True)
        shutil.copy2(found[0], CACHE / "validator" / f"validator{EXE}")


# --- Checks ---------------------------------------------------------------------------------------
def build(b):
    t = time.time()
    gen = [] if (b / "CMakeCache.txt").exists() or SYSTEM == "Windows" else ["-G", "Ninja"]
    code, out = run(heavy(["cmake", "-S", ROOT, "-B", b, *gen]))
    for line in out.splitlines():
        if "Engine: compiled" in line:
            print("      | " + line.strip())
    if not code:
        code, out = run(heavy(["cmake", "--build", b, "--config", "Release"]))
    row("build", f"{time.time() - t:.0f} s", "exit code 0", code == 0)
    if code:
        for l in [l for l in out.splitlines() if re.search(r"\berror\b", l)][:20]: # what other files print hides them
            print("      | " + l)
        tail(out, 40)
    return code == 0


def binary(b, name):
    return b / "bin" / (name + EXE)


def tests(b, phase, quick):
    with tempfile.TemporaryDirectory() as tmp:
        measures, junit = Path(tmp) / "m.jsonl", Path(tmp) / "r.xml"
        spec = ["[quick]"] if quick else []
        code, out = run(heavy(screen([binary(b, "luma-tests"), *spec, "-d", "yes", "--reporter", f"junit::out={junit}", "--reporter", "console"])),
                        timeout=3000, env={"LUMA_MEASURES": str(measures)})
        cases, bad = 0, []
        if junit.exists():
            for c in ET.parse(junit).getroot().iter("testcase"):
                cases += 1
                if c.find("failure") is not None or c.find("error") is not None or c.find("skipped") is not None:
                    bad.append(c.get("name"))
        ok = code == 0 and cases > 0 and not bad
        row("unit tests", f"{cases - len(set(bad))}/{cases}", "all, none skipped", ok)
        if not ok:
            # The durations say which test was running when the time ran out: the one after the last that is named.
            tail("\n".join(x for x in out.splitlines() if not re.match(r"\s*\d+\.\d+ s: ", x)) if code != 124 else out, 60)
        got = {}
        if measures.exists():
            for line in measures.read_text().splitlines():
                m = json.loads(line)
                got.setdefault(m["name"], []).append(m)
        if quick:
            return
        for p, name, op, limit, unit in MEASURES:
            if p > phase:
                continue
            ms = got.get(name)
            if not ms:
                row(name, "absent", f"{op} {limit} {unit}", False)
                continue
            worst = (max if op == "<=" else min)(m["value"] for m in ms)
            same = all(m["op"] == op and abs(m["limit"] - limit) <= 1e-9 * max(1, abs(limit)) for m in ms)
            ok = same and (worst <= limit if op == "<=" else worst >= limit)
            row(name, f"{worst:.4g} {unit}", f"{op} {limit:g} {unit}", ok, "" if same else "the test's threshold differs from the table")


def tools_work(b):
    with tempfile.TemporaryDirectory() as tmp:
        wav, rep, png = Path(tmp) / "a.wav", Path(tmp) / "a.json", Path(tmp) / "a.png"
        code, out = run(screen([binary(b, "luma-render"), "--sr", "48000", "--block", "128", "--seconds", "3", "--note", "69", "--out", wav, "--report", rep]))
        ok = code == 0 and wav.exists() and rep.exists()
        f0 = json.loads(rep.read_text())["fundamentalHz"] if ok else 0
        row("luma-render", f"{f0:.2f} Hz", "440 Hz +/- 0.1", ok and abs(f0 - 440) < 0.1)
        if not ok:
            tail(out)
        code, out = run(screen([binary(b, "luma-shot"), "--page", "osc", "--scale", "1.0", "--out", png]))
        size = png.stat().st_size if png.exists() else 0
        row("luma-shot", f"{size} bytes", ">= 5000 bytes", code == 0 and size >= 5000)
        if code:
            tail(out)


def bundle(b):
    found = [p for p in b.glob("Luma_artefacts/**/*.vst3") if p.is_dir()]
    return found[0] if found else b / "Luma_artefacts/Release/VST3/Luma.vst3"


def papers():
    code, out = run([sys.executable, ROOT / "tools/licences.py", "--check"])
    row("licences", "complete" if code == 0 else out.strip()[:60], "THIRD_PARTY.md matches the dependencies", code == 0)
    lost = [f"{f.name}: {link}" for f in [*ROOT.glob("*.md"), *(ROOT / "docs").glob("*.md")] if f.name != "SPEC.md"
            for link in re.findall(r"\]\(([^)#\s]+)[^)]*\)", f.read_text("utf-8")) if "://" not in link and not link.startswith("mailto:") and not (f.parent / link).exists()]
    row("links of the documents", ", ".join(lost)[:60] or "all there", "every file exists", not lost)


def hosts(b):
    v = bundle(b)
    code, out = run(heavy(screen([pluginval_path(), "--strictness-level", "10", "--timeout-ms", "600000", "--validate", v])), timeout=3600)
    ok = code == 0 and "SUCCESS" in out and "FAILED" not in out
    row("pluginval", "SUCCESS" if ok else f"exit code {code}", "level 10", ok)
    if not ok:
        tail(out, 40)
    code, out = run(heavy(screen([validator_path(), v])), timeout=1800)
    m = re.search(r"(\d+) tests? passed, (\d+) tests? failed", out)
    ok = code == 0 and bool(m) and int(m[1]) > 0 and int(m[2]) == 0
    row("VST3 validator", f"{m[1]} passed, {m[2]} failed" if m else f"exit code {code}", "0 failed", ok)
    if not ok:
        tail(out, 40)


def nova(b, phase):
    script = ROOT / "tests/nova/run.py"
    results = CACHE / "nova-results.json"
    results.unlink(missing_ok=True)
    if script.exists():
        code, out = run([sys.executable, script, "--phase", str(phase), "--plugin", bundle(b), "--build-dir", b, "--out", results], timeout=7200)
        if code:
            tail(out)
    got = json.loads(results.read_text()) if results.exists() else {}
    for n, (p, title) in SCENARIOS.items():
        if p > phase:
            continue
        r = got.get(f"N{n}", {"state": "not run", "value": "", "limit": ""})
        # "blocked by Nova" needs the same scenario passing in another host, and the bug written down.
        documented = f"## N{n}" in (ROOT / "docs/nova-bugs.md").read_text(encoding="utf-8") if (ROOT / "docs/nova-bugs.md").exists() else False
        ok = r["state"] == "passed" or (r["state"] == "blocked" and r.get("other_host") == "passed" and documented)
        label = {"passed": "passed", "blocked": "blocked by Nova"}.get(r["state"], r["state"])
        row(f"N{n} {title}"[:44], label, "passed / blocked", ok, " ".join(x for x in (str(r.get("value", "")), str(r.get("limit", ""))) if x))


def git(*a):
    return subprocess.run(["git", *a], cwd=ROOT, capture_output=True, text=True, encoding="utf-8").stdout


def closing():
    sha = git("rev-parse", "HEAD").strip()
    row("working tree", "clean" if not git("status", "--porcelain").strip() else "modified", "clean", not git("status", "--porcelain").strip())
    code, out = run(["gh", "run", "list", "--workflow", "ci.yml", "--branch", "main", "--commit", sha, "--limit", "1", "--json", "databaseId,conclusion"])
    runs = json.loads(out) if code == 0 and out.strip().startswith("[") else []
    jobs = []
    if runs:
        code, out = run(["gh", "run", "view", str(runs[0]["databaseId"]), "--json", "jobs"])
        jobs = json.loads(out)["jobs"] if code == 0 else []
    for name in ("Windows", "macOS", "Linux", "Sanitizer"):
        js = [j for j in jobs if j["name"].startswith(name)]
        ok = bool(js) and all(j["conclusion"] == "success" for j in js)
        row(f"CI {name}", ", ".join(sorted({j["conclusion"] or "running" for j in js})) or "absent", f"success, {sha[:9]}", ok)
    progress = (ROOT / "docs/PROGRESS.md").read_text(encoding="utf-8")
    left = [l for l in progress.splitlines() if re.search(r"\|\s*(partiel|à faire)\s*\|", l, re.I)]
    done = len(re.findall(r"\|\s*fait\s*\|", progress, re.I))
    row("docs/PROGRESS.md", f"{len(left)} left, {done} done", "0 left", not left and done > 0)
    first = git("rev-list", "--max-parents=0", "HEAD").split()[-1]
    same = git("show", f"{first}:SPEC.md") == (ROOT / "SPEC.md").read_text(encoding="utf-8") and bool(first)
    row("SPEC.md", "identical" if same else "changed", "first commit", same)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--phase", type=int)
    for f in ("--nova", "--final", "--quick", "--setup", "--list", "--no-build"):
        a.add_argument(f, action="store_true")
    a.add_argument("--build-dir", default=str(ROOT / "build"))
    o = a.parse_args()
    b = Path(o.build_dir).resolve()
    phase = 12 if o.final else o.phase if o.phase is not None else DONE_PHASE
    if o.list:
        for m in MEASURES:
            print("phase %d  %-30s %s %g %s" % m)
        for n, (p, t) in SCENARIOS.items():
            print(f"phase {p}  N{n} {t}")
        return 0
    if not o.quick:
        setup()
    if o.setup:
        return 0
    if o.no_build or build(b):
        if o.quick:
            tests(b, phase, True)
        elif o.nova and not o.final:
            nova(b, phase)
        else:
            tests(b, phase, False)
            tools_work(b)
            papers()
            hosts(b)
            if o.phase is not None or o.final:
                nova(b, phase)
    if o.final:
        closing()
    failed = [n for n, ok in rows if not ok]
    print(f"\n{len(rows) - len(failed)}/{len(rows)} checks passed" + (": failing " + ", ".join(failed) if failed else ""))
    return 1 if failed or not rows else 0


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
