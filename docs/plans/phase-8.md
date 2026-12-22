# Phase 8 : mixeur et nouveautés d'effets

Sections 7.1 (bus), 7.11, 7.12 (fin), 7.10 (filtre dessiné), 7.14 (Path, Chaos, S&H), 8.1 (page MIX, racks dans le trajet). Critères : cas de routage de 7.11 exact, séparateurs transparents au repos.

1. **Mixeur** : un bloc de paramètres `mix_*`. Pour chaque source et chaque filtre : destination de ce qui ne va pas dans un filtre (Main, Bus 1, Bus 2, Direct, None), envois vers les deux bus, coupure, plus le panoramique des filtres. Pour chaque bus, Main et Direct : niveau, panoramique, coupure, et la sortie des bus. Une voix produit jusqu'à quatre sorties stéréo ; seules celles qui servent sont calculées et décimées.
2. **Trois racks** : bus 1 puis bus 2 (ou l'inverse si le 2 alimente le 1), puis Main, puis Direct par-dessus.
3. **Séparateurs** : trois modules dont chaque voie a sa chaîne. Un module garde son emplacement ; le rack devient un arbre à un niveau (`lanes`). Croisements Linkwitz-Riley du 4e ordre, voie grave compensée en phase.
4. **Décaleur de fréquence** : paire de Hilbert en passe-tout, bandes haute et basse, retard réinjecté.
5. **Convolution** : tête en temps direct, puis partitions de trois tailles, travail des grandes étalé. La réponse est un échantillon de l'état, intégré ou cité comme les autres. Durée modulable par gain linéaire par morceaux. Quelques réponses calculées pour commencer.
6. **Utility**.
7. **LFO** : type Drawn, Path, Lorenz, Rössler, S&H ; sorties Y. Tout est déterministe : même rendu quelle que soit la taille de bloc.
8. **Filtre dessiné** : quatre états de huit éléments au plus, chacun une cellule à variable d'état dont on interpole fréquence, Q et dosage des sorties. VAR est X, un paramètre de plus est Y.
9. **Interface** : page MIX, racks MAIN / BUS 1 / BUS 2, voies des séparateurs, tracé des LFO Path, trajectoire des chaos, éditeur de filtre, trajet du signal avec les bus.
10. Mesures : `mixer_routing`, `splitters`, `convolution`, `click_mixer`, `lfo_kinds`, `filter_drawn`.
