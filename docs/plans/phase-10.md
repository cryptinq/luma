# Phase 10 : Granular et Spectral

Sections 7.7 et 7.8, et le suivi du pitch bend sans clavier (7.2). Critères : 256 grains dans le budget de processeur annoncé ; analyse puis resynthèse neutre proche de l'original.

1. **Tête de lecture** commune avec le Sample : bornes, boucle, vitesse, tranches.
2. **Grains** (`core/Granular`) : position, densité, longueur, sens, hauteur, panoramique, avec leur aléa ; fenêtre ; unisson ; deux warps, dont la dose varie par grain. 256 grains au plus par oscillateur.
3. **Spectre** (`core/Spectral`) : séparation du tenu et des attaques au chargement, resynthèse à court terme par voix ; bornes, formants, dosage des attaques, warps Bend, Shift, Smear et Gate.
4. **Image PNG** lue comme un spectrogramme, puis traitée comme un son.
5. **Interface** : grains sur la forme d'onde, spectrogramme avec tête de lecture.
6. **Mesures** : `granular_neutral`, `spectral_neutral`, `cpu_grains`, `cpu_spectral`, `cpu_spectral_start`, indépendance du bloc, clics, plus `fuzz` et `param_has_effect` étendus.
