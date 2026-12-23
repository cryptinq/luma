#!/usr/bin/env python3
"""Plays the scenarios of SPEC 11.1 inside Nova and writes their results as JSON for verify.py.

Nova's repository is only read: the test program is built in .cache, and Nova's settings, caches and
projects live in a folder of their own, never the user's."""
import argparse, json, os, shutil, subprocess, sys
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
NOVA = Path(os.environ.get("NOVA_DIR", "/mnt/data/dev/apps/nova"))
CRATE, RUN = ROOT / ".cache/nova-harness", ROOT / ".cache/nova-run"
SEQUENCE = [(0, 1, 57, 100), (1, .5, 60, 80), (1.5, .5, 64, 60), (2, 2, 45, 110), (3, 1.5, 69, 90), (5, 1, 72, 127)]


def call(cmd, env=None, timeout=1800):
    p = subprocess.run([str(c) for c in cmd], env=env, capture_output=True, text=True, timeout=timeout)
    return p.returncode, p.stdout, p.stderr


def build():
    (CRATE / "src").mkdir(parents=True, exist_ok=True)
    for f in (ROOT / "tests/nova/src").glob("*.rs"):
        to = CRATE / "src" / f.name
        if not to.exists() or to.read_text() != f.read_text():
            to.write_text(f.read_text())
    (CRATE / "Cargo.toml").write_text((ROOT / "tests/nova/Cargo.toml.in").read_text().replace("@NOVA@", str(NOVA)))
    if not (CRATE / "Cargo.lock").exists():
        shutil.copyfile(NOVA / "Cargo.lock", CRATE / "Cargo.lock")
    shutil.copyfile(NOVA / "rust-toolchain.toml", CRATE / "rust-toolchain.toml")
    p = subprocess.run([str(ROOT / "tools/contained"), "cargo", "build", "--release", "--offline"], cwd=CRATE,
                       env={**os.environ, "CARGO_TARGET_DIR": str(ROOT / ".cache/nova-target")}, capture_output=True, text=True)
    if p.returncode:
        print(p.stderr[-4000:])
        sys.exit("the test program does not build against Nova")
    return ROOT / ".cache/nova-target/release/houle-nova"


def isolated():
    env = {**os.environ}
    for k, d in {"HOME": "home", "XDG_CONFIG_HOME": "cfg", "XDG_CACHE_HOME": "cache", "XDG_DATA_HOME": "data", "TMPDIR": "tmp"}.items():
        (RUN / d).mkdir(parents=True, exist_ok=True)
        env[k] = str(RUN / d)
    return env


def db(x):
    return float(20 * np.log10(max(float(x), 1e-15)))


def stereo(f):
    return np.fromfile(f, dtype="<f4").reshape(-1, 2)


def pitch(x, rate):
    x = x * np.blackman(len(x))
    n = 1 << 19
    m = np.abs(np.fft.rfft(x, n))
    lo, hi = int(200 * n / rate), int(240 * n / rate)
    k = lo + int(np.argmax(m[lo:hi]))
    a, b, c = np.log(m[k - 1:k + 2] + 1e-30)
    return (k + .5 * (a - c) / (a - 2 * b + c)) * rate / n


