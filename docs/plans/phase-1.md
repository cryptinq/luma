# Phase 1 : un oscillateur qui sonne

1. `Wavetable` : FFT des images, 11 niveaux, taille par niveau choisie d'après l'aliasing mesuré. `WavetableOsc` : Hermite 4 points, SIMD, fondu entre niveaux.
2. `Engine` : 48 emplacements de voix pour 32 notes (les notes volées finissent leur fondu), pas de 16 échantillons sur le temps absolu, événements exacts.
3. Tests : aliasing, brillance, invariance au bloc, charge au repos, allocations, clics, justesse.
4. Page OSC, enveloppe 1, clavier.
