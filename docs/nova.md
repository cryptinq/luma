# Nova : compiler, lancer, piloter, limites

Lu au commit `e70e4a1` (22/12/2026) ; l'arbre avait en plus des changements non commités de `docs/plan.md`, `docs/a-tester.md` et `.gitignore`. **Une autre session travaille sur Nova : les lignes citées peuvent bouger.** Relire `git -C … log -1` avant d'utiliser ce document.

Les chemins partent de `/mnt/data/dev/apps/nova`. `VH` = `vendor/vst3-host/src`.

## 0. Ce qui a été exécuté, ce qui a seulement été lu

**Exécuté** (avant la consigne de ne plus rien lancer tant que la session Nova n'est pas finie), avec `HOME`, `XDG_*` et `TMPDIR` redirigés, binaire du 22/12 à 15:17 :

- `nova-cli` sans argument : affiche l'usage.
- `nova-cli new a.nova --bpm 100 --metronome`, puis deux `render --rate 44100 --bars 2`, l'un avec `--block 64`, l'autre avec `--block 1000` : WAV identiques à l'octet (métronome seul, aucun plugin).
- `zstd -dc a.nova` : JSON lisible, `schema_version` 1.
- `nova-cli plugins` : « 0 plug-ins » (aucun VST3 installé), catalogue écrit dans le `XDG_CACHE_HOME` redirigé, rien ailleurs.
- `cargo build --offline` d'une crate externe avec dépendances par chemin et `CARGO_TARGET_DIR` séparé : `nova-core`, `nova-dsp`, `nova-project` et `vst3-host` ont compilé ; **interrompu pendant `nova-engine`**, donc aucun binaire et aucune preuve que la crate complète compile.

**Tout le reste est lu, pas exécuté.** En particulier : aucun VST3 n'a été chargé dans Nova, aucun éditeur ouvert, l'application n'a pas été lancée.

## 1. Compiler et lancer

Rust 1.100 (`rust-toolchain.toml:2`), édition 2024. Licence GPL-3.0-or-later (`Cargo.toml:11`) : un programme lié à Nova reste dans `tests/nova/` et n'est jamais livré avec le plugin.

```sh
# Ne pas lancer tant que la session Nova est active.
export CARGO_TARGET_DIR=/mnt/data/dev/vst/luma/.cache/nova-target
cd /mnt/data/dev/apps/nova
NOVA_MEMORY_MAX=6G tools/contained cargo build --locked --release -p nova-cli -p nova-app
```

- `tools/contained` place la commande dans son propre cgroup systemd (`MemoryMax`, 8G par défaut, sans swap). Sans session systemd utilisateur, il la lance **sans limite**. Il évite que `systemd-oomd` tue le terminal.
- `--locked` empêche de réécrire `Cargo.lock`. Ne pas utiliser `cargo xtask` : `snap` et `package` écrivent dans l'arbre.
- Compiler avant de changer `HOME` : rustup et cargo en dépendent.

Isolement, obligatoire à chaque lancement :

```sh
T=/mnt/data/dev/vst/luma/.cache/nova-run; mkdir -p $T/{home,cfg,cache,data,tmp,proj}
env HOME=$T/home XDG_CONFIG_HOME=$T/cfg XDG_CACHE_HOME=$T/cache XDG_DATA_HOME=$T/data TMPDIR=$T/tmp \
    nova $T/proj/essai.nova
```

| Donnée | Emplacement | Preuve |
|---|---|---|
| Réglages (`settings`, `plugins`, `places`, `midi`, `browser.json`) | `$XDG_CONFIG_HOME/nova` | `crates/nova-ui/src/plugins.rs:51-60` |
| Catalogue de plugins | `$XDG_CACHE_HOME/nova/plugins.json` | `crates/nova-plugins/src/catalog.rs:58-68` |
| Analyses, prises non sauvées, index | `ProjectDirs` : `XDG_CACHE_HOME`, `XDG_DATA_HOME` | `crates/nova-io/src/decode.rs:163-175` |
| User Library | dossier Musique de l'utilisateur, déduit de `HOME` et de la config XDG | `crates/nova-ui/src/places.rs:29-33` |
| Rapports de scan et de banc | `TMPDIR` | `catalog.rs:208-209`, `crates/nova-cli/src/plugins.rs:151` |

Garder `XDG_RUNTIME_DIR` (PipeWire, Wayland). L'application prend un seul argument, le projet (`crates/nova-app/src/main.rs:27`). Enregistrer un projet crée aussi des sauvegardes à côté de lui (`crates/nova-project/src/folder.rs:131`). Le son passe par JACK : `pw-jack nova …` d'après `docs/a-tester.md`.

## 2. Scan et chargement d'un VST3

- **Dossiers** : `/usr/lib/vst3`, `/usr/local/lib/vst3`, `$HOME/.vst3` (`VH/discovery.rs:335-341`), plus un dossier au choix. Recherche sur 4 niveaux, sans entrer dans les bundles (`catalog.rs:90-105`).
- **Hors processus** : l'exécutable se relance avec `--probe-plugin VST3 <bundle> <rapport>`, délai 30 s (`catalog.rs:15-16`, `203-238`). Plantage, délai et erreur sont mémorisés comme `Failure`. L'examen crée une instance de la première classe (`catalog.rs:259-261`).
- **Conséquence pour nous** : un programme externe doit appeler `nova_plugins::catalog::run_probe()` en première ligne de `main`, sinon le scan le relance en boucle comme programme normal.
- **Cache** : un fichier inchangé (date, taille) n'est pas réexaminé, échecs compris (`catalog.rs:171-179`). Utiliser `--rescan` après un échec.

Viser un seul bundle : mettre `Luma.vst3` (ou un lien) seul dans un dossier et donner **le dossier parent**.

```sh
nova-cli plugins --folder $T/vst3 --rescan --only Luma
```

`--folder` **s'ajoute** aux dossiers système (`crates/nova-cli/src/plugins.rs:35-38`) ; redirigé, `HOME` écarte `~/.vst3`. Dans l'application : `cfg/nova/plugins.json` avec `{"vst3_folder": "…", "system_folders": false}` (`crates/nova-ui/src/plugins.rs:25-35`). Depuis Rust : `Scan { folders: vec![(PluginFormat::Vst3, dossier)], retry: vec![] }`.

**Nom et catégorie** : `catalog::Entry { id: PluginId { format, uid, name, vendor }, path, version, instrument, categories }`. `instrument` est vrai si `subCategories` contient exactement `Instrument` ; `categories` garde le reste, sans `Fx` ni `Instrument` (`catalog.rs:264-277`). `Instrument|Synth` donne donc `instrument = true`, `categories = ["Synth"]`. La CLI n'affiche pas `categories` (`nova-cli/src/plugins.rs:99-102`) : lire `plugins.json` ou `Entry`.

**Chargement** : dans le processus de Nova, pas isolé. Bloc maximal fixe `CHUNK = 512` (`crates/nova-plugins/src/vst3.rs:244`, `crates/nova-engine/src/graph.rs:31`), tous les bus audio activés (`vst3.rs:230-241`).

## 3. Pilotage sans interface

### 3.1 `nova-cli`

Usage dans `crates/nova-cli/src/main.rs:21-30`.

| Commande | Options | Effet |
|---|---|---|
| `new PROJET` | `--bpm N`, `--metronome` | projet vide |
| `render PROJET SORTIE.wav` | `--rate` (48000), `--block` (512), `--bars` (8), `--no-edge-fades`, et `--folder`, `--rescan` | rendu depuis la mesure 1, WAV 32 bits flottant stéréo, plugins en mode hors ligne |
| `import PROJET FICHIER` | `--bar N` | ajoute une piste **audio** |
| `plugins` | `--folder DIR`, `--rescan`, `--only NOM` | liste |
| `plugins --smoke` | `--min N` | notes, 8 paramètres, état relu par une 2e instance |
| `plugins --editors` | `--cycles N` (10) | ouvre et ferme l'éditeur pendant le traitement |
| `plugins --reload` | | dix **effets** ; pas pour nous |
| `plugins --offsets` | non documentée | effets seulement (`plugins.rs:91-94`) |
| `audio-stress`, `audio-soak`, `audio-loopback`, `engine-bench` | voir l'usage | bancs du moteur, sans plugin |

Pièges :

- `render` ne crée ni piste MIDI ni plugin : le projet doit venir de l'API (3.3).
- Un plugin manquant est seulement signalé sur stderr (« left out »), code de sortie 0 (`plugins.rs:50-62`). **Le test doit traiter ce message comme un échec.**
- Chaque commande `render` part d'instances neuves. Dans la crate externe, réutiliser un `Rack` garde les queues du rendu précédent : en recréer un par mesure (`nova-cli/src/plugins.rs:493-497`).
- `--only` filtre par sous-chaîne du nom.

### 3.2 Format `.nova`

JSON compressé en zstd : `{schema_version: 1, project, view}` (`crates/nova-project/src/lib.rs:16-52`). Temps en `Ticks`, 983 040 par noire (`crates/nova-core/src/time.rs:9`). L'état du plugin est en base64 dans `state` ; les valeurs normalisées par ParamID dans `values` (`crates/nova-core/src/plugin.rs:58-99`). Le projet ne contient pas le chemin du plugin : il est retrouvé par `uid` dans le catalogue (`catalog.rs:146-149`).

### 3.3 Créer un projet par programme

`tests/nova/Cargo.toml` : son propre `[workspace]`, dépendances `path` vers `nova-core`, `nova-engine`, `nova-plugins`, `nova-project`, et `nova-io` pour l'export ou un périphérique. Copier le `Cargo.lock` de Nova pour avoir les mêmes versions, et un `rust-toolchain.toml` en 1.100. Toutes les API ci-dessous sont `pub`.

```rust
if let Some(code) = nova_plugins::catalog::run_probe() { return code; }        // d'abord
let cat = Catalog::default().scan(&Scan { folders, retry: vec![] }, &AtomicBool::new(false), &|_, _, _| {});
let e = cat.entries().into_iter().find(|e| e.id.name == "Luma").unwrap();
let mut p = Project::default();                                                // nova_core::project
let t = edit::add_track(&mut p, TrackKind::Midi, None);                        // nova_core::edit
let d = edit::insert_device(&mut p, t, 0,
    DeviceKind::Plugin(Box::new(Plugin::new(e.id.clone(), e.instrument)))).unwrap();
let c = edit::add_midi_clip(&mut p, t, TickRange { start: Ticks::ZERO, len: Ticks::quarters(16) }).unwrap();
edit::edit_midi(&mut p, c, |m| m.put([Note::new(60, Ticks::ZERO, Ticks::quarters(1), 100)]));
let mut rack = Rack::default();                                                // nova_plugins::rack
rack.sync(&p, &cat, 48_000);                                                   // charge, applique état et valeurs
assert!(rack.trouble(d).is_none());
rack.configure(48_000, true)?;                                                 // hors ligne
let lib = Library { rate: 48_000, hosted: rack.hosted().clone(), bases: rack.bases(&p), ..Default::default() };
let pcm = offline::render_with(&p, &lib, RenderOptions::default(), 512, Ticks::ZERO, frames);
nova_project::save(&rack.stamp(&p), &chemin)?;                                 // stamp = état courant des plugins
```

Références : `edit.rs:173, 426, 718, 732` ; `notes.rs:54, 162` ; `rack.rs:128, 163, 334, 359` ; `plan.rs:440-514` ; `offline.rs:19-38`.

Autres prises utiles :

- **Transport** : `Renderer::new(PlanUpdate::fresh(RenderPlan::compile_with(…)))`, puis `play`, `stop`, `locate`, `jump`, `set_plan`, `play_live`, `process` (`crates/nova-engine/src/render.rs:140-467`). `Compiler::compile` puis `sent` pour changer de plan en marche (`plan.rs:463-478`).
- **Moteur temps réel sans carte son** : `realtime::engine(plan)` rend `(AudioEngine, EngineHandle)` ; appeler `AudioEngine::process` depuis un thread cadencé, envoyer des `Command` par le handle (`realtime.rs:24-45, 101, 132`).
- **Instance seule** : `nova_plugins::load(&entry, rate) -> Box<dyn Instance>` : `params`, `value`, `text`, `set`, `state`, `restore`, `poll`, `configure`, `open_editor`, `close_editor`, `faulty` (`instance.rs:53-80`). Tout sur le thread qui l'a chargée (`nova-plugins/src/lib.rs:21-22`).
- **Espion de l'hôte** : implémenter `Hosted` et `Processor` (`graph.rs:629-640`) et l'insérer dans `Library::hosted` ; il reçoit `Block { transport, events, params, … }`. Cela sépare un défaut du moteur d'un défaut du chargeur VST3.
- **Export de l'application** : `nova_io::export::Job::run` (`crates/nova-io/src/export.rs:63-75, 158`).
- Appeler `rack.poll()` régulièrement (16 ms) : c'est lui qui met à jour le contrôleur, l'éditeur et les gestes (`vst3.rs:319-376`).

## 4. Scénarios N1 à N12

« Oui » veut dire : le code nécessaire est là. **Aucun scénario n'a été exécuté.**

| N° | Meilleur pilote | Nova le permet-il ? |
|---|---|---|
| N1 | CLI `plugins --folder` puis `--smoke`, `plugins.json` pour la catégorie | oui |
| N2 | crate externe sous Xvfb, puis l'application | oui, mais redimensionnement demandé par le plugin seulement |
| N3 | crate externe crée le `.nova`, `nova-cli render` le rend | oui |
| N4 | crate externe | fréquence oui ; bloc du plugin jamais au-dessus de 512 |
| N5 | crate externe, deux processus | oui |
| N6 | lecture : crate externe ; écriture : application | oui |
| N7 | crate externe avec `Renderer` | oui, contexte imprécis dans le bloc d'un saut |
| N8 | crate externe : `AudioEngine` cadencé contre `render_with` | oui |
| N9 | crate externe | oui |
| N10 | crate externe ; via l'éditeur pour le vrai cas | oui, avec coupure si l'hôte restaure un état |
| N11 | crate externe | oui, depuis le commit `4097400` de Nova |
| N12 | crate externe, notes « live » | **partiel : par canaux, jamais par note, ni depuis un clip** |

**N1.** Attendre `instrument`, `Synth`, `rack.trouble(d) == None`. `--smoke` échoue si l'instrument reste muet ou si un des paramètres diffère de plus de 1e-3 après restauration (`nova-cli/src/plugins.rs:285, 310-321`).

**N2.** `--editors --cycles 20` ouvre et ferme, sans redimensionner, ni capturer, ni mesurer la mémoire. Fenêtre X11 de Nova, `kPlatformTypeX11EmbedWindowID` (`VH/internal/plugin_impl.rs:5238`), `IRunLoop` fourni par `IPlugFrame` (`VH/internal/com_implementations.rs:1434`) et servi par `poll` seulement fenêtre ouverte (`vst3.rs:331-334`). Taille minimale = maximale : l'utilisateur ne peut pas tirer le bord (`crates/nova-plugins/src/x11.rs:124-141`). Le chemin à tester est `resizeView` → `onSize` immédiat (`com_implementations.rs:1511-1533`) → `Window::resize` au `poll` suivant. Le banc doit donc déclencher le changement de taille depuis Luma (menu de zoom, par `xdotool`, ou crochet de test). Capture : `import -window`. Mémoire : `VmRSS` après chaque cycle.

**N3.** Conditions pour comparer à `luma-render` :

- blocs identiques : Nova découpe tout appel en morceaux d'au plus 512 (`render.rs:480-488`) ;
- les notes vont au canal 0, vélocité `v/127`, relâchement 64 par défaut, `noteId = -1` (`notes.rs:330-337`, `VH/internal/plugin_impl.rs:1325-1347`) ;
- tempo, signature et position envoyés à chaque bloc ; le plugin est en mode hors ligne ;
- fader à 0 dB et panoramique au centre valent un gain exact de 1 (`crates/nova-core/src/mixer.rs:76`), mais **la sortie est écrêtée à ±1** (`render.rs:612`) : rester sous 0 dBFS ;
- la latence du plugin est retirée du début (`offline.rs:28-36`).

**N4.** `rack.sync(&p, &cat, nouvelle_fréquence)` rappelle `configure(rate, false)` (`rack.rs:192-200`) : `setProcessing(0)`, `setActive(false)`, `setupProcessing`, réactivation (`vst3.rs:386-395`, `plugin_impl.rs:3069-3107`). Recompiler ensuite le plan. L'application fait de même quand le périphérique change (`crates/nova-app/src/audio_port.rs:184-197`). Pour les blocs : varier l'appel à `process` (1, 17, 64, 512, 2048) ; `maxSamplesPerBlock` reste 512. Les tailles supérieures se testent avec pluginval.

**N5.** `rack.stamp` capture `IComponent` et `IEditController` (`plugin_impl.rs:1193-1231, 4591`), puis `save`, nouveau processus, `load`, `sync`. À la restauration : `setState`, `setComponentState`, `setState` du contrôleur, composant désactivé (`plugin_impl.rs:4601-4706`). `sync` rejoue ensuite `values` s'il y en a ; `stamp` les vide, exprès (`rack.rs:323-330`). Refaire une fois dans l'application (Ctrl+S, quitter, relancer).

**N6.** Lecture : `automation::set_envelope(&mut p, t, ParamId::Device(d, param_id), Envelope::new(points, false))` (`crates/nova-core/src/automation.rs:746`). Points tous les 32 échantillons et aux angles, avec leur décalage (`crates/nova-engine/src/automation.rs:12, 250-280`), transmis à `inputParameterChanges` (`vst3.rs:107-109`). L'affichage suit au `poll` suivant, par une file vers le contrôleur (`plugin_impl.rs:1500-1517`) : comparer `Instance::value` à la courbe. Écriture : `beginEdit`/`performEdit`/`endEdit` deviennent `Change::Gesture` (`rack.rs:280-302`), mais l'écriture de la courbe est dans `nova-ui` et demande automation armée, enregistrement et lecture en cours (`crates/nova-ui/src/automation.rs:131-172`). Donc : la crate externe prouve l'arrivée des gestes ; l'application, avec `xdotool`, prouve l'écriture complète.

**N7.** `p.tempo.points = vec![TempoPoint { at, bpm }, …]` (rampe entre deux points), `p.loop_on`, `p.loop_brace`, `Renderer::locate`, `jump`. Contexte transmis (`plan.rs:562-583`, `vst3.rs:96-103`) :

| Champ | Envoyé |
|---|---|
| `kPlaying`, `tempo`, `timeSig`, `projectTimeSamples`, `projectTimeMusic`, `continousTimeSamples` | oui, masqués selon `IProcessContextRequirements` (`plugin_impl.rs:6006-6038`) |
| `barPositionMusic`, `cycleStart/End`, `kCycleActive` | oui (`plugin_impl.rs:3039-3054`) |
| `kRecording`, SMPTE, `samplesToNextClock`, accord | non trouvés dans `process_context_state` ni `set_song_context` |

Le plugin continue de tourner transport arrêté, `kPlaying` à 0 (`render.rs:571-572`). Au saut, Nova relâche les notes et relance celles déjà commencées (`notes.rs:222-230`).

**N8.** Deux jeux d'instances séparés, comme l'application (`crates/nova-ui/src/work.rs:56-68`) : une en `kRealtime`, l'autre en `kOffline`. Même suite de blocs. Attention : si le thread audio trouve le verrou pris, le bloc est rendu muet (`vst3.rs:65-67`) ; ne pas appeler `restore` ni `configure` pendant la mesure.

**N9.** Huit pistes, huit `insert_device`. Interférence : somme de huit rendus seuls contre le rendu commun. CPU : temps de `Renderer::process` pour 1, 2, 4, 8, sans `Pool` puis avec (`pool.rs`), car les pistes se répartissent entre threads.

**N10.** Trois chemins à tester à part : (a) preset choisi dans l'éditeur de Luma, sans arrêt de l'hôte, seul cas où l'on peut exiger zéro clic ; (b) paramètre de programme (`Param::program`) ; (c) état ou `.vstpreset` restauré par l'hôte : le composant est désactivé et quelques blocs sont muets, **par conception** (`instance.rs:51-52`, `plugin_impl.rs:4606-4628`).

**N11** (avant le commit `4097400`, qui corrige ce point)**.** Les événements de sortie sont bien recueillis par `vst3-host` (`plugin_impl.rs:2684-2689`, lecture par `Plugin::take_output_events`, `VH/plugin.rs:2865`), mais rien dans `crates/` ne les lit. La piste suivante reçoit `played`, c'est-à-dire les notes **avant** l'instrument (`chain.rs:646-650`, `graph.rs:1165-1170, 1254-1262`). De plus, une piste qui a un instrument perd son routage de sortie MIDI (`crates/nova-core/src/mixer.rs:308`). La seule liaison possible est côté réception : `midi.input = MidiSource::Track(a)` et `routing.monitor = Monitor::In` ; elle transmet le clip d'origine, pas l'arpège. Écrire quand même le test : il passera le jour où Nova le saura.

**N12.** Voir la traduction ci-dessous. Mettre `Plugin::mpe = true` (`plugin.rs:96-98` ; sinon tout va au canal 0, `chain.rs:718`), puis `Renderer::play_live(frame, LiveEvent { from: Source::Computer, at: None, channel, message })` avec `Monitor::In` sur la piste. Les notes de clip sont toujours sur le canal 0 et `Note` n'a ni canal ni expression (`notes.rs:16-41`, `crates/nova-engine/src/notes.rs:330`) ; Nova l'assume : « L'expression MPE n'est pas écrite dans les clips » (`docs/decisions/0014`).

### Traduction MIDI vers VST3

| Message Nova | VST3 | Preuve (`VH/internal/plugin_impl.rs`) |
|---|---|---|
| note on / off | `kNoteOnEvent` / `kNoteOffEvent`, canal gardé, `noteId = -1` | 1325-1347 |
| CC, pitch bend, pression de canal | paramètre donné par `IMidiMapping2`, sinon `IMidiMapping`, par canal ; **ignoré sans mapping** | 261-320, 3373-3400, 4786-4808 |
| pression par touche | `kPolyPressureEvent` | 3401-3412 |
| changement de programme | jamais émis : absent de `Message` | `crates/nova-core/src/midi.rs:11-33, 47-48` |
| note expression | jamais émise par Nova, bien que la bibliothèque sache le faire | `VH/plugin.rs:2369` |

Luma doit donc exposer `IMidiMapping` pour les 16 canaux : pitch bend, pression de canal et CC 74. À vérifier dans JUCE 9 : son émulation des CC par des paramètres.

## 5. Défauts et manques **suspectés** (non prouvés, tirés de la lecture)

Aucun n'autorise encore « bloqué par Nova » : il faut l'échec dans Nova et la réussite ailleurs.

1. **Sortie MIDI des plugins jetée** (N11, corrigé depuis) : voir plus haut. Correction possible : vider `output_event_handle` dans `Handle::process` vers une sortie de `Block`, puis alimenter `played` après l'instrument, avec le décalage. `OutputEvent` : vérifier qu'il garde `sampleOffset`.
2. **Un seul `ProcessContext` pour un bloc qui contient un saut** (N7) : le graphe reçoit tout le bloc avec jusqu'à 16 segments (`render.rs:521-591`), et le transport est celui du premier (`plan.rs:565`). Après une fin de boucle au milieu du bloc, les notes tombent au bon échantillon, mais le LFO synchronisé ne l'apprend qu'au bloc suivant : jusqu'à 511 échantillons. Une boucle plus courte que le bloc serait pire. Même effet pour un changement de tempo ou de signature. La spécification décrit le contexte au début du bloc ; l'usage est de couper le bloc au saut.
3. **Position fausse avec latence juste après un saut** : `transport` calcule `chunk.song - late` (`plan.rs:565`) au lieu de `Chunk::behind`, qui tient compte des sauts (`graph.rs:894-915`). Ne concerne Luma que derrière un device à latence.
4. **`kIsLive` sur toutes les notes**, celles des clips comprises (`plugin_impl.rs:3347`) : ce drapeau désigne le jeu en direct.
5. **`noteId = -1` partout** : note expression impossible, et deux notes de même hauteur et canal ne se distinguent pas.
6. **MPE limité** : ni clip, ni enregistrement ; pas de message de configuration MPE émis (non trouvé). Luma doit pouvoir activer le MPE par son propre réglage.
7. **Notes et contrôleurs du même échantillon** : files séparées en VST3, ordre perdu. À tester : bend juste avant note on.
8. **Paramètres trop nombreux** : `list` n'écarte que les paramètres cachés et le bypass (`vst3.rs:212-227`). Si JUCE publie 16 × 130 paramètres de CC non cachés, ils apparaissent tous, vident le panneau (limite 64, `plugin.rs:102`), et `values()` les relit tous à chaque `kParamValuesChanged` (`rack.rs:310-315`).
9. **Bypass invisible** : le paramètre `kIsBypass` est retiré de la liste et n'est pas piloté par l'interrupteur du device (aucun usage trouvé). Notre bypass doit se tester ailleurs.
10. **Bus auxiliaires tous activés**, même ceux que le plugin déclare inactifs (`vst3.rs:230-236`) : coût inutile si Luma en déclare.
11. **Pas d'`IRunLoop` sans éditeur** : `HostApplication` ne le fournit pas (`com_implementations.rs:84-88`). À surveiller pour les timers JUCE éditeur fermé (N5, N6).

## 6. Banc recommandé

```
tests/nova/            crate Rust hors workspace de Nova, binaire luma-nova
  src/main.rs          run_probe(), puis une sous-commande par scénario, JSON sur stdout
  src/song.rs          projets communs (séquence, tempo, boucle, automation)
  src/spy.rs           faux Hosted, pour isoler le moteur
tools/verify.py --nova prépare l'environnement isolé, limite la mémoire, lance, compare
```

- Un processus par scénario : un plantage n'en cache pas un autre, et N5 l'exige.
- Règle de séparation : le même scénario avec `nova_plugins::load` seul, puis avec le moteur, puis dans un hôte JUCE.
- N2 et la partie écriture de N6 : Xvfb (déjà extrait dans `.cache/xvfb`) et `xdotool`. Enlever `WAYLAND_DISPLAY`. L'application rend par wgpu (`nova-app/src/main.rs:34`) : prévoir un pilote logiciel sous Xvfb.
- Noter dans chaque rapport le commit de Nova et l'état de `git status`.
- **Avant tout lancement : vérifier que la session Nova est terminée.** Premier essai à faire alors : `plugins --folder … --smoke` avec le squelette de la phase 0, puis compilation de la crate externe.
