# Défauts trouvés dans Nova

Aucun défaut connu ne bloque Luma aujourd'hui.

## N11 : la sortie MIDI d'un instrument était perdue (corrigé)

Corrigé dans Nova le 24 décembre 2026, commit `4097400`, avec l'accord de l'utilisateur.

**Étapes.**
1. Piste 1 : Luma, arpégiateur en marche avec sa sortie MIDI, un accord tenu.
2. Piste 2 : Luma, son court, entrée MIDI = « piste 1 · Luma », écoute de l'entrée activée.
3. Lecture.

`python tools/verify.py --nova` joue ce scénario (`tests/nova/run.py`, N11).

**Attendu.** La piste 2 joue l'arpège, une note par croche, à moins de 2 ms de la grille.

**Obtenu avant la correction.** La piste 2 recevait l'accord du clip de la piste 1, tel qu'il est écrit. L'arpège n'arrivait jamais, alors que le même scénario passait dans `luma-host` (hôte JUCE de ce dépôt).

**Cause.** `vst3-host` recueillait les événements de sortie du plugin, mais rien ne les lisait dans `crates/`.

**Correction.** Nova lit ces notes après chaque bloc et les donne aux pistes qui écoutent le plugin. Le menu d'entrée MIDI propose deux choix : « piste » (les notes après ses effets MIDI, comme avant) et « piste · plugin » (ce que le plugin joue lui-même). Le choix et ses limites sont dans `docs/decisions/0038-notes-d-un-plugin.md` de Nova, le test est `the_notes_an_instrument_makes_reach_the_track_that_listens_to_it`.
