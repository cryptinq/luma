# Phase 7 : presets, navigateur, premier contenu

Sections 7.21, 8.2 (verrou), 8.3, 9, et ce qui restait de 7.2 (verrou de module) et 7.12 (presets de module et de rack). Critères : `fuzz` vert, N1 à N10, version 0.5 préparée (non publiée).

1. **Contenu calculé** : `tools/factory/wavetables.txt` (une formule de l'éditeur par table) et `tools/factory/presets.txt` (écrits à la main), embarqués dans le binaire. Une table est calculée à la première demande, puis gardée. L'état la cite par son nom : un projet ne pèse rien de plus.
2. **Fichier `.houle`** (`src/state/Preset`) : l'état existant, plus les métadonnées (nom, catégorie, étiquettes, auteur, notes). Contenu utilisateur intégré, ou référencé par un chemin relatif au dossier de Houle. Les métadonnées se lisent sans décoder le son. Écriture par fichier temporaire.
3. **Bibliothèque** (`src/state/Library`) : usine et dossiers, lue en tâche de fond ; favoris ; packs `.zip` (import protégé contre les chemins sortants et les archives démesurées, export d'un dossier).
4. **Verrous** : un module verrouillé survit au changement de preset, à l'aléatoire et à l'hybride. Ils appartiennent au projet.
5. **Changement sans clic** : le son en cours s'éteint en quelques millisecondes avant que le nouveau s'installe. Mesure `preset_change`.
6. **Navigateur** : page plein écran, clavier visible. Recherche, catégories, étiquettes, favoris, dossiers, notes, préécoute avec un clip au choix, macros sous la main, aléatoire, hybride.
7. **Contrôle des presets** : `houle-factory` rend une phrase de référence et vérifie crête, silence, composante continue et queue. Test `factory_presets`.
8. **Finition** : aspect, installateurs provisoires (Linux d'abord), scénario N10, test `fuzz` de 10 minutes de son.
