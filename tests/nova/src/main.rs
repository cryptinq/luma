//! Drives Luma inside Nova's own engine and VST3 loader, one scenario per process.
//! luma-nova SCENARIO PLUGIN_FOLDER WORK_FOLDER; prints one line of JSON.
use nova_core::arrangement::{DeviceId, DeviceKind, TrackId, TrackKind};
use nova_core::edit;
use nova_core::automation::{self, Envelope, ParamId, Point, Target};
use nova_core::notes::Note;
use nova_core::plugin::{Blob, Plugin, PluginFormat};
use nova_core::project::{Project, TickRange};
use nova_core::time::{TempoPoint, Ticks};
use nova_engine::plan::{Library, PlanUpdate, RenderOptions, RenderPlan};
use nova_engine::render::Renderer;
use nova_plugins::catalog::{Catalog, Entry, Scan};
use nova_plugins::instance::Gesture;
use nova_plugins::rack::{Change, Rack};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

type Res<T> = Result<T, String>;

fn q(n: f64) -> Ticks {
    Ticks((Ticks::quarters(1).0 as f64 * n).round() as i64)
}

fn scan(folder: &Path) -> Res<(Catalog, Entry)> {
    let s = Scan { folders: vec![(PluginFormat::Vst3, folder.to_path_buf())], retry: vec![] };
    let cat = Catalog::default().scan(&s, &AtomicBool::new(false), &|_, _, _| {});
    if let Some((f, w)) = cat.failures().next() {
        return Err(format!("scan failed: {} {w:?}", f.display()));
    }
    let e = cat.entries().into_iter().find(|e| e.id.name == "Luma").ok_or("Luma is not in the list")?.clone();
    Ok((cat, e))
}

struct Song {
    project: Project,
    track: TrackId,
    device: DeviceId,
}

/// One MIDI track with the instrument and a clip: (start, length, key, velocity) in quarter notes.
fn song(e: &Entry, bpm: f64, notes: &[(f64, f64, u8, u8)]) -> Song {
    let mut p = Project::default();
    p.tempo.bpm = bpm;
    let track = edit::add_track(&mut p, TrackKind::Midi, None);
    let device = edit::insert_device(&mut p, track, 0, DeviceKind::Plugin(Box::new(Plugin::new(e.id.clone(), e.instrument)))).unwrap();
    let c = edit::add_midi_clip(&mut p, track, TickRange { start: Ticks::ZERO, len: q(notes.iter().map(|n| n.0 + n.1).fold(64.0, f64::max)) }).unwrap();
    edit::edit_midi(&mut p, c, |m| m.put(notes.iter().map(|&(s, l, k, v)| Note::new(k, q(s), q(l), v))));
    Song { project: p, track, device }
}

fn load(s: &Song, cat: &Catalog, rate: u32, offline: bool) -> Res<Rack> {
    let mut r = Rack::default();
    r.sync(&s.project, cat, rate);
    if let Some(t) = r.trouble(s.device) {
        return Err(format!("not loaded: {t:?}"));
    }
    r.configure(rate, offline)?;
    Ok(r)
}

fn render(s: &Song, rack: &Rack, rate: u32, block: usize, seconds: f64) -> Vec<f32> {
    let lib = Library { rate, hosted: rack.hosted().clone(), bases: rack.bases(&s.project), ..Default::default() };
    nova_engine::offline::render_with(&s.project, &lib, RenderOptions::default(), block, Ticks::ZERO, (seconds * f64::from(rate)) as usize)
}

fn write(path: PathBuf, x: &[f32]) -> Res<()> {
    let bytes: Vec<u8> = x.iter().flat_map(|v| v.to_le_bytes()).collect();
    std::fs::write(path, bytes).map_err(|e| e.to_string())
}

/// Resident memory, in kilobytes.
fn memory() -> f64 {
    let s = std::fs::read_to_string("/proc/self/statm").unwrap_or_default();
    s.split(' ').nth(1).and_then(|v| v.parse::<f64>().ok()).unwrap_or(0.0) * 4.0
}

fn poll_for(rack: &mut Rack, d: Duration) {
    let t = Instant::now();
    while t.elapsed() < d {
        rack.poll();
        std::thread::sleep(Duration::from_millis(8));
    }
}

