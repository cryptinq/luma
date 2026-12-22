# Houle : synthétiseur hybride gratuit (VST3, Windows / macOS / Linux)

Cahier des charges pour Claude Code. « Houle » est un nom provisoire.

Référence fonctionnelle : Serum 2 de Xfer Records (version 2.1.5), qui reprend tout ce que faisait Serum 1.

Si ce texte est collé dans la conversation, enregistre-le d'abord tel quel dans `SPEC.md` à la racine du dépôt. C'est la source de vérité du projet. Au début de chaque session, lis-le, ainsi que `docs/PROGRESS.md` s'il existe.

---

## 1. Mission

Je veux un instrument virtuel gratuit, au format VST3, pour Windows, macOS et Linux, avec les fonctions et la façon de travailler de Serum 2. Quelqu'un qui connaît Serum doit pouvoir refaire un de ses sons ici sans lire de manuel : mêmes concepts, même trajet du signal, mêmes gestes, qualité audio comparable.

Vois grand : je veux l'instrument complet, cas limites compris. Avance par phases (section 10). Chaque phase laisse un plugin qui s'ouvre dans un DAW, qui sonne, et dont tous les réglages visibles fonctionnent.

En cas de conflit, l'ordre de priorité est :

1. stabilité et sécurité temps réel
2. qualité du son
3. couverture fonctionnelle
4. finition visuelle

## 2. Ce que « fidèle à Serum » veut dire

**À reproduire :** la liste des fonctions, le trajet du signal, l'effet et l'étendue des réglages, les gestes (glisser une source de modulation sur un réglage, dessiner les courbes à la souris), le retour visuel en temps réel.

**À créer de zéro :** le nom, le logo, la palette, la forme des réglages, la mise en page, les icônes, les textes d'aide, les wavetables, les bruits, les réponses impulsionnelles, les presets.

**À ne pas faire :**

- décompiler ou inspecter le binaire de Serum, ou récupérer ses fichiers d'usine ;
- reprendre des textes du manuel, des captures ou des éléments graphiques de Xfer ;
- lire les presets propriétaires (`.fxp`, `.SerumPreset`, `.SerumPack`) ;
- utiliser « Serum » ou « Xfer » dans le nom, l'interface, les presets ou la communication.

Les mentions du type « (Serum : MG Low) » servent seulement à retrouver le comportement visé. Elles ne doivent pas apparaître dans le produit.

Pour vérifier un comportement : le manuel officiel (section 15), les tutoriels publics, l'écoute, la littérature DSP. Si j'ai placé le PDF du manuel dans `docs/ref/` (dossier ignoré par git), consulte-le en priorité.

## 3. Décisions déjà prises

| Sujet | Décision |
|---|---|
| Nom | `Houle`, provisoire. Nom, éditeur et identifiants sont définis à un seul endroit (`cmake/Product.cmake`). Fige les identifiants avant la première version publique : les changer ensuite casse les projets des utilisateurs |
| Formats | VST3 sur les trois systèmes, plus l'application autonome (Standalone) pour développer et tester |
| Cibles | Windows 10+ x64 ; macOS 11+ universel (arm64 et x86_64) ; Linux x86_64, compilé dans un conteneur Ubuntu 22.04 pour rester compatible avec des distributions plus anciennes |
| Technique | C++20, JUCE 9 épinglé au tag `9.0.7`, CMake ≥ 3.22, Ninja |
| Licence | AGPL-3.0, code public. JUCE est sous double licence, AGPLv3 ou commerciale |
| Modèle | Gratuit, sans compte, sans activation, sans télémétrie, sans accès réseau |
| Langues | Interface, code et commentaires en anglais. README en anglais et en français. Tu me parles en français |

**Dépendances.** N'ajoute que des bibliothèques à licence permissive (MIT, BSD, ISC, zlib, BSL, CC0), pour que je puisse encore passer à une licence JUCE commerciale plus tard. Acceptées d'office : JUCE, le SDK VST3 fourni avec JUCE (3.8, MIT), Catch2 (BSL-1.0), pffft (type BSD), Signalsmith Stretch (MIT), tuning-library de Surge (MIT), MTS-ESP (permissive), polices B612 (OFL). Une autre bibliothèque permissive est autorisée si tu notes sa licence et sa raison d'être dans `docs/DECISIONS.md`. Une bibliothèque sous GPL ou propriétaire ne l'est pas : trouve une autre solution.

Surge XT et Vital sont sous GPLv3 : tu peux lire leur code pour comprendre une technique, pas le copier.

## 4. Façon de travailler

Tu travailles en autonomie, en général avec un `/goal` actif. Enchaîne les phases sans attendre mon accord.

- **Début de phase :** relis les sections concernées, écris un plan court dans `docs/plans/phase-N.md`, puis code.
- **Fin de phase :** fais relire par le sous-agent, corrige, lance `python tools/verify.py --phase N` et affiche sa sortie. Mets à jour `docs/PROGRESS.md`, commite, pose le tag `phase-N`, puis passe à la phase suivante.
- **Choix à faire :** prends l'option la plus facile à défaire, note-la dans `docs/DECISIONS.md` et continue.
- **Blocage :** essaie une autre approche. Après trois échecs sur le même point, note ce que tu as tenté, avance sur ce qui n'en dépend pas, puis reviens-y avant la fin.
- **Ce qui dépend de moi** (écoute, comptes de signature, publication, nom définitif) : ajoute-le à `docs/POUR_MOI.md` et continue. Cela ne bloque aucune phase.
- **Tests et seuils :** n'en supprime, n'en désactive et n'en assouplis aucun. Si un seuil se révèle hors d'atteinte après des essais documentés, laisse le test en échec et explique-le, mesures à l'appui, dans `docs/POUR_MOI.md`. C'est à moi de trancher.
- **Jamais sans mon accord explicite :** publier une version, rendre le dépôt public, dépenser de l'argent, modifier Nova ou tout autre fichier hors de ce dépôt, modifier `SPEC.md`.
- **Mémoire du projet :** la session sera longue et résumée automatiquement. Garde l'état du travail dans les fichiers, pas dans la conversation.

Fichiers à tenir à jour :

