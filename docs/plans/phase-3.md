# Phase 3 : filtres

1. `src/core/Filter.{h,cpp}` : un filtre stéréo de tous les types. Coefficients calculés en fin de pas, interpolés à chaque échantillon. Structures TPT/ZDF, saturation dans la boucle. Changement de type masqué par un fondu.
2. Paramètres : `filter1_*`, `filter2_*`, `filter_series`, et pour chaque oscillateur `route` et `balance` (0 : filtre 1, 50 % : les deux, 100 % : filtre 2). Un filtre éteint laisse passer le son.
3. Moteur : deux filtres par voix, à la fréquence suréchantillonnée. Suivi du clavier autour du do central.
4. Page OSC : deux panneaux de filtre avec courbe de réponse à saisir, trajet du signal dessiné et cliquable.
5. Tests : `filter_response` (prototypes analogiques écrits à part), `filter_tuning`, `filter_routing`, `filter_sweeps`, `click_filters`, stabilité de tous les types.
6. N8 dans Nova : temps réel contre export.

Reporté à la phase 8, comme prévu par la spec : le filtre dessiné (quatre états, point X/Y).
