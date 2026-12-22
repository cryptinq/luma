# Phase 2 : modulation

1. `ModPlan` : la matrice compilée pour le thread audio, quantités et macros calculées d'abord.
2. `Sound` = valeurs + `Patch`. L'annulation est une liste de `Sound`, où une modification commencée et finie par `beginEdit`/`endEdit` compte pour une étape.
3. État : bloc JSON par identifiants, bloc binaire par wavetable intégrée. Un état abîmé est refusé en entier.
4. Interface : flotteur avec bandes de modulation, onglets que l'on glisse, éditeurs de courbe et d'enveloppe, page MATRIX, page GLOBAL.
5. Nova : N3 à N7 par `tests/nova`, un processus par scénario.
