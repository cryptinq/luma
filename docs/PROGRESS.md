# Avancement

Une ligne par exigence de la section 7 (et des sections 8 et 9). La preuve est le nom d'un test de `luma-tests`, d'une mesure de `tools/verify.py` ou d'un scénario Nova.

| Exigence | État | Preuve |
|---|---|---|
| 7.1 Trajet : voix, volume ENV 1, sortie | fait | alias_wavetable, block_invariance, N3 |
| 7.1 Bus Main, 1, 2 et Direct (dont la sortie directe de Sub et Noise) | fait | `mixer_routing`, `click_mixer` |
| 7.1 Modulation par voix vers destination globale : dernière voix | fait | modulation_depth, « Macros and amounts are destinations too » |
| 7.2 On/off, octave, demi-ton, fin, coarse, niveau, panoramique, clavier | fait | tuning, modulation_depth |
| 7.2 Modes d'accord harmoniques et ratio | fait | « Tuning by harmonics and by ratio… », « Oscillator page: warps, tuning… » |
| 7.2 Mode d'accord par pas | fait | `tuning_files` |
| 7.2 Phase, aléa, mémoire de phase | fait | block_invariance, state_roundtrip |
| 7.2 Suivi du pitch bend clavier coupé | fait | « Without key tracking, the pitch wheel acts when it is asked to », `param_has_effect` |
| 7.2 Menu de module : init, copier, coller, échanger, glisser | fait | « Modules: copy, paste, initialise and swap… », « Oscillator page… » |
| 7.2 Verrou de module | fait | « A locked module stays when the sound changes » |
| 7.3 256 images, mipmaps, position par paliers et lisse | fait | alias_wavetable, saw_brightness, click_table_change |
| 7.3 Affichage 2D et 3D animé | fait | « Editor: every page opens », captures |
| 7.3 Menu à dossiers, flèches, dossier utilisateur | fait | « Wavetable editor and oscillator: files… », captures |
| 7.3 Dépôt de fichier audio ou PNG, lecture WAV avec `clm ` | fait | `wavetable_roundtrip`, « A WAV with a clm block… », « A picture gives… » |
| 7.4 Unisson complet hors warp | fait | « Unison keeps its level and stays centred » |
| 7.4 Étalement de warp | fait | `param_has_effect`, « Warps: every mode sounds… » |
| 7.5 Warps, deux emplacements | fait | `alias_warp_bend`, `alias_warp_asym`, `fm_tuning`, `click_warps`, « Warps: the formulas of the specification », « Loops between oscillators… » |
| 7.6 Sample | fait | `sample_loops`, `sample_tuning`, `sample_blocks`, `click_sample_change`, « Slices: where the attacks are… », « The oscillator with recordings, on screen », captures |
| 7.6 Multisample | fait | « An instrument: the right recording for each note », « Instruments on the disk, and in a sound », tests SFZ de `tests/RecordingTests.cpp`, captures |
| 7.7 Granular | fait | `granular_neutral`, `granular_blocks`, `click_granular`, `cpu_grains`, tests « Grains… » de `tests/GrainTests.cpp`, captures |
| 7.8 Spectral | fait | `spectral_neutral`, `spectral_blocks`, `click_spectral`, `cpu_spectral`, `cpu_spectral_start`, tests « Spectra… », « A picture becomes a sound », captures |
| 7.9 Sub | fait | « Tuning by harmonics…; sub and its octave », `param_has_effect` |
| 7.9 Noise | fait | « Noise: colours, loop, one shot, key tracking », « State: the Remap curves and the noise come back… » |
| 7.10 Filtres 1 et 2, échelle, variable d'état, doubles, morphing | fait | filter_response, filter_tuning, filter_routing |
| 7.10 Peignes, flangers, phasers, égaliseurs, divers | fait | filter_response, filter_stability, filter_sweeps |
| 7.10 Ajouts de Serum 2 | fait | filter_response, filter_tuning, filter_stability |
| 7.10 Filtre dessiné | fait | `filter_drawn`, « The four drawn filters… » |
| 7.11 Mixeur | fait | `mixer_routing`, « Mixer page… », captures |
| 7.12 Dix modules d'effets de base et rack Main | fait | `alias_drive`, `click_effects`, `effect_settings`, `tests/FxTests.cpp`, « Effects page… », N9 |
| 7.12 Décaleur, convolution, utility, séparateurs, trois racks | fait | `convolution`, `splitters`, `splitter_mid_side`, `tests/MixerTests.cpp`, « Racks and lanes… » |
| 7.12 Presets de module et de rack | fait | « Presets of a module and of a rack » |
| 7.13 Quatre enveloppes AHDSR, courbures, synchro, legato inversé, édition | fait | modulation_depth, block_invariance, captures |
| 7.14 LFO dessinés, déclenchement, vitesse, calage, mouvement, portée | fait | N7, « Curve editor », modulation_depth |
| 7.14 Suivi du swing | fait | `param_has_effect`, tests de `tests/SequenceTests.cpp` |
| 7.14 LFO Path, Chaos, S&H | fait | `lfo_kinds`, « The square of an LFO… » |
| 7.14 Bibliothèque de formes, copie entre LFO | fait | « Curve editor » |
| 7.15 Sources MIDI, aléas, macros, constante | fait | « MIDI sources reach the matrix » |
| 7.15 Sources audio | fait | « Audio sources of the matrix are heard » |
| 7.15 Axes MPE, pistes d'expression | fait | `mpe`, `tests/SequenceTests.cpp` |
| 7.15 Macros : nom, MIDI, appliquer puis supprimer | fait | « Applying a macro », « A MIDI controller moves » |
| 7.15 Matrice de 64 lignes | fait | modulation_depth, « Matrix lines can be moved and sorted » |
| 7.16 Polyphonie, vol de voix, mono, legato, une voix par hauteur, portamento | fait | click_voice_stealing, block_invariance |
| 7.16 Variation par voix | fait | « Variation by voice », destinations_without_effect |
| 7.16 Zones | fait | `tests/SequenceTests.cpp`, `tests/SequencePageTests.cpp`, captures |
| 7.16 Clavier affiché | fait | captures |
| 7.16 Transposition, gamme, swing | fait | `tests/SequenceTests.cpp`, `param_has_effect` |
| 7.17 Arpégiateur | fait | `arp_timing`, `sequence_jumps`, `sequence_blocks`, `sequence_fuzz`, N11 (perdu par Nova, passe dans `luma-host`) |
| 7.18 Clips | fait | `sequence_jumps`, `sequence_blocks`, `sequence_fuzz`, `tests/SequencePageTests.cpp`, captures |
| 7.19 Éditeur de wavetables | fait | `tests/TableTests.cpp`, `tests/TableFileTests.cpp`, « Wavetable editor: drawn, chosen… », « Capture… », « Undo has no end… » |
| 7.20 MPE | fait | `mpe`, `param_has_effect`, N12 |
| 7.20 Accordage Scala, MTS-ESP, A4 | fait | `tuning_files`, tests de `tests/TuningTests.cpp`, `param_has_effect` |
| 7.20 Suréchantillonnage et rendu hors ligne | fait | alias_wavetable, N3 |
| 7.20 Préférences communes | fait | « Preferences: the same for every instance… » |
| 7.20 Glisser vers le DAW | fait | « What was just played comes out as a WAV file » |
| 7.21 Format, navigateur, packs, aléatoire, hybride, verrous | fait | `preset_change`, `tests/PresetTests.cpp`, N10 |
| 8.1 Pages OSC, FX, MATRIX, GLOBAL, bandeau commun | fait | « Editor: every page opens », « Effects page… » |
| 8.1 Éditeur de tables | fait | « Wavetable editor… », captures |
| 8.1 Page MIX | fait | « Mixer page… », captures |
| 8.1 Panneaux ARP et CLIP | fait | `tests/SequencePageTests.cpp`, captures |
| 8.1 Trajet du signal dessiné | fait | `PathView`, test « Filter panel » (`tests/EditorTests.cpp`) |
| 8.2 Gestes | fait | « dropping a modulator on a control », « Undo restores everything » |
| 8.2 Verrou dans le menu | fait | « A locked module stays… », captures |
| 8.3 Direction visuelle (remplacée par celle inspirée de Nova, à la demande de l'utilisateur : `docs/DECISIONS.md`), animations réductibles | fait | captures de `luma-shot`, « Fewer animations » (page GLOBAL), une planche ouverte à chaque phase |
| 8.4 Taille libre 75 à 200 %, mémorisée | fait | « Editor: opens at its normal size », N2 |
| 8.4 Accessibilité, clavier, contraste | fait | `accessible_controls`, `text_contrast` |
| 9 Contenu pour la 0.5 : 46 tables, 83 presets | fait | `factory_presets`, « The wavetables that come with Luma » |
| 9 Contenu pour la 1.0 : 80 tables, 30 bruits, 20 réponses, 60 formes et motifs, 200 presets | fait | `factory_content`, `factory_presets`, `tools/factory/` |
| 12 Installateurs provisoires | fait | `tools/package.py`, CI |
| 11 Rendus de référence, états conservés de la 0.5 | fait | `reference_renders`, `old_projects` |
| 12 Livraison : documentation, licences, installateurs définitifs | fait | `README.md`, `README.fr.md`, `docs/GUIDE.md`, `CHANGELOG.md`, `licences`, `tools/package.py` |
| 5.2 `fuzz` : dix minutes de paramètres, MIDI et presets au hasard | fait | `fuzz` |
