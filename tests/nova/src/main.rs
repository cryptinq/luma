//! Drives Houle inside Nova's own engine and VST3 loader, one scenario per process.
//! houle-nova SCENARIO PLUGIN_FOLDER WORK_FOLDER; prints one line of JSON.
use nova_core::arrangement::{DeviceId, DeviceKind, TrackId, TrackKind};
use nova_core::edit;
use nova_core::notes::Note;
use nova_core::plugin::{Plugin, PluginFormat};
use nova_core::project::{Project, TickRange};
use nova_core::time::Ticks;
use nova_engine::plan::{Library, RenderOptions};
use nova_plugins::catalog::{Catalog, Entry, Scan};
use nova_plugins::rack::Rack;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::AtomicBool;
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
    let e = cat.entries().into_iter().find(|e| e.id.name == "Houle").ok_or("Houle is not in the list")?.clone();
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
    let c = edit::add_midi_clip(&mut p, track, TickRange { start: Ticks::ZERO, len: q(64.0) }).unwrap();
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
        let w = beside(&mut r, "xdotool", &["search", "--name", "Houle"])?.lines().next().ok_or("no window")?.to_string();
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
    // Mirrors tests/nova/run.py, which gives the same notes to houle-render.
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