/// Runs a program while the plug-in's window keeps living.
fn beside(rack: &mut Rack, cmd: &str, args: &[&str]) -> Res<String> {
    let mut c = Command::new(cmd).args(args).stdout(std::process::Stdio::piped()).spawn().map_err(|e| format!("{cmd}: {e}"))?;
    while c.try_wait().map_err(|e| e.to_string())?.is_none() {
        rack.poll();
        std::thread::sleep(Duration::from_millis(4));
    }
    let o = c.wait_with_output().map_err(|e| e.to_string())?;
    Ok(String::from_utf8_lossy(&o.stdout).trim().to_string())
}

fn geometry(rack: &mut Rack, w: &str) -> Res<(i32, i32)> {
    let g = beside(rack, "xdotool", &["getwindowgeometry", "--shell", w])?;
    let get = |k: &str| g.lines().find_map(|l| l.strip_prefix(k)).and_then(|v| v.parse().ok());
    get("WIDTH=").zip(get("HEIGHT=")).ok_or(format!("no geometry: {g}"))
}

fn n1(folder: &Path) -> Res<String> {
    let (cat, e) = scan(folder)?;
    let s = song(&e, 120.0, &[]);
    let r = load(&s, &cat, 48_000, false)?;
    let ok = e.instrument && e.categories.iter().any(|c| c == "Synth");
    let n = r.get(s.device).ok_or("no instance")?.params().len();
    Ok(format!(r#"{{"ok":{ok},"name":"{}","instrument":{},"categories":{:?},"params":{n}}}"#, e.id.name, e.instrument, e.categories))
}

fn n2(folder: &Path, work: &Path) -> Res<String> {
    let (cat, e) = scan(folder)?;
    let s = song(&e, 120.0, &[]);
    let mut r = load(&s, &cat, 48_000, false)?;
    let (mut early, mut resized) = (0.0, 0);
    let shot = work.join("n2.png");
    for i in 0..20 {
        r.get_mut(s.device).ok_or("no instance")?.open_editor(1.0, None)?;
        poll_for(&mut r, Duration::from_millis(250));
        let w = beside(&mut r, "xdotool", &["search", "--name", "Luma"])?.lines().next().ok_or("no window")?.to_string();
        let (x, y) = geometry(&mut r, &w)?;
        if i == 0 {
            beside(&mut r, "import", &["-window", &w, shot.to_str().unwrap()])?;
        }
        // Pulls the plug-in's own corner, towards the inside then towards the outside.
        let d = if i % 2 == 0 { -150 } else { 120 };
        let (cx, cy, ex, ey) = ((x - 4).to_string(), (y - 4).to_string(), (x - 4 + d).to_string(), (y - 4 + d * y / x).to_string());
        let args = ["mousemove", "--window", &w, &cx, &cy, "sleep", "0.05", "mousedown", "1", "sleep", "0.05", "mousemove", "--window", &w, &ex, &ey, "sleep", "0.1", "mouseup", "1"];
        beside(&mut r, "xdotool", &args)?;
        poll_for(&mut r, Duration::from_millis(100));
        let now = geometry(&mut r, &w)?;
        eprintln!("cycle {i}: {x}x{y} -> {now:?}");
        resized += i32::from(now != (x, y));
        r.get_mut(s.device).unwrap().close_editor();
        poll_for(&mut r, Duration::from_millis(50));
        if i == 7 {
            early = memory();
        }
    }
    Ok(format!(r#"{{"resized":{resized},"growth_kb":{},"shot":{shot:?}}}"#, memory() - early))
}

fn n3(folder: &Path, work: &Path) -> Res<String> {
    let (cat, e) = scan(folder)?;
    // Mirrors tests/nova/run.py, which gives the same notes to luma-render.
    let s = song(&e, 120.0, &[(0.0, 1.0, 57, 100), (1.0, 0.5, 60, 80), (1.5, 0.5, 64, 60), (2.0, 2.0, 45, 110), (3.0, 1.5, 69, 90), (5.0, 1.0, 72, 127)]);
    for (rate, block) in [(48_000, 512), (44_100, 128)] {
        let r = load(&s, &cat, rate, true)?;
        write(work.join(format!("n3-{rate}.f32")), &render(&s, &r, rate, block, 4.0))?;
    }
    Ok("{}".into())
}

fn n4(folder: &Path, work: &Path) -> Res<String> {
    let (cat, e) = scan(folder)?;
    let s = song(&e, 120.0, &[(0.0, 4.0, 57, 100)]);
    // The project stays open: the same instance goes through every rate.
    let mut r = load(&s, &cat, 48_000, false)?;
    let mut names = vec![];
    for rate in [48_000, 44_100, 96_000, 192_000, 48_000] {
        r.sync(&s.project, &cat, rate);
        r.configure(rate, false)?;
        for block in [1, 17, 64, 512, 4096] {
            let n = format!("n4-{}-{rate}-{block}.f32", names.len());
            write(work.join(&n), &render(&s, &r, rate, block, 2.5))?;
            names.push(format!(r#"["{n}",{rate}]"#));
        }
        if r.get(s.device).unwrap().faulty() {
            return Err(format!("invalid samples at {rate} Hz"));
        }
    }
    Ok(format!(r#"{{"files":[{}]}}"#, names.join(",")))
}

/// Gives the instrument a state written by luma-render.
fn give(s: &mut Song, file: &Path) -> Res<()> {
    let bytes = std::fs::read(file).map_err(|e| format!("{}: {e}", file.display()))?;
    edit::device_mut(&mut s.project, s.device).unwrap().plugin_mut().unwrap().now.state = Some(Blob(bytes.into()));
    Ok(())
}

fn param(rack: &Rack, d: DeviceId, name: &str) -> Res<u32> {
    rack.get(d).and_then(|i| i.params().iter().find(|p| p.name == name).map(|p| p.id)).ok_or(format!("no parameter {name}"))
}

const PHRASE: [(f64, f64, u8, u8); 5] = [(0.0, 1.0, 45, 100), (1.0, 2.0, 57, 70), (1.5, 1.0, 64, 120), (3.0, 0.5, 72, 40), (3.5, 2.0, 52, 90)];

fn values(rack: &Rack, d: DeviceId) -> Vec<f64> {
    let i = rack.get(d).unwrap();
    i.params().iter().map(|p| i.value(p.id)).collect()
}

/// Two processes: the first one saves the project and quits, the second one opens it.
fn n5(folder: &Path, work: &Path, second: bool) -> Res<String> {
    let (cat, e) = scan(folder)?;
    let file = work.join("n5.nova");
    let dump = |rack: &Rack, d| -> Vec<f32> { values(rack, d).iter().map(|v| *v as f32).collect() };
    if !second {
        let mut s = song(&e, 111.0, &PHRASE);
        give(&mut s, &work.join("everything.luma"))?;
        let mut r = load(&s, &cat, 48_000, true)?;
        // Moved from the host's side, on top of the state.
        let k = param(&r, s.device, "Osc A Unison Width")?;
        r.get_mut(s.device).unwrap().set(k, 0.31);
        render(&s, &r, 48_000, 512, 0.2);
        r.poll();
        s.project = r.stamp(&s.project);
        nova_project::save(&s.project, &file).map_err(|e| e.to_string())?;
        let r = load(&s, &cat, 48_000, true)?;
        write(work.join("n5-before.f32"), &render(&s, &r, 48_000, 512, 4.0))?;
        write(work.join("n5-values-before.f32"), &dump(&r, s.device))?;
        return Ok("{}".into());
    }
    let project = nova_project::load(&file).map_err(|e| e.to_string())?;
    let track = project.tracks.first().ok_or("no track")?.id;
    let device = project.track(track).and_then(|t| t.devices().first().map(|d| d.id)).ok_or("no device")?;
    let s = Song { project, track, device };
    let r = load(&s, &cat, 48_000, true)?;
    let width = r.get(device).unwrap().value(param(&r, device, "Osc A Unison Width")?);
    write(work.join("n5-after.f32"), &render(&s, &r, 48_000, 512, 4.0))?;
    write(work.join("n5-values-after.f32"), &dump(&r, device))?;
    Ok(format!(r#"{{"width":{width},"tracks":{}}}"#, usize::from(s.track == track)))
}

/// Reads automation of a macro and of a control, then records a gesture made in the window.
fn n6(folder: &Path, work: &Path) -> Res<String> {
    let (cat, e) = scan(folder)?;
    let ramp = |from: f64, to: f64| Envelope::new(vec![Point::new(Ticks::ZERO, from), Point::new(q(8.0), to)], false);
    let mut out = vec![];
    for (name, sound) in [("Macro 1", "macro.luma"), ("Osc A Level", "init.luma")] {
        let mut s = song(&e, 120.0, &[(0.0, 8.0, 81, 127)]);
        give(&mut s, &work.join(sound))?;
        let mut r = load(&s, &cat, 48_000, true)?;
        let k = param(&r, s.device, name)?;
        automation::set_envelope(&mut s.project, s.track, ParamId::Device(s.device, k), ramp(0.0, 0.8));
        r.sync(&s.project, &cat, 48_000);
        r.get_mut(s.device).unwrap().open_editor(1.0, None)?;
        poll_for(&mut r, Duration::from_millis(300));
        let w = beside(&mut r, "xdotool", &["search", "--name", "Luma"])?.lines().next().ok_or("no window")?.to_string();
        let f = |n: &str| work.join(format!("n6-{}-{n}", out.len()));
        beside(&mut r, "import", &["-window", &w, f("before.png").to_str().unwrap()])?;
        write(f("audio.f32"), &render(&s, &r, 48_000, 512, 4.0))?;
        poll_for(&mut r, Duration::from_millis(300));
        beside(&mut r, "import", &["-window", &w, f("after.png").to_str().unwrap()])?;
        out.push(r.get(s.device).unwrap().value(k));
        r.close_editors();
    }
    // The knob of Macro 1, pulled by hand while recording.
    let mut s = song(&e, 120.0, &[(0.0, 8.0, 81, 127)]);
    give(&mut s, &work.join("macro.luma"))?;
    let mut r = load(&s, &cat, 48_000, false)?;
    let k = param(&r, s.device, "Macro 1")?;
    r.get_mut(s.device).unwrap().open_editor(1.0, None)?;
    poll_for(&mut r, Duration::from_millis(300));
    let w = beside(&mut r, "xdotool", &["search", "--name", "Luma"])?.lines().next().ok_or("no window")?.to_string();
    let mut c = Command::new("xdotool");
    c.args(["mousemove", "--window", &w, "44", "605", "mousedown", "1"]);
    for i in 1..=30 {
        c.args(["sleep", "0.02", "mousemove", "--window", &w, "44", &(605 - i * 4).to_string()]);
    }
    let mut hand = c.args(["mouseup", "1"]).spawn().map_err(|e| e.to_string())?;
    let (start, mut points, mut begun, mut ended) = (Instant::now(), vec![], false, false);
    while !ended && start.elapsed() < Duration::from_secs(10) {
        for g in r.poll() {
            match g {
                Change::Gesture(d, Gesture::Begin(i)) if d == s.device && i == k => begun = true,
                Change::Gesture(d, Gesture::Value(i, v)) if d == s.device && i == k => points.push(Point::new(q(start.elapsed().as_secs_f64() * 2.0), v)),
                Change::Gesture(d, Gesture::End(i)) if d == s.device && i == k => ended = true,
                _ => {}
            }
        }
        std::thread::sleep(Duration::from_millis(2));
    }
    let _ = hand.wait();
    r.close_editors();
    let last = points.last().map_or(0.0, |p| p.value);
    let len = q(start.elapsed().as_secs_f64() * 2.0);
    automation::write_take(&mut s.project, Target { track: s.track, param: ParamId::Device(s.device, k), stepped: false, base: Some(0.0) },
        TickRange { start: Ticks::ZERO, len }, &points, 0.0);
    r.sync(&s.project, &cat, 48_000);
    r.configure(48_000, true)?;
    write(work.join("n6-written.f32"), &render(&s, &r, 48_000, 512, 4.0))?;
    Ok(format!(r#"{{"values":{out:?},"begun":{begun},"ended":{ended},"points":{},"last":{last}}}"#, points.len()))
}

/// The gate of the test sound opens on every eighth note of the song, and its arpeggiator and its clip play
/// one for the first half of it: gives where they should.
fn n7(folder: &Path, work: &Path) -> Res<String> {
    let (cat, e) = scan(folder)?;
    let mut s = song(&e, 120.0, &[(0.0, 64.0, 105, 127)]);
    s.project.tempo.points = vec![TempoPoint { at: Ticks::ZERO, bpm: 90.0 }, TempoPoint { at: q(8.0), bpm: 170.0 }, TempoPoint { at: q(12.0), bpm: 170.0 }];
    // Off the beat on purpose, and jumps fall while the gate is closed.
    s.project.loop_brace = TickRange { start: q(2.4), len: q(3.5) };
    let mut out = vec![];
    let cases = [("tempo", false, false), ("loop", true, false), ("jump", false, true)];
    for (sound, (case, looped, jump)) in ["gate", "arp", "clip"].iter().filter(|x| work.join(format!("{x}.luma")).exists()).flat_map(|x| cases.map(|c| (*x, c))) {
        let name = format!("{sound}-{case}");
        give(&mut s, &work.join(format!("{sound}.luma")))?;
        s.project.loop_on = looped;
        let r = load(&s, &cat, 48_000, true)?;
        let lib = Library { rate: 48_000, hosted: r.hosted().clone(), bases: r.bases(&s.project), ..Default::default() };
        let mut player = Renderer::new(PlanUpdate::fresh(RenderPlan::compile_with(&s.project, 48_000, &lib, RenderOptions::default())));
        player.play(Ticks::ZERO);
        let at = |beats: f64| s.project.tempo.sample_at(q(beats), 48_000);
        let (mut pcm, mut edges, mut jumps) = (vec![], vec![], vec![]);
        const BLOCK: usize = 64;
        let mut before = player.song_sample();
        for b in 0..(8 * 48_000 / BLOCK) {
            if jump && b == 2000 {
                player.jump(player.position(), q(9.15));
            }
            let mut buf = vec![0.0f32; BLOCK * 2];
            let from = player.song_sample();
            player.process(&mut buf, 2);
            pcm.extend_from_slice(&buf);
            let to = player.song_sample();
            let start = pcm.len() / 2 - BLOCK;
            if from != before || to - from != BLOCK as i64 {
                jumps.push(start);
                before = to;
                continue;
            }
            before = to;
            for k in 0..256 {
                let x = at(f64::from(k) * 0.25);
                if x > from && x <= to {
                    edges.push(format!("[{},{}]", start as i64 + x - from, k % 2 == 0));
                }
            }
        }
        write(work.join(format!("n7-{name}.f32")), &pcm)?;
        out.push(format!(r#"{{"name":"{name}","edges":[{}],"jumps":{jumps:?}}}"#, edges.join(",")));
    }
    Ok(format!(r#"{{"cases":[{}]}}"#, out.join(",")))
}

/// The arpeggiator of a silent track plays the instrument of another one, which listens to it.
fn n11(folder: &Path, work: &Path) -> Res<String> {
    use nova_core::mixer::{MidiSource, Monitor};
    let (cat, e) = scan(folder)?;
    let mut s = song(&e, 120.0, &[(0.0, 64.0, 105, 127)]);
    give(&mut s, &work.join("arp-out.luma"))?;
    let other = edit::add_track(&mut s.project, TrackKind::Midi, None);
    let device = edit::insert_device(&mut s.project, other, 0, DeviceKind::Plugin(Box::new(Plugin::new(e.id.clone(), e.instrument)))).unwrap();
    let bytes = std::fs::read(work.join("short.luma")).map_err(|e| e.to_string())?;
    edit::device_mut(&mut s.project, device).unwrap().plugin_mut().unwrap().now.state = Some(Blob(bytes.into()));
    let t = std::sync::Arc::make_mut(s.project.tracks.iter_mut().find(|t| t.id == other).ok_or("no second track")?);
    t.midi.input = MidiSource::Plugin(s.track); // what the plug-in plays, not what its clip holds
    t.routing.monitor = Monitor::In;
    let r = load(&s, &cat, 48_000, true)?;
    write(work.join("n11.f32"), &render(&s, &r, 48_000, 512, 6.0))?;
    Ok("{}".into())
}

/// Two notes on their own channels, played live; then one is bent, the other loses its pressure, and
/// the first one goes to the other side. One second each. Mirrored by tools/host.
fn n12(folder: &Path, work: &Path) -> Res<String> {
    use nova_core::midi::Message;
    use nova_core::mixer::Monitor;
    use nova_engine::live::{LiveEvent, Source};
    let (cat, e) = scan(folder)?;
    let mut s = song(&e, 120.0, &[]);
    give(&mut s, &work.join("mpe.luma"))?;
    edit::device_mut(&mut s.project, s.device).unwrap().plugin_mut().unwrap().mpe = true;
    let t = std::sync::Arc::make_mut(s.project.tracks.iter_mut().find(|t| t.id == s.track).ok_or("no track")?);
    t.mixer.arm = true;
    t.routing.monitor = Monitor::In;
    let r = load(&s, &cat, 48_000, true)?;
    let lib = Library { rate: 48_000, hosted: r.hosted().clone(), bases: r.bases(&s.project), ..Default::default() };
    let mut player = Renderer::new(PlanUpdate::fresh(RenderPlan::compile_with(&s.project, 48_000, &lib, RenderOptions::default())));
    let cc = |value| Message::Control { controller: 74, value };
    let events = [
        (0, 1, Message::Bend(8192)),
        (0, 1, cc(0)),
        (0, 1, Message::On { key: 57, velocity: 100 }),
        (0, 1, Message::Pressure(127)),
        (0, 2, Message::Bend(8192)),
        (0, 2, cc(0)),
        (0, 2, Message::On { key: 69, velocity: 100 }),
        (0, 2, Message::Pressure(127)),
        (48_000, 1, Message::Bend(8192 + 341)), // two semitones out of 48
        (96_000, 2, Message::Pressure(0)),
        (144_000, 1, cc(127)),
    ];
    let mut pcm = vec![];
    while pcm.len() < 2 * 4 * 48_000 {
        let at = pcm.len() / 2;
        for (_, channel, message) in events.iter().filter(|x| (at..at + 480).contains(&x.0)) {
            player.play_live(0, LiveEvent { from: Source::Computer, at: None, channel: *channel, message: *message });
        }
        let mut buf = [0.0f32; 960];
        player.process(&mut buf, 2);
        pcm.extend_from_slice(&buf);
    }
    write(work.join("n12.f32"), &pcm)?;
    Ok("{}".into())
}

/// Real time: a thread of its own, on the clock, with blocks of uneven sizes, while the main thread
/// serves the plug-in and its open window. Export: Nova's offline rendering.
fn n8(folder: &Path, work: &Path) -> Res<String> {
    let (cat, e) = scan(folder)?;
    const RATE: u32 = 48_000;
    let mut late = 0;
    for sound in ["init", "gate", "filters"] {
        let mut s = song(&e, 120.0, &PHRASE);
        give(&mut s, &work.join(format!("{sound}.luma")))?;
        let r = load(&s, &cat, RATE, true)?;
        write(work.join(format!("n8-{sound}-export.f32")), &render(&s, &r, RATE, 512, 4.0))?;
        drop(r);

        let mut r = load(&s, &cat, RATE, false)?;
        r.get_mut(s.device).ok_or("no instance")?.open_editor(1.0, None)?;
        poll_for(&mut r, Duration::from_millis(300));
        let lib = Library { rate: RATE, hosted: r.hosted().clone(), bases: r.bases(&s.project), ..Default::default() };
        let mut player = Renderer::new(PlanUpdate::fresh(RenderPlan::compile_with(&s.project, RATE, &lib, RenderOptions::default())));
        player.play(Ticks::ZERO);
        let audio = std::thread::spawn(move || {
            let (mut pcm, mut late, start) = (vec![], 0, Instant::now());
            for n in [256usize, 64, 480, 512, 96, 441].into_iter().cycle() {
                if pcm.len() >= 2 * 4 * RATE as usize {
                    break;
                }
                let mut buf = vec![0.0f32; n * 2];
                player.process(&mut buf, 2);
                pcm.extend_from_slice(&buf);
                let due = Duration::from_secs_f64(pcm.len() as f64 / 2.0 / f64::from(RATE));
                match due.checked_sub(start.elapsed()) {
                    Some(d) => std::thread::sleep(d),
                    None => late += 1,
                }
            }
            (pcm, late)
        });
        while !audio.is_finished() {
            r.poll();
            std::thread::sleep(Duration::from_millis(8));
        }
        let (pcm, l) = audio.join().map_err(|_| "the audio thread stopped")?;
        late += l;
        r.get_mut(s.device).unwrap().close_editor();
        write(work.join(format!("n8-{sound}-live.f32")), &pcm)?;
    }
    Ok(format!(r#"{{"late":{late}}}"#))
}

/// Processor time of this program, in seconds.
fn cpu() -> f64 {
    let s = std::fs::read_to_string("/proc/self/stat").unwrap_or_default();
    let f: Vec<&str> = s.rsplit(") ").next().unwrap_or("").split(' ').collect();
    [11, 12].iter().filter_map(|&i| f.get(i).and_then(|v| v.parse::<f64>().ok())).sum::<f64>() / 100.0
}

/// Eight instances with their own sounds and notes: alone one after the other, then all together.
/// Eight sounds at full level go over 0 dB, where the export of Nova clips: that is not what is measured.
fn quieter(p: &mut Project) {
    for t in &mut p.tracks {
        std::sync::Arc::make_mut(t).mixer.volume_db = -18.0;
    }
}

fn n9(folder: &Path, work: &Path) -> Res<String> {
    let (cat, e) = scan(folder)?;
    const SOUNDS: [&str; 8] = ["init", "gate", "filters", "everything", "effects", "filters", "effects", "init"];
    let notes = |i: usize| -> Vec<(f64, f64, u8, u8)> { PHRASE.iter().map(|&(s, l, k, v)| (s + i as f64 * 0.13, l, k + i as u8, v)).collect() };
    let (mut alone, mut sum) = (0.0, vec![]);
    for (i, sound) in SOUNDS.iter().enumerate() {
        let mut s = song(&e, 120.0, &notes(i));
        quieter(&mut s.project);
        give(&mut s, &work.join(format!("{sound}.luma")))?;
        let r = load(&s, &cat, 48_000, true)?;
        let t = cpu();
        let x = render(&s, &r, 48_000, 256, 8.0);
        alone += cpu() - t;
        if x.iter().fold(0.0f32, |m, v| m.max(v.abs())) < 0.001 {
            return Err(format!("{sound} is silent"));
        }
        sum.resize(x.len(), 0.0f32);
        sum.iter_mut().zip(&x).for_each(|(a, b)| *a += b);
    }
    let mut s = song(&e, 120.0, &notes(0));
    let mut devices = vec![s.device];
    for i in 1..SOUNDS.len() {
        let track = edit::add_track(&mut s.project, TrackKind::Midi, None);
        devices.push(edit::insert_device(&mut s.project, track, 0, DeviceKind::Plugin(Box::new(Plugin::new(e.id.clone(), e.instrument)))).unwrap());
        let c = edit::add_midi_clip(&mut s.project, track, TickRange { start: Ticks::ZERO, len: q(64.0) }).unwrap();
        edit::edit_midi(&mut s.project, c, |m| m.put(notes(i).iter().map(|&(s, l, k, v)| Note::new(k, q(s), q(l), v))));
    }
    quieter(&mut s.project);
    for (d, sound) in devices.iter().zip(SOUNDS) {
        s.device = *d;
        give(&mut s, &work.join(format!("{sound}.luma")))?;
    }
    let r = load(&s, &cat, 48_000, true)?;
    if let Some(t) = devices.iter().find_map(|d| r.trouble(*d)) {
        return Err(format!("not loaded: {t:?}"));
    }
    let t = cpu();
    let x = render(&s, &r, 48_000, 256, 8.0);
    let together = cpu() - t;
    write(work.join("n9-sum.f32"), &sum)?;
    write(work.join("n9-together.f32"), &x)?;
    Ok(format!(r#"{{"alone":{alone},"together":{together}}}"#))
}

/// The name of the sound, as it is written in the state that Nova saves.
fn sound_name(r: &Rack, s: &Song) -> Option<String> {
    let mut p = r.stamp(&s.project);
    let state = edit::device_mut(&mut p, s.device)?.plugin_mut()?.now.state.clone()?;
    let text = String::from_utf8_lossy(&state.0[..state.0.len().min(4000)]).into_owned();
    let rest = &text[text.find("\"name\"")? + 6..];
    rest.split('"').nth(1).map(str::to_string)
}

/// Ten minutes of playback on the clock, while the mouse clicks on the arrow that brings the next preset.
fn n10(folder: &Path, work: &Path) -> Res<String> {
    let (cat, e) = scan(folder)?;
    const RATE: usize = 48_000;
    const SECONDS: usize = 600;
    let mut notes = vec![];
    for i in 0..SECONDS {
        let t = i as f64 * 2.0;
        let root = [45, 41, 48, 43][i / 4 % 4];
        notes.push((t, 0.9, root, 100));
        notes.push((t + 1.0, 0.9, root + 12, 80));
        if i % 4 == 0 {
            notes.extend([15, 19, 22].map(|k| (t, 7.5, root + k, 70)));
        }
    }
    let mut s = song(&e, 120.0, &notes);
    quieter(&mut s.project);
    let mut r = load(&s, &cat, RATE as u32, false)?;
    r.get_mut(s.device).ok_or("no instance")?.open_editor(1.0, None)?;
    poll_for(&mut r, Duration::from_millis(500));
    let w = beside(&mut r, "xdotool", &["search", "--name", "Luma"])?.lines().next().ok_or("no window")?.to_string();
    let lib = Library { rate: RATE as u32, hosted: r.hosted().clone(), bases: r.bases(&s.project), ..Default::default() };
    let mut player = Renderer::new(PlanUpdate::fresh(RenderPlan::compile_with(&s.project, RATE as u32, &lib, RenderOptions::default())));
    player.play(Ticks::ZERO);
    let played = Arc::new(AtomicUsize::new(0));
    let count = played.clone();
    let audio = std::thread::spawn(move || {
        let mut pcm: Vec<f32> = Vec::with_capacity(2 * RATE * SECONDS + 4096);
        let (mut late, start) = (0, Instant::now());
        while pcm.len() < 2 * RATE * SECONDS {
            let mut buf = [0.0f32; 1024];
            player.process(&mut buf, 2);
            pcm.extend_from_slice(&buf);
            count.store(pcm.len() / 2, Ordering::Relaxed);
            let due = Duration::from_secs_f64(pcm.len() as f64 / 2.0 / RATE as f64);
            match due.checked_sub(start.elapsed()) {
                Some(d) => std::thread::sleep(d),
                None => late += 1,
            }
        }
        (pcm, late)
    });
    let (mut clicks, mut names, mut kb) = (vec![], std::collections::BTreeSet::new(), vec![]);
    while !audio.is_finished() {
        // Off the beat, each time at another place.
        poll_for(&mut r, Duration::from_millis(1500 + clicks.len() as u64 * 37 % 400));
        if audio.is_finished() {
            break;
        }
        clicks.push(played.load(Ordering::Relaxed));
        beside(&mut r, "xdotool", &["mousemove", "--window", &w, "778", "24", "click", "1"])?;
        poll_for(&mut r, Duration::from_millis(250));
        names.insert(sound_name(&r, &s).unwrap_or_default());
        kb.push(memory() - played.load(Ordering::Relaxed) as f64 * 8.0 / 1024.0); // without the recording itself
    }
    let (pcm, late) = audio.join().map_err(|_| "the audio thread stopped")?;
    let faulty = r.get(s.device).unwrap().faulty();
    r.close_editors();
    write(work.join("n10.f32"), &pcm)?;
    Ok(format!(r#"{{"late":{late},"faulty":{faulty},"clicks":{clicks:?},"sounds":{},"kb":{kb:?}}}"#, names.len()))
}

fn main() -> std::process::ExitCode {
    if let Some(c) = nova_plugins::catalog::run_probe() {
        return c; // the scan starts this program again to examine a plug-in
    }
    let a: Vec<String> = std::env::args().collect();
    let (what, folder, work) = (a[1].as_str(), Path::new(&a[2]), Path::new(&a[3]));
    let out = match what {
        "N1" => n1(folder),
        "N2" => n2(folder, work),
        "N3" => n3(folder, work),
        "N4" => n4(folder, work),
        "N5" => n5(folder, work, false),
        "N5-reopened" => n5(folder, work, true),
        "N6" => n6(folder, work),
        "N7" => n7(folder, work),
        "N11" => n11(folder, work),
        "N12" => n12(folder, work),
        "N8" => n8(folder, work),
        "N9" => n9(folder, work),
        "N10" => n10(folder, work),
        _ => Err("unknown scenario".into()),
    };
    match out {
        Ok(json) => {
            println!("{json}");
            0.into()
        }
        Err(e) => {
            println!("{{\"error\":{e:?}}}");
            1.into()
        }
    }
}
