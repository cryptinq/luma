# Phase 9 : Sample et Multisample

Section 7.6, et ce qui en dépend dans 7.2 (type d'oscillateur), 7.20 et 7.21 (fichiers intégrés ou cités). Critères : des fichiers SFZ de plusieurs provenances sont lus correctement ; un chargement pendant la lecture ne coupe rien.

1. **Lecteur** (`core/Recording`) : une fois, avant, arrière, aller-retour, tails ; bornes et boucle modulables, fondu de boucle, vitesse à part de la hauteur, unisson. Lecture par niveaux déjà filtrés, comme le bruit.
2. **Outils** : passage par zéro, boucle propre, attaques, grille, hauteur, rogner, inverser, normaliser, fondre les bords, convertir en wavetable. Le fichier n'est jamais touché.
3. **SFZ** (`core/Instrument`) : analyse sans JUCE, `#define`, `#include`, en-têtes, opcodes demandés par la SPEC et hasard. Ce qui n'est pas suivi est signalé.
4. **Moteur** : jusqu'à six couches par oscillateur, enveloppe de zone, alternance. Changer de son ou de type fond comme un changement de table.
5. **État** : morceaux `SAMP` et `INST`, intégrés ou cités. Un instrument perdu garde son nom et peut être retrouvé dans un autre dossier.
6. **Warps** : ceux qui ont un sens hors d'un cycle (filtres, saturations, FM, PD, AM, RM).
7. **Interface** : type d'oscillateur, forme d'onde et repères, tranches, carte des zones.
8. **Mesures** : `sample_loops`, `sample_tuning`, `sample_blocks`, `click_sample_change`, plus `fuzz` et `param_has_effect` étendus.

« Tranches vers clip » attend les clips (phase 11).