- `docs/PROGRESS.md` : une ligne par exigence de la section 7, avec son état (fait, partiel, à faire) et le test qui le prouve.
- `docs/DECISIONS.md` : une entrée par choix que ce document ne tranche pas.
- `CLAUDE.md` : moins de 100 lignes. Commandes (compilation, tests rapides, vérification complète, rendu audio, capture d'écran), conventions, pièges rencontrés. Pas de description de l'architecture.
- `.claude/rules/audio-thread.md`, limité par `paths:` à `src/core/**` et `src/engine/**` : les règles de la section 5.1.
- `.claude/agents/reviewer.md` : sous-agent en lecture seule qui compare le code à ce document. Il signale les écarts fonctionnels et les risques temps réel, pas le style. Il vérifie aussi que `tools/verify.py` lance vraiment chaque test et que les seuils du code sont ceux du tableau 5.2.

Règles de code :

- Petits commits, une branche par phase, fusionnée quand la phase est verte. Pousse sur le dépôt GitHub du projet pour lancer la CI.
- Pas de réglage factice : une fonction pas encore codée n'apparaît pas dans l'interface.
- JUCE 9 a changé des API par rapport à JUCE 7 et 8. Vérifie-les dans les en-têtes et dans le `BREAKING_CHANGES.md` du dépôt JUCE.

**Ce que je fournis :** un dépôt GitHub avec `gh` connecté (Actions compile les systèmes que ta machine ne peut pas compiler), et le code de mon DAW Nova, dont le chemin est donné dans l'objectif.

## 5. Exigences audio et performance

### 5.1 Thread audio

- Aucune allocation, libération, prise de verrou, lecture de fichier, écriture de journal ou exception dans `processBlock` et tout ce qu'il appelle.
- Pas d'accès à `ValueTree`, `juce::String` ou aux composants graphiques depuis le thread audio.
- Wavetables, échantillons, réponses impulsionnelles et analyses spectrales se préparent sur un thread de fond, se publient par échange atomique de pointeur, et se libèrent hors du thread audio.
- L'interface lit l'état du moteur par des instantanés sans verrou (formes d'onde, positions de modulation, vumètres).
- Dénormaux désactivés. Aucun NaN ni infini en sortie, même avec des réglages extrêmes ou un état corrompu.
- Fréquences d'échantillonnage de 44,1 à 192 kHz, blocs de 1 à 8192 échantillons, changements à chaud.
- Événements MIDI traités à l'échantillon près.
- Contrôle automatique : RealtimeSanitizer (`-fsanitize=realtime`) si Clang ≥ 20 est disponible, sinon un allocateur instrumenté dans les tests. Tâches de CI séparées pour ASan, UBSan et TSan.

### 5.2 Seuils à tenir

Chaque ligne est un test automatique.

| Test | Condition | Seuil |
|---|---|---|
| `alias_wavetable` | Scie sans warp, 48 kHz, qualité par défaut, notes à 27,5, 55, 110, 440, 1760 et 3520 Hz | Composante inharmonique la plus forte sous 20 kHz ≤ −90 dB par rapport à la fondamentale |
| `alias_warp` | Bend et Asym à 80 %, scie à 440 Hz, suréchantillonnage 4× | Sous 18 kHz : Bend ≤ −80 dB, Asym ≤ −60 dB |
| `alias_drive` | Saturation tanh, gain ×4, scie à 880 Hz, 4× | ≤ −60 dB sous 18 kHz |
| `filter_tuning` | Filtre en auto-oscillation, suivi de clavier, de 100 Hz à 8 kHz | Justesse à ±10 cents |
| `block_invariance` | Même patch rendu en blocs de 1, 17, 64, 512 et 4096, graines aléatoires fixées | Écart ≤ −100 dB |
| `param_has_effect` | Pour chaque paramètre du registre : le modifier et comparer le rendu | Le son change, sauf liste d'exceptions justifiée |
| `state_roundtrip` | Sauver, recharger, rendre à nouveau | Rendu identique |
| `fuzz` | Paramètres, MIDI et automations aléatoires pendant 10 minutes de son | Ni plantage, ni NaN, ni infini. La sortie revient à zéro une fois les notes relâchées et les queues éteintes |
| `cpu_heavy` | 8 notes × 3 oscillateurs × 7 voix d'unisson, 2 filtres, 6 effets, 48 kHz, blocs de 128 | ≤ 25 % d'un cœur récent |
| `cpu_idle` | Aucune note, queues d'effets terminées | ≤ 0,3 % d'un cœur, sortie à zéro |

**Repères mesurés avant d'écrire ce document** (prototype scalaire en C++, scie limitée en bande, 48 kHz) :

| Choix technique | 27,5 Hz | 55 Hz | 110 Hz |
|---|---|---|---|
| Table de 2048 points, interpolation linéaire | −70 dB | −77 dB | −84 dB |
| Table de 2048, Hermite 4 points | −69 dB | −81 dB | −96 dB |
| Table de 2048, Lagrange 6 points | −71 dB | −96 dB | −127 dB |
| Table portée à 8192 points, Hermite 4 points | −108 dB | −121 dB | −134 dB |

- Dans le grave, une image de 2048 points lue telle quelle ne suffit donc pas : il faut suréchantillonner les niveaux de mipmap les plus riches.
- 168 voix d'unisson en Hermite coûtent environ 3 % d'un cœur à 2,1 GHz, sans SIMD explicite.
- Une saturation tanh ×4 sur une scie à 880 Hz replie à −37 dB sans suréchantillonnage, −49 dB en 2×, −71 dB en 4×, −113 dB en 8×.
- Warps à 80 % sur une scie à 440 Hz, avec les formules de la section 7.5 : en 2×, Bend + −80 dB, Bend − −51 dB, Asym −56 dB. En 4× : −101, −84 et −65 dB.
- N'utilise pas de loi en puissance (φ^q) pour Bend et Asym : sa pente infinie replie jusqu'à −30 dB à 880 Hz en 2×.
- Choisis le niveau de mipmap d'après la pente locale de φ', pas seulement d'après la note.

### 5.3 Modulation et lissage

- Calcul des modulations par pas de 16 échantillons, alignés sur le temps absolu et non sur le bloc du DAW, avec interpolation entre deux pas.
- Calcul à l'échantillon quand la source est audio (oscillateur, bruit, filtre) ou quand un LFO dépasse 100 Hz.
- Aucun bruit de « fermeture éclair » sur les niveaux, le pitch, la coupure et la position de wavetable.

## 6. Architecture

```
CMakeLists.txt  cmake/  external/        dépendances en sous-modules épinglés
src/core/       DSP pur, sans interface : oscillateurs, warps, filtres, effets
src/engine/     voix, routage, modulation, arpégiateur, clips
src/params/     registre central des paramètres
src/state/      sérialisation, presets, annulation
src/plugin/     AudioProcessor, bus, MIDI, relation avec le DAW
src/ui/         thème, composants, pages, éditeurs
tools/render/   rendu hors ligne : preset + MIDI → WAV + rapport JSON
tools/shot/     capture PNG de n'importe quelle page de l'interface
tools/factory/  génération reproductible du contenu d'usine
tools/verify.py point d'entrée unique des vérifications (section 11)
tests/          tests du projet, dont tests/nova/ (section 11.1)
```

- **`src/core` ne dépend pas de l'interface** et se teste en ligne de commande.
- **Registre unique des paramètres :** identifiant, nom, plage, courbe, valeur par défaut, unité, modulable ou non, automatisable ou non. L'interface, la matrice, les presets et les tests en découlent. Un identifiant publié n'est jamais renommé ni réutilisé.
- **Automation :** la liste de paramètres vue par le DAW est fixe. Les racks d'effets étant dynamiques, expose un nombre fixe d'emplacements dont le nom et l'affichage suivent le module chargé. Propose le plafond et justifie-le.
- **Unisson en SIMD** (SSE et NEON au minimum, AVX2 choisi à l'exécution), données des voix en tableaux séparés.
- **État versionné**, avec migration des anciennes versions et tests sur des fichiers d'état conservés.
- **Deux outils indispensables dès la phase 0**, pour que tu puisses écouter et voir ton travail :

```
houle-render --preset P --midi M --sr 48000 --block 128 --seconds 8 --out a.wav --report a.json
houle-shot   --page osc|mix|fx|matrix|global --preset P --scale 1.0 --out a.png
```

Le rapport JSON contient au moins : crête, RMS, composante continue, fondamentale détectée, pire composante inharmonique, charge CPU, nombre de NaN. Pour les captures, pars de `Component::createComponentSnapshot`. Sous Linux sans écran, passe par `xvfb-run -a`. Ouvre réellement les captures pour vérifier le rendu.

## 7. Spécification fonctionnelle

### 7.1 Trajet du signal

```
MIDI ─► transposition, gamme ─► arpégiateur ou clips ─► attribution des voix

par voix   OSC A, B, C, SUB, NOISE ─► filtres 1 et 2 (série, parallèle ou contournés) ─► volume (ENV 1)
global     MAIN, BUS 1, BUS 2 ─► un rack d'effets par bus ─► somme ─► volume général ─► sortie
           DIRECT ─► contourne filtres et effets
```

Une modulation propre à une voix (enveloppe, vélocité, note) appliquée à une destination globale, comme un effet, suit la dernière voix jouée.

### 7.2 Oscillateurs A, B, C : réglages communs

Trois oscillateurs identiques. Chacun choisit son moteur : **Wavetable, Multisample, Sample, Granular, Spectral**.

| Réglage | Étendue | Remarques |
|---|---|---|
| On/off | | Un oscillateur coupé ne coûte rien en CPU |
| Octave, demi-ton, fin | ±4, ±12, ±100 cents | |
| Coarse | ±64 demi-tons, continu | Destination principale pour moduler le pitch |
| Mode d'accord | Demi-tons, harmoniques, ratio, pas | Harmoniques et ratio servent à la FM |
| Phase, aléa de phase | 0 à 360°, 0 à 100 % | Option « mémoire » : la note reprend la phase là où l'oscillateur s'était arrêté |
| Niveau, panoramique | | Modulables |
| Suivi du clavier | On/off | Quand il est coupé, option « suivre quand même le pitch bend » pour Sample, Granular et Spectral |
| Unisson | Section 7.4 | |
| Warp 1, Warp 2 | Section 7.5 | |
| Routage | Section 7.11 | |

Menu de chaque module : initialiser, copier et coller avec ou sans ses modulations, échanger avec un autre oscillateur, verrouiller (le réglage survit au changement de preset). On peut aussi glisser un oscillateur sur un autre pour le copier.

### 7.3 Moteur Wavetable

- Jusqu'à 256 images de 2048 échantillons, en flottant 32 bits.
- Position dans la table modulable, avec deux modes : **par paliers** (une image à la fois, comme Serum 1) et **lisse** (interpolation continue entre images, ajoutée par Serum 2).
- Mipmaps limités en bande calculés par FFT, avec fondu entre niveaux. Aucune perte de brillance audible à la frontière de deux niveaux.
- Affichage en 2D (image courante) et en 3D (toute la table), animé par les modulations et par les warps. Glisser verticalement dans l'affichage change la position.
- Menu avec dossiers, flèches précédent et suivant, dossier utilisateur.
- Déposer un fichier audio ou une image PNG sur l'oscillateur propose les modes d'import de la section 7.19.
- Lecture des wavetables WAV courantes : images de 2048 échantillons. Le bloc RIFF `clm `, dont le texte commence par `<!>2048`, indique la taille d'image. C'est un format d'échange que lisent aussi d'autres synthés gratuits comme Surge XT.

### 7.4 Unisson (par oscillateur)

| Réglage | Détail |
|---|---|
| Voix | 1 à 16 |
| Detune | Étendue maximale réglable par oscillateur : 2 demi-tons par défaut, 48 au plus |
| Blend | Équilibre entre voix centrales et latérales, 75 % par défaut. Niveau global compensé selon le nombre de voix |
| Largeur | Étalement stéréo, 0 à 100 % |
| Répartition du detune | Linear, Super, Exp, Inv, Random |
| Empilement | Off, octave ×1, octave ×2, octave + quinte ×1, octave + quinte ×2, centre −12, centre −24 |
| Étalement de position | Chaque voix lit une image différente |
| Étalement de warp | Chaque voix reçoit une quantité de warp différente |

### 7.5 Warps : deux emplacements par oscillateur

Chaque emplacement a un menu, un bouton de quantité et un réglage secondaire qui apparaît quand le mode en a besoin. Un bouton échange les deux. Les warps s'appliquent l'un après l'autre et l'affichage montre le résultat.

Notations : φ est la phase dans [0, 1[, *a* la quantité dans [0, 1], x(φ) l'onde, m(t) le modulateur.

| Groupe | Modes | Définition de départ |
|---|---|---|
| Sync | Dure, fenêtrée | φ' = frac(φ·r), avec r = 16^a. La version fenêtrée atténue la fin du cycle maître, avec une douceur réglable |
| Bend | +, −, ± | φ' = ½·R(2φ, s) sur la première moitié, symétrique sur la seconde, avec R(u, s) = u / (u + (1−u)·s). s = 8^a resserre l'onde vers le centre du cycle (+), s = 8^−a l'étire vers les bords (−). En ±, le centre du bouton est neutre |
| PWM | | φ' = φ/(1−a), puis maintien en fin d'onde. *a* plafonné à 0,98 |
| Asym | +, −, ± | φ' = R(φ, s) : s > 1 pousse toute l'onde vers la droite, s < 1 vers la gauche |
| Flip | | Polarité inversée à partir d'un point du cycle fixé par *a* |
| Mirror | | La seconde moitié du cycle est le miroir de la première. *a* agit comme Asym sur les deux moitiés |
| Remap | 1 à 4 | φ' = (1−a)·φ + a·C(φ), où C est une courbe que l'utilisateur dessine : libre, en miroir, sinusoïdale, répétée 4 fois |
| Quantize | | φ' = floor(φ·N)/N, avec N décroissant quand *a* augmente |
| Odd/Even | | 2·[(1−a)·impair + a·pair], avec impair = (x(φ) − x(φ+½))/2 et pair = (x(φ) + x(φ+½))/2. À *a* = ½ on retrouve l'original |
| Filtre | LP, HP | Filtre par oscillateur, coupure = *a*, suivi de clavier, résonance en secondaire |
| Distorsion | Tube, douce, dure, diode, repliement linéaire, repliement sinus, redressement, asymétrique, réduction d'échantillonnage | *a* = gain d'entrée, niveau compensé |
| FM | Depuis un autre oscillateur, Sub, Noise, Filtre 1, Filtre 2 | Vraie modulation de fréquence, passage par zéro compris, justesse conservée |
| PD | Mêmes sources, plus soi-même | φ' = φ + profondeur·m(t). C'est ce que faisait le mode « FM » de Serum 1 |
| AM, RM | Mêmes sources | AM : x·(1 − a + a·(1+m)/2). RM : x·(1 − a + a·m) |

- Si deux oscillateurs se modulent mutuellement, applique un retard d'un échantillon sur la boucle.
- Le modulateur est la somme mono de l'oscillateur source, pour la même note.
- Sample et Multisample utilisent filtre, distorsion, FM, PD, AM et RM. Granular aussi, avec un aléa par grain. Spectral a ses propres warps (section 7.8).

### 7.6 Moteurs Sample et Multisample

**Sample**

- Points de début et de fin, points de boucle, tous modulables. Fondu de boucle. Accrochage aux passages par zéro et recherche automatique d'une boucle propre.
- Modes de lecture : une fois, boucle avant, boucle arrière, aller-retour, et un mode où la fin du son repart en avant-arrière pour l'étirer en temps réel (« tails »).
- Réglage de vitesse séparé du pitch, modulable, pour les effets d'arrêt de bande.
- Découpage en tranches, automatique (transitoires, grille) ou manuel, une tranche par touche. Le découpage peut produire un clip qui rejoue le rythme d'origine.
- Commande « Convertir en wavetable ».

**Multisample**

- Lecture des fichiers SFZ : `<control>`, `<global>`, `<group>`, `<region>`. Au minimum les opcodes de fichier, plages de notes et de vélocité, note de base, accord, volume, panoramique, boucle, début et fin, alternance (round robin), enveloppe d'amplitude.
- Chargement en tâche de fond. Un fichier manquant déclenche un message clair et une recherche dans un autre dossier, jamais un blocage.

Formats audio : WAV, AIFF, FLAC, OGG, MP3.

### 7.7 Moteur Granular

| Réglage | Aléa par grain | Détail |
|---|---|---|
| Scan | | Vitesse et sens de la tête de lecture, 0 = figée |
| Position | oui | Décalage de lecture |
| Densité | | Nombre de grains superposés |
| Longueur | oui | De 1 ms à 1 s, option de suivi du clavier |
| Sens | oui | Avant, arrière, proportion des deux |
| Hauteur | oui | En demi-tons |
| Panoramique | oui | |
| Fenêtre | | Forme et quantité, de très douce à presque carrée |

Jusqu'à 256 grains simultanés par oscillateur. Unisson et deux warps disponibles. L'affichage montre la tête de lecture et chaque grain sur la forme d'onde.

### 7.8 Moteur Spectral

- Analyse au chargement (transformée à court terme, suivi des harmoniques, détection des transitoires), resynthèse harmonique en temps réel.
- Vitesse de lecture indépendante de la hauteur, jusqu'à l'arrêt complet sur un instant.
- Bornes de fréquence basse et haute. Décalage de timbre (formants) réglable et modulable. Dosage des transitoires.
- Warps spectraux : Bend ± et Smear (étalement) au minimum. Ajoute décalage, étirement et seuil par bande si le résultat est bon.
- Import d'une image PNG comme spectrogramme.
- Affichage du spectrogramme avec tête de lecture.

### 7.9 Sub et Noise

**Sub :** sinus, carré arrondi, triangle, scie, carré, impulsion. Octave, niveau, panoramique, sortie directe.

**Noise :** lecteur stéréo de bruits (fichiers) plus bruits calculés : blanc, rose, brun, Geiger. Une fois ou en boucle, début, aléa de début, suivi du clavier, hauteur, accord fin, niveau, panoramique, sortie directe.

Les deux peuvent servir de modulateurs pour FM, PD, AM et RM.

### 7.10 Filtres 1 et 2

Réglages : type, coupure (8 Hz à 22 kHz), résonance, drive avec mode « clean », réglage contextuel VAR dont le nom change selon le type, décalage gauche/droite de la coupure, mix, niveau, suivi du clavier, sources A/B/C/Sub/Noise. La courbe de réponse s'affiche en direct et se règle à la souris (horizontal : coupure, vertical : résonance).

Structures à retour sans délai (TPT/ZDF), non-linéarités suréchantillonnées. Balayage rapide de la coupure sans clic ni instabilité.

| Famille | Types | VAR |
|---|---|---|
| Échelle (Serum : MG Low) | LP 6, 12, 18, 24 dB/oct | Saturation de la boucle de résonance |
| À variable d'état | LP et HP 6, 12, 18, 24 ; BP, Peak, Notch 12 et 24 | Saturation de la boucle de résonance |
| Doubles | LP+HP, LP+BP, LP+Peak, LP+Notch, HP+BP, HP+Peak, HP+Notch, BP+Peak, BP+Notch, Peak+Peak, Peak+Notch, Notch+Notch | Fréquence du second filtre |
| Morphing | LP–BP–HP, LP–Peak–HP, LP–Notch–HP, BP–Peak–Notch | Position du morphing |
| Peignes, flangers, phasers | Pour chacun : réinjection filtrée LP, HP, ou HP+LP | Fréquence ou largeur du filtre de réinjection |
| Égaliseurs | Plateau grave, cloche, plateau aigu | Gain en dB |
| Divers | Modulation en anneau simple et double, échantillonneur-bloqueur (2 variantes), grappe de peignes, grappe de passe-tout, réverb, LP saturé (Serum : French LP), LP analogique franc (German LP), renfort de basse (Add Bass), formants (3 jeux), réjecteur de bande, peignes saturés, réinjection hurlante (Scream) | Amortissement, dosage du signal direct, décalage des formants ou réinjection, selon le type |
| Ajouts de Serum 2 | Style Wasp, filtre de DJ (LP à gauche, HP à droite), diffuseur à étages réglables, échelle à transistors, échelle « acid », échelle à diodes style EMS, échelle sale, double peigne, multimode à mélange de pôles (Exp MM), passe-bande du même style (Exp BPF), filtre dessiné (PZ SVF) | Selon le type |

**Filtre dessiné :** quatre états placés aux coins d'un carré, chacun composé d'éléments déplaçables (LP, HP, BP, notch, cloche). Un point X/Y modulable passe de l'un à l'autre. Presets pour un état seul ou pour les quatre.

Donne à chaque type un nom propre au projet, court et parlant.

### 7.11 Mixeur

Une tranche par source : OSC A, B, C, Sub, Noise, Filtre 1, Filtre 2, Bus 1, Bus 2, Main, Direct. Chacune a niveau, panoramique, coupure du son, vumètre et routage.

- Chaque oscillateur va vers Filtre 1, Filtre 2, un dosage continu entre les deux, ou les contourne.
- Filtre 1 peut alimenter Filtre 2 (série) ou aller directement vers un bus (parallèle).
- Sources et filtres s'envoient vers Main, Bus 1, Bus 2 ou Direct, avec dosage en pourcentage.
- Les effets de chaque bus sont visibles et désactivables depuis cette page.

Teste au moins ce cas : A et B dans le filtre 1 vers Main ; C dans le filtre 2 vers Bus 1 ; Noise vers Bus 2 sans effet.

### 7.12 Effets

Trois racks : Main, Bus 1, Bus 2. On ajoute les modules dans l'ordre voulu, plusieurs fois le même si besoin, et on les réordonne en les glissant. Chaque module a on/off, mix, presets, et tous ses réglages sont modulables. On peut aussi enregistrer un rack complet.

| Module | Contenu |
|---|---|
| Distortion | Tube, douce, dure, 2 diodes, repliement linéaire, repliement sinus, « zero-square », réduction d'échantillonnage, asymétrique, redressement, sine shaper, overdrive, courbe dessinée, courbe dessinée asymétrique (deux courbes que l'on mélange). Drive, décalage continu. Filtre avant ou après : fréquence, Q, passage continu LP–BP–HP |
| Flanger | Synchro BPM, vitesse, profondeur, réinjection, phase stéréo |
| Phaser | Idem, plus fréquence centrale et nombre d'étages |
| Chorus | 4 voix. Synchro, vitesse, deux retards, profondeur, réinjection, filtre LP |
| Delay | Temps gauche et droite, synchro et décalage, lien, réinjection, filtre (fréquence, Q), modes normal, ping-pong et tap→delay, qualité HQ |
| Compressor | Seuil, ratio jusqu'au limiteur, attaque, relâchement, gain. Mode 3 bandes avec compression vers le bas et vers le haut. Affichage de la réduction |
| Reverb | Cinq caractères : plaque, hall, vintage et deux algorithmes créatifs (Serum : Basin, Nitrous). Taille, durée, pré-délai, coupe-bas, coupe-haut, amortissement, largeur, modulation |
| EQ | Deux bandes. Grave : plateau, cloche ou HP. Aigu : plateau, cloche ou LP. Fréquence, Q, gain, courbe éditable, spectre |
| Filter | Tous les types de la section 7.10 |
| Micro-chorus et élargisseur (Serum : Hyper/Dimension) | Micro-chorus : 0 à 7 voix, vitesse, detune, redéclenchement. Élargisseur : 4 lignes à retard en opposition de phase, taille. Un mix pour chaque partie |
| Décaleur de fréquence (Serum : Bode) | Décalage en Hz, bandes haute et basse, retard avec réinjection |
| Convolution | Réponse impulsionnelle chargée par glisser-déposer, pré-délai, longueur, coupe-bas, coupe-haut, gain. Partitionnée, sans latence ajoutée |
| Utility | Gain, panoramique, largeur, mono sous une fréquence, inversion de phase, échange gauche/droite, filtre de composante continue |

**Trois séparateurs :** grave/aigu, grave/médium/aigu, centre/côtés. Chaque voie contient sa propre chaîne de modules. Voies recombinées sans effet = signal d'origine, à la phase près.

### 7.13 Enveloppes

Quatre enveloppes AHDSR (attaque, maintien, déclin, soutien, relâchement), avec courbure réglable par segment.

- ENV 1 pilote toujours le volume et reste disponible comme source.
- Temps de 0 à 32 s, ou synchronisés au tempo.
- Édition à la souris sur la courbe, zoom automatique ou manuel, point lumineux qui suit la voix.
- Option qui inverse le comportement legato, enveloppe par enveloppe.
- Preset de départ : attaque 0,5 ms, maintien 0, déclin 1 s, soutien 0 dB, relâchement 15 ms.

### 7.14 LFO

Dix LFO. Six visibles, les suivants apparaissent quand le précédent est utilisé.

| Aspect | Détail |
|---|---|
| Type | Dessiné, Path, Chaos Lorenz, Chaos Rössler, Sample & Hold |
| Déclenchement | Libre, redéclenché par note, enveloppe (une seule lecture, avec points de boucle). Choix indépendant du type |
| Vitesse | 0,01 à 100 Hz, option ×10 jusqu'à 1000 Hz, ou synchro BPM de 1/256 à 32 mesures avec triolet et pointé |
| Calage | Phase de départ modulable, ancrage à la position du DAW, suivi du swing |
| Forme du mouvement | Montée progressive, retard, lissage, sens avant, arrière ou aller-retour |
| Portée | Par voix ou commun à toutes |

- **Dessiné :** points ajoutés et supprimés par double-clic, courbure par segment, sélection multiple, grilles X et Y indépendantes, accrochage, outils pas, rampe, triangle et sinus. Bibliothèque de formes avec enregistrement.
- **Path :** tracé libre dans un carré, dont les sorties X et Y sont deux sources distinctes.
- **Chaos :** sorties X et Y distinctes, affichage de la trajectoire.
- Copie d'un LFO à l'autre en glissant son onglet avec Alt.

### 7.15 Autres sources, macros et matrice

**Sources :** ENV 1 à 4, LFO 1 à 10 (X et Y quand ils existent), macros 1 à 8, vélocité, vélocité de relâchement, note, molette, pitch bend, aftertouch de canal et par note, axes MPE, deux aléas par note, numéro de voix, constante, sorties audio des oscillateurs, du bruit et des filtres, pistes d'expression de l'arpégiateur et des clips.

**Macros :** huit, nom modifiable, utilisables comme source et comme destination, attribuables à un contrôleur MIDI. Commande « appliquer puis supprimer » qui fige la valeur actuelle dans les réglages visés.

**Matrice :** 64 lignes. Colonnes : active, source, courbe de la source, quantité (−100 à +100 %), unipolaire ou bipolaire, destination, source auxiliaire qui multiplie, courbe de l'auxiliaire, inversion. Tri, réorganisation par glisser-déposer, suppression, désactivation ligne par ligne, animation de chaque ligne en direct.

Toute destination reçoit autant de modulations que nécessaire. Elles s'additionnent, puis la valeur est bornée.

### 7.16 Voix et portamento

- Polyphonie réglable de 1 à 32 notes, compteur de voix visible. Vol de voix : d'abord les notes relâchées les plus anciennes, puis les plus faibles, avec fondu de quelques millisecondes.
- Mono, legato, option « une seule voix par hauteur ».
- Portamento : durée, courbure, toujours ou seulement en legato, durée proportionnelle à l'intervalle.
- **Variation par voix :** cycle de 1 à 8 pas appliqué aux notes successives. Chaque pas décale panoramique, accord, coupure et temps d'enveloppe.
- **Zones :** plage de notes et de vélocité pour chaque oscillateur et pour l'arpégiateur.
- **Clavier affiché :** jouable, transposition sur deux octaves, tonalité et gamme applicables au MIDI entrant et à la sortie de l'arpégiateur et des clips, swing général.

### 7.17 Arpégiateur

- Formes : montant, descendant, aller-retour (avec et sans répétition des extrêmes), convergent, divergent, aléatoire, aléatoire sans répétition, accord, ordre joué, motif personnel.
- **Éditeur de motif :** par pas, note de l'accord, octave, vélocité, durée, liaison, probabilité, glissement de hauteur et expression.
- Réglages : vitesse, transposition (pas et étendue), décalage de départ, nombre de répétitions, durée de note, probabilité, évolution de la vélocité dans le temps, mode de redéclenchement, maintien.
- Banque de 12 emplacements, déclenchables par des notes MIDI dans une octave choisie.
- Sortie MIDI vers le DAW.

### 7.18 Clips

- Banque de 12 clips, déclenchables par notes MIDI, avec calage du départ sur la grille du morceau.
- Piano roll : grille libre, gamme, début de lecture et boucle, sélection multiple, copier-coller, import et export de fichiers MIDI par glisser-déposer.
- Plusieurs pistes d'automation par clip : vélocité, macros, autres paramètres.
- Enregistrement en superposition ou en prolongement du clip.
- Lecture en boucle, une seule fois, ou par tranches dans un ordre aléatoire.
- Transposition par la note jouée. Sortie MIDI.

### 7.19 Éditeur de wavetables

- **Images :** vignettes, sélection multiple, réorganisation, insertion, suppression, tri selon plusieurs critères spectraux, ordre inversé.
- **Dessin :** ligne plate, pentes, sinus, demi-sinus, courbes, interpolation, bruit, retouche douce, avec grille réglable.
- **Spectre :** barres d'amplitude et de phase par harmonique, éditables. Générer une scie, effacer grave ou aigu, garder pairs ou impairs, octave, aléas, atténuation progressive.
- **Formules :** variables `x` (−1 à 1), `w` (0 à 1), `y` et `z` (numéro d'image, 0 à 1 et −1 à 1), `q` (harmonique, 1 à 512), `in` (valeur actuelle), `sel` (image sélectionnée), `rand`, `pi`, `e`. Opérateurs arithmétiques, comparaisons, `&&`, `||`, ternaire. Fonctions trigonométriques et hyperboliques, `log`, `ln`, `log2`, `log10`, `exp`, `sqrt`, `sign`, `rint`, `abs`, `min`, `max`, `sum`, `avg`. Analyseur écrit pour le projet, borné en temps, sans exécution de code. Une erreur de syntaxe s'affiche à l'endroit concerné.
- **Traitements**, sur une image ou toutes : normaliser, retirer le continu, retirer la fondamentale, fondus de bords, inversions, calage au passage par zéro, filtrage, réduction de résolution, redimensionnement, génération de PWM, alignement des phases.
- **Morphing entre images :** fondu, spectral, spectral à phases nulles, spectral à fondamentale en phase nulle.
- **Import audio :** taille fixe d'après la hauteur moyenne ; suivi de la hauteur avec ou sans calage au zéro ; taille fixe saisie en échantillons ou en note ; analyse FFT 256, 512, 1024 ou 2048 ; estimation spectrale.
- **Import d'image :** PNG lu en lignes.
- **Export :** WAV mono 32 bits flottant, 2048 échantillons par image, avec le bloc `clm `, réutilisable dans d'autres synthés.
- Commande qui rééchantillonne le patch en cours, ou un oscillateur avec ses warps, dans une nouvelle wavetable.
- Annulation illimitée pendant la session, écoute en direct sur les notes tenues.

### 7.20 MPE, accordage et réglages globaux

- **MPE :** pitch bend par note, pression et axe vertical comme sources, étendue réglable. Le wrapper VST3 de JUCE 9.0.7 ne gère pas Note Expression : le MPE passe par du MIDI sur plusieurs canaux. Vérifie le comportement dans plusieurs DAW et documente-le.
- **Accordage :** fichiers Scala (`.scl`, `.kbm`), MTS-ESP, réglage de A4.
- **Suréchantillonnage :** 1×, 2× (par défaut), 4×, avec un réglage distinct pour le rendu hors ligne. Latence déclarée au DAW si elle n'est pas nulle.
- **Préférences** (communes à toutes les instances) : taille d'interface par défaut, vue 2D ou 3D, infobulles, comportement de la molette, dossiers de contenu.
- **Glisser vers le DAW :** exporter en WAV ce qui vient d'être joué, en le glissant depuis le plugin.

### 7.21 Presets et navigateur

- Format propre au projet : `.houle`, conteneur unique avec données structurées, version, métadonnées. Le contenu utilisateur (wavetables, samples, réponses impulsionnelles) peut être intégré au preset ou référencé.
- Navigateur : recherche instantanée, catégories, étiquettes, auteur, notes, favoris, arborescence, packs.
- Préécoute d'un preset sans quitter la page, avec un clip au choix, macros réglables pendant l'écoute.
- Preset aléatoire et hybride de deux presets, en respectant les modules verrouillés.
- Preset « Init » toujours accessible. Changement de preset sans clic. Survol du nom et molette pour défiler.
- Import et export de packs `.zip`. Un fichier abîmé ou manquant produit un message utile.
- Emplacements : dossier Documents sous Windows, `~/Music/Houle` sous macOS, `$XDG_DATA_HOME/houle` sous Linux.

## 8. Interface

### 8.1 Organisation

Pages **OSC, MIX, FX, MATRIX, GLOBAL**, plus les panneaux **ARP** et **CLIP** et l'éditeur de wavetables en plein écran. En-tête commun : preset, annuler et rétablir, volume, pages. Bandeau commun en bas : modulateurs, macros, clavier.

Un habitué de Serum doit retrouver chaque fonction par son nom et sa logique. La composition, elle, est la tienne :

- les trois oscillateurs restent visibles ensemble, et celui qu'on édite s'agrandit ;
- le trajet du signal est dessiné : on voit d'un coup d'œil si les filtres sont en série ou en parallèle, et où va chaque source ;
- les modulateurs sont des onglets que l'on saisit, avec le nombre de destinations affiché.

### 8.2 Gestes

| Geste | Effet |
|---|---|
| Glisser un modulateur sur un réglage | Crée la modulation. Les destinations possibles s'éclairent pendant le geste |
| Glisser le bord de la bande de modulation | Change la profondeur |
| Alt + glisser la bande | Bascule entre unipolaire et bipolaire |
| Glisser verticalement | Change la valeur. Avec Maj : réglage fin |
| Double-clic | Saisie au clavier, avec unités (`440 Hz`, `1/8`, `-6 dB`) |
| Ctrl/Cmd + clic | Valeur par défaut |
| Molette | Réglage par pas |
| Clic droit | Liste des modulations (désactiver, retirer, voir dans la matrice), assignation MIDI, verrou |
| Ctrl/Cmd + Z | Annule tout, y compris un dessin de courbe ou un chargement de preset |

### 8.3 Direction visuelle

Idée directrice : un instrument de bord, comme un marégraphe. On y lit des niveaux et des courbes.

- **Élément signature, le « flotteur » :** à la place d'un potentiomètre à aiguille, un disque dans lequel un niveau monte et descend. Le geste vertical suit le niveau. La modulation est une bande colorée sur le bord du disque, avec un repère mobile pour la valeur en cours.
- **Palette :** fond `#10201B`, panneaux `#18302A`, texte `#EEF3E6`, texte secondaire `#A9BDB0`, formes d'onde `#CFE8B5`, sélection et action `#FF7A3D`. Chaque modulateur a sa couleur, reprise partout où il agit. Tous les textes gardent un contraste d'au moins 4,5:1.
- **Typographie :** B612 pour les libellés, B612 Mono pour les valeurs. C'est une police conçue pour les écrans de cockpit, lisible en petit.
- **Wavetable en 3D :** représentée comme un relief de fond marin, avec des lignes de niveau.
- Pas de texture imitant du métal ou du plastique, pas de reflet, pas de vis.
- Les animations montrent un état réel du son. Option pour les réduire.

### 8.4 Technique

- Interface vectorielle, taille libre de 75 à 200 %, nette sur écran haute densité, taille mémorisée.
- 60 images par seconde visées pour les affichages animés, en ne redessinant que les zones qui changent. L'interface fermée ne coûte rien.
- Infobulles rédigées pour ce projet. Navigation au clavier et noms accessibles aux lecteurs d'écran sur tous les réglages.
- Plusieurs instances ouvertes en même temps sans interférence.

## 9. Contenu d'usine

Tout est original et publié sous CC0. Ce qui se calcule est généré par des scripts versionnés dans `tools/factory/`, à graines fixées, donc reproductible.

| Contenu | Quantité pour la 1.0 | Méthode ou répartition |
|---|---|---|
| Wavetables | 80 | Additif, FM, formants, repliement, chaos, imitation d'oscillateurs analogiques, tables signature |
| Bruits | 30 | Synthèse et filtrage |
| Réponses impulsionnelles | 20 | Modèles calculés d'espaces, de plaques et de ressorts |
| Formes de LFO et motifs d'arpège | 60 | Écrits à la main |
| Presets | 200 | Basses, leads, pads, plucks, claviers, percussions, textures, séquences |

- Chaque preset a un nom original, une catégorie, des étiquettes, au moins 4 macros utiles et une réponse à la vélocité ou à la molette.
- Contrôle automatique : crête entre −12 et −3 dBFS sur une phrase de référence, pas de silence, pas de composante continue, queue qui s'éteint.
- Pas de banque multisample fournie. Liste des banques CC0 existantes dans `docs/POUR_MOI.md`, sans les intégrer.

## 10. Phases

Chaque phase se termine quand tous ses critères sont verts. À la fin de chaque phase, rejoue aussi tous les scénarios Nova déjà ouverts (section 11.1).

| Phase | Contenu | Critères de sortie |
|---|---|---|
| **0. Fondations** | Dépôt, CMake, JUCE épinglé, plugin minimal VST3 + Standalone, CI sur les trois systèmes, Catch2, `houle-render`, `houle-shot`, `tools/verify.py`, `CLAUDE.md`, règles, sous-agent de relecture, étude du code de Nova | CI verte sur les trois systèmes. pluginval niveau 10 réussi sur les trois. Un WAV et un PNG produits par les outils, ouverts et commentés. `docs/nova.md` écrit, scénarios N1 et N2 joués |
| **1. Un oscillateur qui sonne** | Moteur Wavetable, mipmaps, unisson, phase, polyphonie, ENV 1, page OSC pour l'oscillateur A | `alias_wavetable`, `block_invariance`, `cpu_idle` verts. Zéro allocation sur le thread audio |
| **2. Modulation** | ENV 2 à 4, LFO dessinés, macros, matrice, glisser-déposer, sources MIDI, annulation, chemin à l'échantillon | Tout paramètre modulable répond à la bonne profondeur. `state_roundtrip` vert |
| **3. Filtres** | Deux filtres, série et parallèle, familles échelle, variable d'état, doubles et morphing, puis les autres | Réponses mesurées comparées à la théorie. `filter_tuning` vert. Balayages rapides stables |
| **4. Sources complètes** | Oscillateurs B et C, Sub, Noise, tous les warps, deux emplacements, FM, PD, AM, RM | `alias_warp`, `param_has_effect`, `cpu_heavy` (sans effets) verts |
| **5. Effets de base** | Rack Main et 10 modules : distorsion, flanger, phaser, chorus, delay, compresseur, reverb, EQ, filtre, micro-chorus et élargisseur | `alias_drive` vert. Réordonner ou ajouter un module pendant la lecture ne fait pas de clic |
| **6. Éditeur de wavetables** | Section 7.19 complète | Import, édition, export puis réimport sans perte. Un fichier WAV avec bloc `clm ` d'une autre source se charge correctement |
| **7. Presets et version 0.5** | Navigateur, verrous, contenu : 40 wavetables et 80 presets, finition visuelle, installateurs provisoires | **L'essentiel de Serum 1 est couvert.** `fuzz` vert. Scénarios N1 à N10 joués |
| **8. Mixeur et nouveautés d'effets** | Page MIX, Bus 1 et 2, séparateurs, décaleur de fréquence, convolution, utility, filtres ajoutés par Serum 2, LFO Path, Chaos et S&H | Le cas de routage de la section 7.11 est exact. Séparateurs transparents au repos |
| **9. Sample et Multisample** | Section 7.6 | Fichiers SFZ de plusieurs provenances lus correctement. Chargement pendant la lecture sans coupure |
| **10. Granular et Spectral** | Sections 7.7 et 7.8 | 256 grains dans le budget CPU annoncé. Analyse puis resynthèse neutre proche de l'original |
| **11. Arpégiateur et clips** | Sections 7.17 et 7.18, zones, gammes, sortie MIDI | Placement exact à l'échantillon, y compris quand le DAW boucle, saute ou change de tempo |
| **12. Version 1.0** | MPE, accordage, accessibilité, contenu complet, optimisation, documentation, installateurs | Tous les seuils de la section 5.2 et toute la section 12 |

Conseils pour la phase 0 :

- Sous Linux, JUCE 9 demande aussi `libxi-dev` et `libegl-dev`. La liste complète est dans `docs/Linux Dependencies.md` du dépôt JUCE.
- Désactive ce qui ne sert pas : `JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`, `JUCE_VST3_CAN_REPLACE_VST2=0`.
- La première compilation est longue (environ 7 minutes sur 2 cœurs pour un squelette). Active ccache ou sccache, en local et en CI.

## 11. Tests

Un seul point d'entrée, qui marche sur les trois systèmes :

```
python tools/verify.py             tests locaux, pluginval, validator VST3
python tools/verify.py --phase N   critères de la phase N et de toutes les précédentes
python tools/verify.py --nova      scénarios de la section 11.1
python tools/verify.py --final     tout ce qui précède, plus les contrôles de fin
```

Il affiche une ligne par test avec la valeur mesurée, le seuil et le résultat. Il se termine par un code différent de 0 au moindre échec, y compris si un test est absent ou ignoré. `--final` contrôle aussi que :

- la CI du commit courant est verte sur Windows, macOS et Linux (via `gh`) ;
- `docs/PROGRESS.md` ne contient plus de ligne « partiel » ou « à faire » ;
- `SPEC.md` est identique à sa version du premier commit.

Contenu des vérifications :

- **Rapides** (moins d'une minute, à lancer après chaque changement) : unitaires, thread audio, aliasing, sauvegarde.
- **Complètes** (fin de phase et CI) : tout le tableau 5.2, comparaison à des rendus de référence avec tolérance (écart RMS ≤ −80 dB), analyseurs mémoire et concurrence.
- **Validation VST3 :** `pluginval --strictness-level 10 <plugin>` et le `validator` du SDK Steinberg. Sous Linux sans écran, via `xvfb-run -a`.
- **Interface :** captures de toutes les pages à 75, 100 et 200 %, ouvertes et vérifiées : débordements, textes coupés, alignements.
- **Écoute humaine :** à la fin des phases 1, 3, 5, 7, 10 et 12, ajoute à `docs/POUR_MOI.md` une courte liste de choses à écouter et à essayer, avec les fichiers à ouvrir. N'attends pas ma réponse.
- Un bug corrigé laisse toujours un test qui l'aurait détecté.

### 11.1 Tests dans Nova

Nova est le DAW que je suis en train de construire. C'est l'hôte de référence du projet, mais il est lui-même en chantier : il peut avoir des bugs ou des fonctions manquantes.

**En phase 0**, lis le code de Nova et écris `docs/nova.md` : comment le compiler, le lancer, lui faire charger un VST3, le piloter sans interface, et ce qu'il ne sait pas encore faire.

**Pour le piloter**, dans cet ordre de préférence :

1. sa ligne de commande, son mode sans interface ou son API de test, s'ils existent ;
2. un petit programme dans `tests/nova/` qui utilise directement le moteur audio et le chargeur VST3 de Nova, sans modifier son code ;
3. l'application elle-même, lancée normalement, avec captures d'écran.

Travaille avec un dossier de projets de test séparé, jamais avec mes projets.

| N° | Scénario | Dès la phase | Résultat attendu |
|---|---|---|---|
| N1 | Détecter et charger le plugin | 0 | Trouvé dans la liste, nom et catégorie corrects, instance créée sans erreur |
| N2 | Ouvrir, redimensionner et fermer l'interface 20 fois | 0 | Ni plantage ni fuite mémoire, capture non vide |
| N3 | Jouer une séquence MIDI | 1 | Rendu de Nova identique à celui de `houle-render`, écart ≤ −80 dB |
| N4 | Changer la fréquence d'échantillonnage et la taille de bloc, projet ouvert | 1 | Justesse conservée, ni plantage ni son bloqué |
| N5 | Sauver le projet, quitter Nova, rouvrir | 2 | Tous les réglages retrouvés, rendu identique |
| N6 | Écrire puis relire l'automation d'une macro et d'un réglage | 2 | Valeurs suivies, affichage du plugin à jour |
| N7 | Tempo variable, boucle, saut de position | 2 | LFO synchronisés, puis arpégiateur et clips, toujours calés |
| N8 | Comparer lecture en temps réel et export | 3 | Même rendu, aux sources aléatoires près |
| N9 | Huit instances en même temps | 5 | Aucune interférence, charge CPU proportionnelle |
| N10 | Changer de preset pendant la lecture, pendant 10 minutes | 7 | Ni clic, ni plantage, ni mémoire qui grossit |
| N11 | Envoyer la sortie MIDI de l'arpégiateur vers une autre piste | 11 | Notes reçues au bon moment |
| N12 | Jouer en MPE | 12 | Pitch bend, pression et axe vertical par note |

**Quand un scénario échoue**, rejoue-le dans un second hôte (pluginval, un petit hôte JUCE écrit pour les tests, ou un autre DAW installé) :

- il échoue aussi : le défaut vient du plugin, corrige-le ;
- il passe : vérifie ce que dit la spécification VST3. Si Nova s'en écarte, ou si la fonction n'y existe pas encore, marque le scénario « bloqué par Nova » et décris le problème dans `docs/nova-bugs.md` : étapes, attendu, obtenu, fichier et ligne suspects dans Nova, correction proposée.

N'écris rien dans le dépôt de Nova. Un scénario ne peut être « bloqué par Nova » qu'avec la preuve qu'il passe ailleurs. Rejoue les scénarios bloqués à chaque fin de phase, car Nova évolue.

## 12. Livraison de la 1.0

- **Windows :** installateur et zip, installation dans `C:\Program Files\Common Files\VST3`.
- **macOS :** `.pkg` universel, installation dans `/Library/Audio/Plug-Ins/VST3`. Signature et notarisation si je fournis un compte Apple Developer. Sinon, documente comment autoriser un plugin non signé.
- **Linux :** archive et script d'installation vers `~/.vst3`.
- Page de version GitHub avec sommes SHA-256, journal des changements, licences des dépendances.
- README avec captures, installation, compilation, limites connues. Guide utilisateur court, rédigé pour ce projet.
- Le terme et le logo VST ne s'emploient que selon les règles d'usage de Steinberg.

## 13. Hors périmètre avant la 1.0

AU (nécessaire pour Logic), AAX, CLAP, LV2, version effet seul, thème clair, tablette, boutique de presets, comptes, fonctions en ligne, lecture des presets de Serum. Garde simplement une architecture qui n'interdit pas les cinq premiers.

## 14. Points à confirmer

Je n'ai pas trouvé de source publique précise pour ces valeurs. Elles sont des choix de départ : compare-les au manuel officiel et corrige dans `docs/DECISIONS.md`.

- Nombre de lignes de la matrice (64 ici) et nombre maximal de modules par rack.
- Étendue exacte des réglages de hauteur, polyphonie maximale, durée maximale et temps par défaut des enveloppes.
- Liste exacte des formes d'arpège et des réglages par pas.
- Warps spectraux au-delà de Bend et Smear.
- Comportement des filtres Exp MM et Exp BPF. Mon interprétation est un multimode à mélange de pôles.
- Réglages propres aux réverbs Basin et Nitrous.
- Formules des warps de la section 7.5 : elles donnent le comportement décrit publiquement, pas la courbe exacte de Serum. Ajuste-les à l'écoute.

## 15. Sources

**Serum**

- Manuel de Serum 2 (PDF officiel) : https://xferrecords.com/manual/serum-2
- Manuel en ligne : https://xferrecords.com/web-manual/serum-2/welcome
- Nouveautés de Serum 2 (PDF officiel) : https://static.xferrecords.com/Serum%202%20What's%20New.pdf
- Page produit : https://xferrecords.com/products/serum-2
- Types de filtres : https://www.edmprod.com/serum-2-filters/
- Warps FM, PD, AM, RM : https://monosounds.studio/serum-2-fm-synthesis/
- Modes de LFO : https://monosounds.studio/serum-2-lfo-modes/
- Granular : https://www.noiseharmony.com/post/serum-2-granular-oscillator
- Arpégiateur : https://www.edmprod.com/serum-2-arpeggiator/

**Technique**

- JUCE : https://github.com/juce-framework/JUCE (licence : `LICENSE.md`, tarifs : https://juce.com/get-juce/)
- Licence du SDK VST3 et règles d'usage de la marque : https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/Index.html
- pluginval : https://github.com/Tracktion/pluginval
- Bonnes pratiques Claude Code : https://code.claude.com/docs/en/best-practices

## 16. Première action attendue

1. Lis ce document en entier.
2. Note dans `docs/DECISIONS.md` ce qui te paraît ambigu, risqué ou contradictoire, avec le choix que tu fais pour chaque point.
3. Commence la phase 0 tout de suite, puis enchaîne.
