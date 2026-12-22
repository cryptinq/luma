# Phase 6 : éditeur de wavetables

Section 7.19 et ce qui restait de 7.3 (menu, flèches, dossier utilisateur, dépôt de fichiers). Critères : importer, éditer, exporter puis réimporter sans perte ; lire un WAV `clm ` venu d'ailleurs.

1. **Cœur, sans JUCE** : `Formula` (analyseur vers une petite machine à pile, bornée en temps), `TableEdit` (images, dessin, spectre, traitements, tris, morphing), `TableImport` (découpe d'un son, image, WAV avec `clm `).
2. **Wavetable partagée** : modifier une image ne recalcule qu'elle. L'annulation est sans limite : les pas anciens gardent leurs tables sans mipmaps.
3. **Fichiers** (`src/state/TableFile`) : lecture et écriture sur un thread de fond, capture du son ou d'un oscillateur avec ses warps.
4. **Éditeur** : par-dessus la page, clavier visible. Vague, harmoniques, phases, formule, bande des images. Tout s'entend sur les notes tenues.
5. **Oscillateur** : menu à dossiers, flèches, EDIT, dépôt d'un son ou d'une image.
6. **Tests** : chaque opération du cœur, aller-retour de fichier au bit près, `clm ` d'une autre source, formules hostiles, annulation sur 600 pas, éditeur manipulé à la souris.
