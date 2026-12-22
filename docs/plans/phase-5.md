# Phase 5 : effets de base

Sections 7.12 (dix premiers modules, rack Main), 8.1 (page FX) et critères : `alias_drive`, aucun clic en ajoutant ou en déplaçant un module.

1. **Réserve de 32 modules** pour tous les racks : chacun a on/off, mix et treize réglages au plus. La place d'un module dans un rack est rangée dans le patch, pas dans ses paramètres. Le déplacer ne change donc ni son automation, ni ses modulations, ni son état sonore.
2. **Cœur** : une classe par effet, à la fréquence de l'hôte. Les effets non linéaires suréchantillonnent chez eux.
3. **Rack** : un plan immuable publié sans verrou. Ce qui part ou change de place s'efface en 10 ms, le nouveau plan est adopté, puis le module revient.
4. **Silence** : chaque effet dit quand sa queue est finie. Le moteur ne se met au repos qu'à ce moment.
5. **Paramètres** : leurs nom, étendue et unité dépendent du module chargé.
6. **État, annulation, copie** des modules et des courbes de distorsion.
7. **Page FX** : liste à réordonner, panneaux, courbe de réponse, réduction de gain, spectre.
8. **Mesures** : `alias_drive`, `click_effects`, queues, stabilité, `param_has_effect` sur chaque réglage, `cpu_heavy` avec six effets, N9 dans Nova.
