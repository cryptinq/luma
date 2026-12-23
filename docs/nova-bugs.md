# Défauts trouvés dans Nova

Nova n'a pas été modifié. Chaque défaut est décrit pour être corrigé de son côté.

## N11 : la sortie MIDI d'un instrument est perdue

**Étapes.**
1. Piste 1 : Houle, arpégiateur en marche avec sa sortie MIDI, un accord tenu.
2. Piste 2 : Houle, son court, entrée MIDI = piste 1, écoute de l'entrée activée.
3. Lecture.

`python tools/verify.py --nova` joue ce scénario (`tests/nova/run.py`, N11).

**Attendu.** La piste 2 joue l'arpège, une note par croche, à moins de 2 ms de la grille.

**Obtenu.** La piste 2 reçoit l'accord du clip de la piste 1, tel qu'il est écrit. L'arpège n'arrive jamais.

**Le même scénario dans un autre hôte.** `houle-host --to` (hôte JUCE de ce dépôt) relie la sortie MIDI du premier plugin à l'entrée du second, avec le même fichier VST3 et les mêmes sons. Les notes y tombent sur la grille ; la mesure est affichée sur la ligne N11 de `verify.py`.

**Cause probable** (lecture du code, sans y toucher).
- `vst3-host` recueille bien les événements de sortie (`take_output_events`), mais rien ne les lit dans `crates/`.
- `chain.rs:646-650` et `graph.rs:1165-1170, 1254-1262` transmettent à la piste suivante les notes **avant** l'instrument.
- `crates/nova-core/src/mixer.rs:308` retire en plus la sortie MIDI d'une piste qui porte un instrument.

**Correction proposée.** Après `process`, vider les événements de sortie du plugin dans le bloc de la piste, avec leur décalage en échantillons. Les ajouter à ce que reçoivent les pistes dont l'entrée est cette piste. Garder la sortie MIDI des pistes d'instrument.