class Nova:
    def __init__(self, args):
        self.args, self.bin, self.env = args, build(), isolated()
        self.work = RUN / "work"
        shutil.rmtree(self.work, ignore_errors=True)
        self.work.mkdir(parents=True)
        self.folder = RUN / "vst3"
        shutil.rmtree(self.folder, ignore_errors=True)
        self.folder.mkdir()
        for sound in ("init", "macro", "gate", "filters", "everything", "effects") + (("arp", "arp-out", "clip", "short") if args.phase >= 11 else ()) + (("mpe",) if args.phase >= 12 else ()):
            code, _, err = call([ROOT / "tools/headless", Path(args.build_dir) / "bin/houle-render", "--sound", sound, "--save", self.work / f"{sound}.houle", "--seconds", .1])
            if code:
                sys.exit(f"houle-render --sound {sound}: {err}")
        shutil.copytree(args.plugin, self.folder / Path(args.plugin).name)

    def play(self, n, timeout=1800):
        code, out, err = call([ROOT / "tools/contained", ROOT / "tools/headless", self.bin, n, self.folder, self.work], self.env, timeout)
        (self.work / f"{n}.log").write_text(out + err)
        last = out.strip().splitlines()[-1] if out.strip() else ""
        r = json.loads(last) if last.startswith("{") else {}
        if code or "error" in r:
            raise RuntimeError(r.get("error") or f"exit code {code}: {(err or out)[-600:]}")
        return r

    def ours(self, name, rate, block, extra=()):
        """The same sequence through houle-render, as raw samples."""
        import struct, wave
        mid = self.work / f"{name}.mid"
        write_midi(mid, SEQUENCE)
        wav = self.work / f"{name}.wav"
        code, out, err = call([ROOT / "tools/headless", Path(self.args.build_dir) / "bin/houle-render", "--midi", mid, "--sr", rate, "--block", block,
                               "--seconds", 4, "--bpm", 120, "--out", wav, "--report", self.work / f"{name}.json", *extra])
        if code:
            raise RuntimeError(f"houle-render: {err or out}")
        d = wav.read_bytes()
        at = d.index(b"data") + 8
        return np.frombuffer(d[at:at + struct.unpack("<I", d[at - 4:at])[0]], dtype="<f4").reshape(-1, 2)

    # --- Scenarios: (ok, value, limit)
    def N1(self):
        r = self.play("N1")
        return r["ok"], f"{r['name']}, {r['categories']}, {r['params']} parameters", "Instrument, Synth"

    def N2(self):
        r = self.play("N2")
        from PIL import Image
        colours = len(Image.open(r["shot"]).convert("RGB").getcolors(1 << 24))
        ok = r["resized"] == 20 and r["growth_kb"] <= 4096 and colours >= 50
        return ok, f"20 cycles, {r['resized']} resized, {r['growth_kb'] / 1024:+.1f} MB, {colours} colours", "20 resized, <= +4 MB, >= 50 colours"

    def N3(self):
        self.play("N3")
        worst, loud = -300, 0
        for rate, block in ((48000, 512), (44100, 128)):
            a, b = stereo(self.work / f"n3-{rate}.f32"), self.ours(f"n3-{rate}", rate, block)
            n = min(len(a), len(b))
            worst, loud = max(worst, db(np.abs(a[:n] - b[:n]).max())), max(loud, np.abs(a).max())
        return worst <= -80 and loud > .05, f"{worst:.1f} dB", "<= -80 dB"

    def N4(self):
        cents, stuck = 0, 0
        files = self.play("N4")["files"]
        for f, rate in files:
            x = stereo(self.work / f)
            if np.abs(x).max() < .02:
                raise RuntimeError(f"{f} is silent")
            cents = max(cents, abs(1200 * np.log2(pitch(x[int(.3 * rate):int(1.8 * rate), 0], rate) / 220)))
            stuck = max(stuck, np.abs(x[int(2.3 * rate):]).max())
        return cents <= 1 and stuck == 0, f"{cents:.3f} cents, tail {stuck:g}, {len(files)} settings", "<= 1 cent, silence"

    def N5(self):
        self.play("N5")
        r = self.play("N5-reopened")
        a, b = stereo(self.work / "n5-before.f32"), stereo(self.work / "n5-after.f32")
        v, w = (np.fromfile(self.work / f"n5-values-{x}.f32", dtype="<f4") for x in ("before", "after"))
        gap, moved = db(np.abs(a - b).max()), int((np.abs(v - w) > 1e-6).sum())
        return gap <= -120 and moved == 0 and abs(r["width"] - .31) < 1e-4 and np.abs(a).max() > .02, f"{gap:.1f} dB, {moved} of {len(v)} values differ", "<= -120 dB, 0"

    def N6(self):
        r = self.play("N6")
        from PIL import Image, ImageChops
        worst, still = 0, 0
        for k in range(2):
            x = stereo(self.work / f"n6-{k}-audio.f32")[:, 0]
            # The level is the square of the value, which goes from 0 to 0.8.
            env = np.array([np.sqrt((x[i:i + 2400] ** 2).mean()) for i in range(0, len(x) - 2400, 2400)])
            t = (np.arange(len(env)) + .5) * 2400 / (4 * 48000)
            want = (t * .8) ** 2
            env *= want[-10:].mean() / env[-10:].mean()
            worst = max(worst, np.abs(env - want).max() / .64)
            a, b = (Image.open(self.work / f"n6-{k}-{n}.png").convert("RGB") for n in ("before", "after"))
            still += ImageChops.difference(a, b).getbbox() is None
        x = stereo(self.work / "n6-written.f32")[:, 0]
        heard = np.abs(x[:480]).max() < 1e-3 and np.abs(x[-9600:]).max() > .01
        ok = worst < .02 and not still and all(abs(v - .8) < .01 for v in r["values"]) and r["begun"] and r["ended"] and r["points"] > 5 and heard
        return ok, f"read: {100 * worst:.2f} % off, shown {r['values'][0]:.3f} and {r['values'][1]:.3f}; written: {r['points']} points up to {r['last']:.2f}", "<= 2 %, 0.8, > 5 points"

    def N7(self):
        worst, n = 0, 0
        self.cases = self.play("N7")["cases"]
        for c in self.cases:
            x = np.abs(stereo(self.work / f"n7-{c['name']}.f32")[:, 0])
            top = np.lib.stride_tricks.sliding_window_view(np.pad(x, (8, 7)), 16).max(1)
            half = np.median(top[top > .01]) / 2
            on = top > half
            flips = np.flatnonzero(on[1:] != on[:-1]) + 1
            for j in c["jumps"] if not c["name"].startswith("gate") else ():
                # Notes, unlike the gate, are not taken up in their middle: one the song lands in stays silent, up to the next.
                first = next((e for e in c["edges"] if e[0] > j), None)
                if first and not first[1]:
                    begins = next(at for at, opens in c["edges"] if at > j and opens)
                    if on[j + 1500:begins - 96].any():
                        raise RuntimeError(f"{c['name']}: a note is heard from its middle after a jump")
                    c["edges"].remove(first)
            for at, opens in c["edges"]:
                if at < 2000 or at > len(x) - 2000 or any(-200 < at - j < 1500 for j in c["jumps"]):
                    continue
                near = [f for f in flips if on[f] == opens]
                worst, n = max(worst, min(abs(f - at) for f in near)), n + 1
            if not c["name"].endswith("tempo") and not c["jumps"]:
                raise RuntimeError(f"no jump seen in {c['name']}")
        return worst <= 96 and n > 60 * len({c["name"].split("-")[0] for c in self.cases}), f"{worst / 48:.2f} ms at most over {n} edges", "<= 2 ms"

    def N8(self):
        r = self.play("N8")
        worst = -300
        for sound in ("init", "gate", "filters"):
            a, b = stereo(self.work / f"n8-{sound}-export.f32"), stereo(self.work / f"n8-{sound}-live.f32")
            n = min(len(a), len(b))
            if n < 4 * 48000 - 512 or np.abs(a).max() < .02:
                raise RuntimeError(f"{sound} is short or silent")
            worst = max(worst, db(np.abs(a[:n] - b[:n]).max()))
        return worst <= -80, f"{worst:.1f} dB, {r['late']} late blocks", "<= -80 dB"

    def N9(self):
        r = self.play("N9")
        a, b = stereo(self.work / "n9-sum.f32"), stereo(self.work / "n9-together.f32")
        gap, ratio = db(np.abs(a - b).max()), r["together"] / max(r["alone"], 1e-3)
        return gap <= -80 and .5 <= ratio <= 1.25, f"{gap:.1f} dB from the sum of the eight alone, {ratio:.2f} times their CPU", "<= -80 dB, 0.5 to 1.25"

    def N10(self):
        r = self.play("N10", 1200)
        x = stereo(self.work / "n10.f32")
        (self.work / "n10.f32").unlink()
        # The old sound fades out, then nothing is heard until the next note of the song: the change is where the
        # silence begins. A click stands out in the fourth difference, against the old sound before its fade.
        # Without a silence (a note fell right there), 0.3 s are searched. Attacks of the notes, on the beats, are not
        # clicks: a chord struck just before the change belongs to the old sound, so the search is the fade itself (12 ms).
        fade = 580
        d = np.abs(np.diff(x, 4, axis=0)).max(1)
        loud = np.abs(x).max(1) > 0
        since = np.arange(len(loud)) - np.maximum.accumulate(np.where(loud, np.arange(len(loud)), 0))
        off_beat = np.arange(len(d)) % 24000 > 960
        worst, seen, direct = -300, 0, 0
        for at in r["clicks"]:
            if at + 2 * 48000 > len(d) or at < 96000:
                continue
            silence = np.flatnonzero(since[at:at + 24000] == 48)
            if len(silence):
                end = at + silence[0] - 48
                if off_beat[end - fade:end + 4].mean() < .5:
                    continue  # hidden by the attack of a note: not measured, not counted
                here, before = (d[end - fade:end + 4] * off_beat[end - fade:end + 4]).max(), d[end - 86400:end - fade].max()
                direct += 1
            else:
                here, before = (d[at:at + 14400] * off_beat[at:at + 14400]).max(), max(d[at - 86400:at].max(), d[at + 14400:at + 96000].max())
            worst, seen = max(worst, 20 * np.log10(max(here, 1e-9) / max(before, 1e-3))), seen + 1
        kb = np.array(r["kb"])
        third = len(kb) // 3
        grown = (np.median(kb[-third // 2:]) - np.median(kb[third:third + third // 2])) / 1024
        ok = worst <= 6 and grown <= 8 and not r["faulty"] and r["sounds"] >= 80 and seen >= 250 and direct >= .9 * seen
        return ok, f"{seen} changes, {r['sounds']} sounds, clicks {worst:.1f} dB above the sound, {grown:+.1f} MB, {r['late']} late blocks", "<= 6 dB, <= +8 MB, >= 80 sounds"


    def N11(self):
        def late(x):
            """How far the notes heard are from the eighth notes of the song, in samples."""
            env = np.lib.stride_tricks.sliding_window_view(np.pad(np.abs(x[:, 0]), (8, 7)), 16).max(1)
            if env.max() < .01:
                raise RuntimeError("the second track is silent")
            on = env > env.max() / 2
            flips = np.flatnonzero(on[1:] != on[:-1]) + 1
            starts, ends = flips[on[flips]], flips[~on[flips]]
            if not 22 <= len(starts) <= 24:
                raise RuntimeError(f"{len(starts)} notes were heard instead of 24")
            return max(max(abs(f - round(f / 12000) * 12000) for f in starts), max(abs(f - (round((f - 6000) / 12000) * 12000 + 6000)) for f in ends))
        limit = "<= 2 ms"
        try:
            self.play("N11")
            gap = late(stereo(self.work / "n11.f32"))
            if gap <= 96:
                return True, f"{gap / 48:.2f} ms at most", limit
            why = f"{gap / 48:.0f} ms at most"
        except RuntimeError as e:
            why = str(e)
        # The same thing in another host: whose fault is it?
        raw = self.work / "n11-other.f32"
        code, out, err = call([ROOT / "tools/headless", Path(self.args.build_dir) / "bin/houle-host", "--plugin", next(self.folder.glob("*.vst3")), "--from", self.work / "arp-out.houle",
                               "--to", self.work / "short.houle", "--note", 105, "--seconds", 6, "--out", raw])
        if code:
            return False, f"Nova: {why}; the other host: {(err or out)[-300:]}", limit
        try:
            gap = late(stereo(raw))
        except RuntimeError as e:
            return False, f"Nova: {why}; the other host: {e}", limit
        self.other = "passed" if gap <= 96 else "failed"
        return False, f"Nova: {why}; JUCE host: {gap / 48:.2f} ms at most", limit


    def N12(self):
        limit = "<= 2 cents, <= -40 dB between notes"

        def heard(x):
            """How far each second is from what was played: in cents, and in dB for what should not be there."""
            def tone(second, hz, side, around=.5):
                start = second * 48000 + 14400
                y = x[start:start + 28800, side] * np.hanning(28800)
                spectrum = np.abs(np.fft.rfft(y, 1 << 20)) / 7200
                a, b = (int(hz * 2 ** (c / 12) * (1 << 20) / 48000) for c in (-around / 100, around / 100))
                k = a + int(np.argmax(spectrum[a:b + 1]))
                return float(spectrum[k]), k * 48000 / (1 << 20)
            low, bent, high = 220, 220 * 2 ** (341 / 8191 * 48 / 12), 440
            here = [(0, low, 0), (0, high, 0), (1, bent, 0), (1, high, 0), (2, bent, 0), (3, bent, 1)]
            gone = [(0, low, 1), (1, low, 0), (2, high, 0), (3, bent, 0), (3, high, 1)]
            level = min(tone(*t)[0] for t in here)
            if level < .02:
                raise RuntimeError(f"a note is missing ({db(level):.0f} dB)")
            return max(abs(1200 * np.log2(tone(s, hz, side, 40)[1] / hz)) for s, hz, side in here), max(db(tone(*t)[0] / level) for t in gone)
        try:
            self.play("N12")
            cents, rest = heard(stereo(self.work / "n12.f32"))
            why = f"{cents:.2f} cents, {rest:.0f} dB"
            if cents <= 2 and rest <= -40:
                return True, why, limit
        except RuntimeError as e:
            why = str(e)
        raw = self.work / "n12-other.f32"
        code, out, err = call([ROOT / "tools/headless", Path(self.args.build_dir) / "bin/houle-host", "--plugin", next(self.folder.glob("*.vst3")), "--mpe", self.work / "mpe.houle", "--seconds", 4, "--out", raw])
        if code:
            return False, f"Nova: {why}; the other host: {(err or out)[-300:]}", limit
        try:
            cents, rest = heard(stereo(raw))
        except RuntimeError as e:
            return False, f"Nova: {why}; the other host: {e}", limit
        self.other = "passed" if cents <= 2 and rest <= -40 else "failed"
        return False, f"Nova: {why}; JUCE host: {cents:.2f} cents, {rest:.0f} dB", limit


def write_midi(path, notes, ppq=960):
    ev = sorted([(round(s * ppq), 1, bytes([0x90, k, v])) for s, l, k, v in notes] + [(round((s + l) * ppq), 0, bytes([0x80, k, 64])) for s, l, k, v in notes])

    def var(n):
        b = [n & 127]
        while n := n >> 7:
            b.insert(0, n & 127 | 128)
        return bytes(b)
    t, body = 0, b"\x00\xff\x51\x03" + (500000).to_bytes(3, "big")
    for at, _, m in ev:
        body += var(at - t) + m
        t = at
    body += b"\x00\xff\x2f\x00"
    path.write_bytes(b"MThd" + (6).to_bytes(4, "big") + bytes([0, 0, 0, 1]) + ppq.to_bytes(2, "big") + b"MTrk" + len(body).to_bytes(4, "big") + body)


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--phase", type=int, default=0)
    a.add_argument("--plugin", required=True)
    a.add_argument("--build-dir", required=True)
    a.add_argument("--out", required=True)
    a.add_argument("--only")
    a = a.parse_args()
    before = subprocess.run(["git", "-C", str(NOVA), "status", "--porcelain"], capture_output=True, text=True).stdout
    nova, results = Nova(a), {}
    since = {1: 0, 2: 0, 3: 1, 4: 1, 5: 2, 6: 2, 7: 2, 8: 3, 9: 5, 10: 7, 11: 11, 12: 12}
    for n, phase in since.items():
        name = f"N{n}"
        if phase > a.phase or not hasattr(nova, name) or (a.only and a.only != name):
            continue
        try:
            nova.other = None  # set by a scenario that fails in Nova and was played in another host
            ok, value, limit = getattr(nova, name)()
            results[name] = {"state": "passed" if ok else "blocked" if nova.other == "passed" else "failed", "value": value, "limit": limit, "other_host": nova.other}
        except Exception as e:
            results[name] = {"state": "failed", "value": str(e)[:600], "limit": ""}
    after = subprocess.run(["git", "-C", str(NOVA), "status", "--porcelain"], capture_output=True, text=True).stdout
    if before != after:
        sys.exit("Nova's repository changed during the tests")
    Path(a.out).write_text(json.dumps(results, indent=1, ensure_ascii=False))


if __name__ == "__main__":
    main()
