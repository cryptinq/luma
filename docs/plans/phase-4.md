# Phase 4 : sources complètes

Sections 7.2 (accord, menus), 7.4 (étalement de warp), 7.5, 7.9 de la SPEC.

1. **Cœur** : `Warp` (coefficients, courbes Remap), chemin déformé de `WavetableOsc` (phase en flottant, niveau de mipmap choisi d'après la pente locale), `Sample` (lecteur stéréo à plusieurs débits, sinc fenêtré), bruits calculés.
2. **Voix** : graphe de sept nœuds (A, B, C, Sub, Noise, filtres 1 et 2), ordre recalculé quand le routage change. Une boucle est rendue échantillon par échantillon, avec un échantillon de retard. Les sources audio de la matrice deviennent disponibles.
3. **Paramètres** : warps, accord par harmonique et par ratio, Sub, Noise.
4. **État** : courbes Remap, fichier de bruit embarqué.
5. **Interface** : panneaux SUB et NOISE, warps, boutons S et N des filtres, forme d'onde déformée, menu des modules, glisser un oscillateur sur un autre.
6. **Mesures** : `alias_warp`, `param_has_effect`, `cpu_heavy`, justesse sous FM, retard des boucles, clics de changement de mode, rendu par blocs, thread audio.
