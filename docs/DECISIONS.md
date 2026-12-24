# Décisions

Une entrée par choix que `SPEC.md` ne tranche pas. La plus facile à défaire l'emporte.

## Ambiguïtés, risques et contradictions relevés à la première lecture

1. **Dépôt GitHub.** La spec l'annonce, il n'existait pas. Choix : dépôt **privé** `luma`, sans publication. Les minutes d'Actions y sont comptées (macOS × 10) : la CI ne tourne que sur `main` et à la demande. *Depuis le 23 décembre 2026, l'utilisateur l'a rendu public : la CI est gratuite.*
2. **`git diff` de SPEC.md.** `--final` compare avec le premier commit, donc `SPEC.md` est seul (avec `.gitignore`) dans ce commit.
3. **« Aucun NaN, même avec un état corrompu » et « rendu identique après rechargement ».** Un état illisible est refusé en bloc, sans rien changer. Un état lisible dont une valeur est hors limites est ramené dans les limites.
4. **Suréchantillonnage 2× par défaut et « latence déclarée si elle n'est pas nulle ».** Les voix tournent à la fréquence suréchantillonnée, puis un filtre demi-bande à phase minimale (IIR) redescend. Il n'ajoute pas de latence à déclarer.
5. **Modulation par pas de 16 échantillons et événements exacts à l'échantillon.** Les pas sont calés sur le temps absolu ; un événement coupe un pas en deux sans le décaler. Le bloc de l'hôte n'entre jamais dans le calcul.
6. **Modulation audio vers n'importe quelle destination.** Quand une source audio ou un LFO au-dessus de 100 Hz est utilisé, la voix passe à des pas d'un échantillon : toutes les destinations en profitent, au prix du CPU, et seulement dans ce cas.
7. **Racks d'effets dynamiques et liste de paramètres fixe.** Voir l'entrée « Emplacements d'effets », à la phase 5.
8. **« Serum » et « Xfer »** n'apparaissent que dans SPEC.md, jamais dans le code du produit.
9. **RealtimeSanitizer** demande Clang 20, absent ici (18). On utilise l'allocateur instrumenté prévu par la spec.
10. **Nova.** L'utilisateur a demandé d'attendre la fin de l'autre session qui travaille sur Nova avant d'y jouer des tests. Les scénarios restent « non joués » jusque-là, jamais « bloqués par Nova ».

## Outils

- **pluginval 1.0.4** (dernière version stable ; la 2.0 est en bêta) et **validator** du SDK VST3 3.8.0 : téléchargés par `tools/verify.py --setup`, version et empreinte vérifiées. Outils de test, pas livrés.
- **Xvfb** : absent de la machine et pas de `sudo`. Le paquet Ubuntu est extrait dans `.cache`.
- **`tools/contained`** : toute commande lourde tourne dans son propre cgroup (6 Go, sans swap), pour que le terminal ne soit pas tué.
- **LTO** réservé aux paquets (`LUMA_LTO`) : il multiplie le temps d'édition de liens.

## Dépendances

| Bibliothèque | Version | Licence | Raison |
|---|---|---|---|
| JUCE | 9.0.7 | AGPLv3 ou commerciale | imposée |
| Catch2 | 3.9.1 | BSL-1.0 | tests |
| pffft | 1.3.2 | type BSD | FFT temps réel |
| Signalsmith Stretch | 1.4.0 | MIT | étirement |
| tuning-library | 1.1.0 | MIT | Scala |
| MTS-ESP | 2.00b1 | 0BSD | accordage partagé |
| Inter | 4 (Medium et SemiBold) | OFL | polices |

## Phases 1 et 2

- **Niveaux de mipmap** : 8192 points pour le plus riche, 512 pour les plus pauvres. Avec 256 points, l'image de l'interpolateur montait à −80 dB à 440 Hz.
- **Bipolaire** : même étendue totale que l'unipolaire, centrée sur le bouton (source − 0,5).
- **Contrôleurs MIDI appris** : enregistrés avec le projet, pas avec le son, pour qu'un preset ne change pas le branchement du clavier.
- **Quantités de la matrice** : ce sont des paramètres (`matrixN_amount`). Déplacer une ligne déplace la valeur et les lignes qui la visent.
- **Trois oscillateurs dès la phase 1** : le moteur est une boucle, deux de plus éteints ne coûtent rien.
- **Fondu de table** : 5 ms de descente en S, échange, remontée.
- **Première valeur reçue après un arrêt** : prise telle quelle. Lissée, elle s'entendait au début d'un export (trouvé par N6).
- **Début et fin de pas** : tout ce qui avance avec le temps (enveloppes, LFO, glissement, fondus, contrôleurs) existe deux fois. Un événement qui coupe un pas repart du début : un flot de contrôleurs n'accélère rien.
- **Annuler** : une étape ne contient que ce que l'utilisateur a changé. L'automation et les contrôleurs MIDI n'y entrent pas. Ouvrir un projet efface l'historique.
- **État, format 2** : listes par nom, entiers tels quels, valeurs continues écrites deux fois (0 à 1, exacte, et réelle, qui prend le relais si la plage du paramètre a changé). Le format 1 se lit toujours.
- **LFO modulé** : une ligne qui vise un LFO agit sur celui de chaque voix et sur le LFO partagé (dernière voix).
- **Sanitizers** : trois tâches de CI sous Linux (adresse, comportement indéfini, threads) sur `luma-tests`, sans les mesures de vitesse.

## Phase 3

- **Filtre éteint** : il laisse passer le son. Un oscillateur envoyé vers un filtre éteint le contourne ; en série, le premier filtre éteint laisse passer vers le second.
- **Dosage entre les filtres** : au milieu, les deux filtres reçoivent tout le signal ; d'un bord à l'autre, un seul. Le niveau ne baisse pas quand on ajoute le second.
- **Changement de type** : le filtre se tait en 3 ms, change, puis revient. Fondre deux types en parallèle doublerait la mémoire et le calcul.
- **Phasers** : sections passe-tout écrites comme des rotations. L'écriture courante gagnait de l'énergie quand la coupure bougeait vite (trouvé par `filter_sweeps`).
- **Échelle « acid »** : le passe-haut de la boucle est résolu dans la même équation que l'échelle, sinon la résonance était fausse de 40 cents.
- **Suivi du clavier des filtres** : autour du do central (note 60).
- **Variation par voix** : une note liée en mono prend le pas suivant, avec un glissement de 3 ms. Le temps d'enveloppe va de quatre fois plus court à quatre fois plus long.
- **TSan local** : GCC 11 n'intercepte pas `pthread_cond_clockwait` et signale à tort des verrous doubles (reproduit sur dix lignes de C++ standard). La référence est la CI, avec GCC 13.
- **Vérifier l'instrumentation** : avant de croire une mesure sous sanitizer faite ici, contrôler que le programme en contient (`nm -D … | grep __tsan_`). Un dossier de compilation dont l'option était vide a déjà donné de fausses mesures.
- **Liste des types de filtre** : figée par un test. On ajoute seulement à la fin. Les sons enregistrent le nom du type. L'automation du type dans un projet, elle, se décale quand la liste grandit : c'est accepté jusqu'à la 1.0, puis la liste ne bougera plus.
- **Howl** : sa réinjection a un gain supérieur à 1, donc plusieurs équilibres. Elle est résolue par deux pas de Newton depuis l'échantillon précédent, ce qui suit toujours le même équilibre.
- **Types à lignes de retard** : la coupure descend jusqu'à 8 Hz sans zone morte. Sous 40 Hz (80 pour Smear, 160 pour Diffuse), les types à plusieurs lignes descendent plus lentement, faute de mémoire. Les retards ne dépendent pas du suréchantillonnage.
- **Mesures de CPU en CI** : les seuils visent « un cœur récent ». Les machines de la CI sont plus lentes et partagées : là seulement (variable `CI`), le temps mesuré est divisé par leur retard sur la machine de référence (Core i7-9700K), estimé avec une boucle étalon (`coreShare`, `tests/Helpers.h`). En local, la mesure est brute. Les seuils sont les mêmes partout, et `--final` se lance en local.
- **Acid et Transistor** : la saturation de chaque étage est calculée depuis l'état de l'étage précédent, toutes en même temps, au lieu d'attendre l'étage d'avant. Un tiers de temps en moins pour l'Acid, justesse et stabilité inchangées.

## Phase 4 : warps, Sub, Noise

- **Niveau de mipmap** : avec un warp de phase, il est choisi à chaque échantillon d'après la pente locale de la phase. Une onde resserrée quatre fois est lue deux niveaux plus bas : c'est ce qui tient `alias_warp_bend` et `alias_warp_asym`.
- **Sauts** (sync, flip, quantize) : la hauteur du saut est mesurée et arrondie par polyBLEP. Au-dessus d'un filtre, elle est prise sur l'échantillon en cours.
- **Courbes Remap** : remplacées comme les tables, en silence (5 ms), quand elles s'entendent.
- **Noise** : repartir pendant qu'il sonne passe par un fondu de 5 ms.
- **FM** : la moyenne lente du modulateur est retirée, sinon une onde à moyenne non nulle désaccorderait la note. La phase est intégrée, la profondeur suit la fréquence de la porteuse.
- **Graphe de la voix** : les sept nœuds (A, B, C, Sub, Noise, filtres 1 et 2) sont triés à chaque changement de routage. S'il reste une boucle, la voix entière passe échantillon par échantillon, et l'arc qui revient en arrière lit l'échantillon précédent. Le modulateur est pris avant son niveau : baisser B n'enlève pas la FM de B vers A.
- **Automodulation** : seule la PD la propose. La moyenne des deux derniers échantillons est utilisée, faute de quoi la voix sonne à la moitié de la fréquence d'échantillonnage. FM, AM et RM sur soi-même n'apparaissent pas dans le menu.
- **Changement de mode** : la voix se ferme et se rouvre en 3 ms autour du changement.
- **Redressement** : gain d'entrée limité à 3, au-delà l'onde redressée devient presque plate et sa compensation démesurée.
- **Bruits calculés** : tirés une fois, à graine fixée, puis lus comme un enregistrement. Un son est donc le même sur chaque machine.
- **Bruit venu d'un fichier** : deux minutes au plus, arrondi à 24 bits au chargement, rangé en FLAC dans l'état, avec sa fréquence à part. L'aller-retour est exact au bit près.
- **Copier un oscillateur sur celui qui le module** : A modulé par B, collé sur B, devient B modulé par A.
- **Une ligne qui règle la quantité d'une autre** la suit partout : déplacée, triée, copiée, verrouillée, mélangée ou retirée avec elle. Quand une macro est appliquée, ce qui réglait la quantité de sa ligne agit directement sur la destination. Si cette quantité pouvait atteindre sa limite de 100 %, la ligne reste, avec une courbe plate à la valeur de la macro : le son est exactement le même. Un réglage ne peut pas dépasser ses bornes : une macro qui le poussait au-delà le laisse à sa limite, et un réglage à crans prend le cran le plus proche. Un contrôleur MIDI appris sur une quantité reste lié au numéro de la ligne, comme une automation du DAW.
- **Échanger deux oscillateurs** : les warps et les lignes de la matrice qui les écoutent suivent, ainsi que leur tranche de mixage, leur zone (notes et vélocités) et les automations des clips. Le son ne change pas. Copier, coller et initialiser ne touchent pas à la zone : elle dit où l'oscillateur joue, pas ce qu'il joue.
- **Mesures `cpu_*`** : la meilleure de cinq passes, pour ne pas compter le travail des autres programmes. Les seuils sont inchangés.

## Phase 5 : effets de base

- **Réserve de 32 modules** pour les trois racks. Chacun occupe un emplacement qui porte ses paramètres (`fxN_on`, `fxN_mix`, `fxN_p1` à `p13`). L'ordre du rack est dans le patch. Déplacer un module ne change donc ni ses réglages, ni son automation, ni ses modulations.
- **Sens des paramètres** : il dépend du module chargé (`fxMeaning`). L'hôte est prévenu quand les noms changent. L'automation écrite pour un module agit sur celui qui le remplace au même emplacement : c'est le prix d'une liste de paramètres fixe, imposée par le VST3.
- **Changement d'ordre** : les modules qui gardent leur place relative continuent de sonner (plus longue suite commune). Les autres s'effacent en 8 ms, le nouvel ordre est pris, puis ils reviennent. Leur entrée revient aussi en fondu, sinon une ligne à retard répéterait la marche. Un fondu commencé va jusqu'au bout.
- **Place du rack** : après la descente en fréquence, avant le volume général. Distorsion et filtre suréchantillonnent chez eux.
- **Mix du delay et de la reverb** : à 50 %, l'original et l'effet sont tous deux entiers. Ailleurs, c'est un fondu simple.
- **Mix de la distorsion et du filtre** : fait à la fréquence haute, pour que l'original et l'effet restent en phase.
- **Caractères de reverb** : Plate, Hall, Vintage, Abyss (remonte d'octave en octave) et Fog (sans attaque). La diffusion raccourcit avec la durée demandée, sinon elle sonnerait plus longtemps que la pièce.
- **Divisions du delay** : une mesure au plus. À un tempo très lent, le temps est divisé par deux jusqu'à tenir dans les 6 secondes de mémoire.
- **Réglages non modulables des effets** : les choix (forme, mode, type de filtre, caractère) et les interrupteurs, comme dans le reste du synthé. Tout ce qui est continu se module.
- **Un module arrive avec ses réglages** : le nouvel agencement attend qu'ils soient écrits (`EffectsHeld`), et les valeurs d'un emplacement que personne n'entend sautent au lieu de glisser.
- **Retour au silence** : quand tout s'est tu, les effets repartent de zéro. Le premier son suivant est donc toujours le même.
- **Filtre d'effet à résonance maximale** : il chante tant qu'un son entre. Deux secondes après le dernier son, sa résonance baisse, sinon le synthé ne se tairait jamais.
- **CI à la demande** : `gh workflow run ci.yml --ref BRANCHE -f only=windows` vérifie un seul système, pour ne pas dépenser les minutes de macOS.

- **Pas d'un échantillon** : une voix compte les pas depuis que rien n'a bougé hors des routes (réglages, hauteur, interrupteurs). À partir du troisième, oscillateurs, gains et glissements ne sont plus recalculés. Le filtre, lui, ne recalcule que ce qui suit la coupure. `steps_skipped` compare avec le calcul complet : −117 dB. Sur la CI Windows, `cpu_filters_fast` passe de 124 % à 65 %.
- **N9** : pistes à −18 dB. À plein niveau, huit sons dépassent 0 dBFS et l'export de Nova écrête, ce qui n'est pas ce que l'on mesure.

## Phase 6 : éditeur de wavetables

- **Place** : l'éditeur couvre la page et les modulateurs, pas l'en-tête ni le clavier. Choisir une image déplace la position de l'oscillateur : on entend ce que l'on voit.
- **Dessin entendu en direct** : la table est republiée au plus six fois par seconde, car chaque remplacement est un court silence. Un geste reste un seul pas d'annulation.
- **Annulation sans limite** : les images identiques sont partagées entre les pas. Au-delà des quatre derniers, une table ne garde que ses images, sans les niveaux qui servent à la jouer. Les courbes et les lignes de matrice restées comme Luma les donne ne sont pas gardées non plus, et deux pas voisins partagent le même patch : N10 a montré que chaque preset parcouru coûtait 38 Ko, il en coûte 9.
- **WAV sans bloc `clm `** : lu tel quel si sa longueur est un multiple de 2048 échantillons et tient en 256 images. Sinon, l'import propose ses modes.
- **Capture** : à la note où un tour dure 2048 échantillons. L'oscillateur seul est pris sans modulation ni accord, une image par position ; ses warps passent alors à Off, puisqu'ils sont dans la table.
- **Nom** : une table modifiée porte « (edited) » jusqu'à son export.
- **Chargements** : le travail se fait sur un autre thread, son résultat est appliqué à l'image suivante de l'interface (`Ui::inBackground`). Fermer l'éditeur demande à ces travaux de s'arrêter (`stopAsked()`) et attend leur fin : l'hôte peut ensuite décharger le plugin.
- **Niveau des tables** : un échantillon est borné à ±16 (+24 dB). Un fichier qui dépasse est ramené à ±1 en entier. En dessous, rien n'est touché, au bit près. Dans l'éditeur, une image tracée par ses harmoniques est ramenée à +6 dB au plus, car on l'entend pendant qu'on la dessine.
- **Un dessin est seul** : toute autre action (touche, chargement fini, capture) le termine d'abord. Si la table change d'ailleurs, le dessin est abandonné.
- **Taille tapée en note** : elle vaut pour la fréquence d'échantillonnage du fichier importé.

## Phase 7 : presets et version 0.5

- **Contenu calculé à la demande** : les tables d'usine sont des formules (`tools/factory/wavetables.txt`), les presets du texte (`presets.txt`). Tout est dans le binaire. Une table est calculée la première fois qu'on la demande, puis gardée. Un projet ne cite que son nom.
- **Niveaux** : `luma-factory` joue une phrase de référence (deux notes, puis un accord), mesure la crête et écrit le volume qui l'amène à −6 dBFS (`levels.txt`). Il vérifie aussi que chaque macro change le son d'au moins −30 dB et ne dépasse pas 0 dBFS. Le test `factory_presets` refait ce contrôle.
- **Fichier `.luma`** : le même conteneur que l'état d'un projet, avec les métadonnées dans un premier bloc `META`. Le navigateur lit ce bloc seul.
- **Contenu utilisateur** : intégré par défaut. Sinon le preset cite le chemin dans le dossier de Luma, à condition que ce fichier contienne exactement la même chose. Un chemin qui sort du dossier est ignoré. Un pack exporté contient toujours tout.
- **Changement sans clic** : l'ancien son s'éteint en 12 ms, puis tout est remis à zéro d'un coup. Les notes jouées pendant ce temps attendent. La molette, la pédale et la pression restent où elles sont. Annuler un chargement passe par le même chemin.
- **Qualité** : un preset ne change pas le suréchantillonnage choisi. C'est un réglage de l'ordinateur, pas du son.
- **Verrous** : ils appartiennent au projet. Un module verrouillé garde ses réglages, son contenu et les modulations dont la source a encore un sens. Les racks se verrouillent ensemble, car leurs modules n'ont pas d'identité d'un preset à l'autre.
- **Aléatoire** : le hasard pur donne surtout du bruit. RANDOM croise trois presets de la liste affichée, puis varie le résultat. HYBRID prend sources, filtres, modulateurs et effets d'un côté ou de l'autre. Chaque candidat est joué en silence, réglé à −6 dBFS et rejeté s'il est muet.
- **Presets de module** : un `.luma` où tout le reste est comme dans Init, dans un dossier par type de module.
- **Packs** : rien n'est écrit hors du dossier de Luma, ni par-dessus un fichier existant. Seuls les presets, sons et images sont pris.
- **Thread sanitizer** : `fuzz` et `factory_presets` n'y tournent pas, car rien n'y est partagé entre threads et ils y dureraient plus d'une heure. Ils tournent sur les trois systèmes et avec les deux autres sanitizers.
- **`fuzz`** : 30 parties de 20 s, chacune avec sa graine (`LUMA_SEED` en rejoue une). « Revient à zéro » signifie sous −120 dBFS. Une fois les notes relâchées, le test ramène à des valeurs finies les réglages qui peuvent durer sans fin : réinjection du delay, durée de la réverbération, relâchement.
- **N10** : la souris clique sur la flèche du preset suivant dans la fenêtre ouverte par Nova, toutes les deux secondes pendant dix minutes.
- **Installateurs** : `tools/package.py`, non signés, installés pour de vrai puis comparés à la compilation (sur la CI pour Windows et macOS).
- **N10, clic au changement** : le nouveau son part du silence. On cherche donc le début des zéros exacts après le clic de souris, et on compare la quatrième différence des 20 ms qui précèdent à celle du son d'avant. L'ancienne mesure prenait l'attaque de la note suivante pour un clic. Le seuil (6 dB) n'a pas bougé, et 90 % des changements au moins doivent montrer ce silence.
- **Init est un preset comme les autres** : verrous et suréchantillonnage restent.
- **Preset d'oscillateur** : il garde la place d'où il vient (A, B ou C), pour que la source d'un warp FM suive la même règle que le copier-coller.
- **Contenu d'usine** : CC0, texte dans `tools/factory/LICENSE.txt`, joint aux paquets.

## Phase 8 : mixeur, racks, mouvement

- **Quatre mélanges** (Main, Bus 1, Bus 2, Direct), calculés ensemble. Un bus peut alimenter l'autre, jamais en boucle : le deuxième sens est ignoré tant que le premier est actif.
- **Séparateurs** : pentes de 24 dB par octave (Linkwitz-Riley). Leurs bandes additionnées redonnent le son d'origine, à sa phase près. Le mix du séparateur part de ce son déjà tourné, sinon un mix à 50 % creuserait les coupures. Un séparateur ne va que dans un rack, jamais dans une bande.
- **Convolution sans latence** : les 64 premiers échantillons sont calculés un par un, puis des blocs de 64, 512 et 4096. Le travail des grands blocs est étalé dans le temps. Dix secondes de réponse au plus.
- **Longueur de la réponse** : chaque bloc est exact par lui-même (fenêtres recouvrantes), et l'ancienne longueur se fond dans la nouvelle pendant un bloc. L'addition des queues laissait un clic à −50 dB, on est maintenant à −75 dB. Le coût ne double que pendant le changement.
- **Changer de réponse** : l'ancienne s'éteint en 5 ms, et ce qui entre dans la nouvelle arrive en 10 ms, sinon le son coupé claquerait à chaque écho.
- **Gains qui descendent au silence** (utility, bandes) : de −96 dB à leur maximum, la course est surtout donnée à ce qui s'entend.
- **LFO Path, Lorenz, Rössler, S&H** : deux sorties, X et Y, chacune avec son onglet à glisser. Le chaos est lu dans une trajectoire calculée une fois : même son sur chaque machine, et le rendu ne dépend pas du bloc.
- **Filtre dessiné** : quatre filtres aux coins d'un carré, huit éléments chacun. X et Y mélangent leurs réglages, pas leurs sons : la courbe affichée est exactement celle que l'on entend.
- **Nombres abîmés** : JUCE compte les chiffres d'un exposant dans un entier sans vérifier. Un état dont un nombre a trop de chiffres est refusé avant d'y arriver (`state::fromJson`). Trouvé par le contrôle « undefined » de la CI.
- **Dosages du mixeur** : une bande a une destination principale avec son dosage, plus des envois dosés vers Bus 1, Bus 2 et Direct. Les quatre mélanges sont donc tous réglables en même temps.
- **Décaleur réinjecté** : le gain de sa boucle est ramené sous 1, quel que soit l'équilibre des deux bandes. Même à 100 %, les répétitions finissent par s'éteindre.
- **Réponses de convolution** : découpées en fond quand on dépose un fichier ou qu'on parcourt les presets. Quand l'hôte rend un projet, c'est fait dans son appel : un export peut partir juste après et doit déjà tout entendre.

## Phase 9 : enregistrements

- **Lecture** : l'enregistrement est gardé en plusieurs débits déjà filtrés, comme le bruit. Transposer vers le haut choisit un débit plus bas : pas de repliement, et un coût constant.
- **Raccord de boucle** : les deux bouts se croisent à niveau constant, calculé d'après leur ressemblance. Quand la lecture se retourne, le point de départ est cherché, dans un cycle, là où les deux sens se ressemblent le plus. Sans cela, les deux ondes s'annulent en partie (raccord à −54 dB au lieu de −74 dB).
- **Boucle courte** : un fondu plus long que ce qui précède la boucle prend le son de la boucle elle-même.
- **Marques** : elles tombent au passage par zéro le plus proche. Maj les laisse libres.
- **Tranche par touche** : jouée à sa hauteur d'origine. « Une tranche » suit le clavier.
- **SFZ** : lu sans JUCE. Ce qui n'est pas suivi est compté sur la carte des zones et détaillé dans son info-bulle. Les noms de fichiers sont cherchés sans tenir compte de la casse, car beaucoup de banques viennent d'autres systèmes.
- **Alternance** : chaque touche compte ses propres tours. Un compteur commun ferait toujours jouer le même son à deux touches qui alternent.
- **`pitch_keytrack`** ne porte que sur la distance entre les touches. Les réglages d'accord et la molette agissent en entier.
- **Dossier de secours** : quand plusieurs fichiers ont le même nom, celui dont les dossiers ressemblent le plus au chemin écrit est pris. Ce dossier est retenu dans le son.
- **Instruments lourds** : au-delà de 128 Mo en mémoire, un projet n'en garde que la place, sinon l'hôte écrirait des centaines de mégaoctets à chaque sauvegarde. Un preset « contenu inclus » et un pack les emportent, jusqu'à 1 Go. L'info-bulle de la carte le dit.
- **Instrument incomplet** : jamais intégré, pour ne pas remplacer l'original par ce qu'il en reste.
- **Projet ouvert par l'hôte** : l'instrument est lu pendant l'appel de l'hôte, comme les réponses de convolution. Un export peut partir juste après, et il doit être complet. Depuis l'interface, tout se lit en fond.
- **Tranches demandées sans découpe** : l'enregistrement est découpé à ses attaques.
- **Sons intégrés** : en FLAC 24 bits dans l'état. Au-delà d'un pas de 24 bits, rien n'est perdu.
- **Petits réglages** : sous 40 pixels de haut, un potentiomètre devient un champ avec sa valeur. Un disque de 8 pixels ne se lit pas.

## Phase 10 : grains et spectres

- **Budget annoncé** : 256 grains en stéréo tiennent dans 25 % d'un cœur (`cpu_grains`). Le même budget vaut pour un oscillateur spectral à huit voix (`cpu_spectral`).
- **256 grains par oscillateur**, toutes notes et voix d'unisson comprises. Quand les notes en demandent plus, chacune reçoit la même part de ce qu'elle demande, et le niveau suit. Une note qui arrive attend au plus 6 ms que les autres lui fassent de la place. Le budget de 25 % est mesuré sans warp ; deux warps par grain coûtent davantage, surtout quand un grain se module lui-même.
- **Densité** : nombre moyen de grains superposés. Le niveau reste comparable quand elle change.
- **Spectral** : le son est séparé au chargement en une partie tenue et des attaques. Leur somme redonne l'original. Chaque voix refait la transformée à court terme de la partie tenue ; les attaques sont rejouées telles quelles, à leur moment, sans être étirées.
- **Départ d'une note spectrale** : une seule voix commence tous les 16 échantillons, pour les trois oscillateurs ensemble et même quand la modulation va plus vite. Les notes passent d'abord, puis leur unisson. Dans un accord de huit, la dernière note part donc au plus 2,4 ms après la première à 48 kHz, 8 ms avec trois oscillateurs spectraux. `cpu_spectral_start` mesure le bloc le plus lourd, sans unisson, avec un unisson de huit, avec trois oscillateurs et avec une modulation échantillon par échantillon.
- **64 voix spectrales par oscillateur** : une note laisse aux suivantes la moitié de ce qui est libre. Avec moins de voix que l'unisson demandé, celles qui restent sont espacées régulièrement et plus fortes. Une note qui ne trouve aucune voix fait céder la moitié des leurs aux autres, en 4 ms : toute note a un son.
- **Boucle des grains** : un grain qui arrive au bout de la boucle continue depuis son début, avec un fondu de 2 ms. En aller-retour ou à l'envers, un grain qui lirait au-delà de la fin commence plus tôt, d'autant qu'il dépasserait. Le niveau suit le sens de lecture.
- **Analyse spectrale** : en arrière-plan, et l'enregistrement est joué entier jusque-là. Un état restauré par l'hôte est analysé avant de rendre la main, pour qu'un export puisse partir aussitôt.
- **Warps spectraux** : Bend, Shift, Smear et Gate. Ils ne sont proposés qu'à un oscillateur spectral ; ailleurs, ils ne font rien.
- **Image PNG** : le temps va de gauche à droite, la hauteur de bas en haut, sur une échelle logarithmique de 30 Hz à 16 kHz. Le son obtenu est enregistré dans l'état comme les autres.

## Mémoire des gros blocs

- **Constat** : un passage de N10 a gagné 11,8 Mo (8 permis), alors que les précédents donnaient entre −2,1 et +3,6 Mo. Le moteur seul, avec son éditeur, reste stable sur 250 changements de preset : rien ne fuit.
- **Choix** : sous Linux, tables, lignes de retard et réponses de convolution de 64 Ko et plus sont demandées au système et lui sont rendues (`src/core/Pages.h`). L'allocateur les gardait selon le thread qui les libérait.
- **Limite** : l'explication par la fragmentation est une hypothèse. Un test isolé sur les tables n'a pas montré de différence ; c'est N10 qui surveille ce point.

## Phase 11 : arpégiateur et clips

- **Un seul lecteur** entre le clavier et les voix : transposition, gamme, clip, puis arpégiateur. Une note relâchée retrouve toujours celle qu'elle a déclenchée, même si un réglage a changé entre-temps.
- **Temps** : les positions sont en noires, celles du morceau quand il joue. À l'arrêt, une horloge propre prend la suite au même tempo. Un saut ou une boucle du DAW coupe les notes en cours et reprend à la nouvelle position.
- **Swing** : une déformation du temps, appliquée aux clips, à l'arpégiateur et aux LFO qui la suivent. Le temps écrit reste régulier.
- **Partition publiée d'un bloc**, comme les tables : le thread audio n'attend jamais l'interface.
- **Automations d'un clip** : elles tiennent leur paramètre tant que le clip joue, puis le réglage revient.
- **Enregistrement** : le thread audio dépose les notes entendues dans une file sans verrou ; l'interface les ajoute au clip, en une seule étape d'annulation.
- **Hasard** : il dépend de la position dans le morceau. Rejouer le même passage donne les mêmes notes.
- **Notes liées** : une liaison prolonge la note jusque dans le pas suivant, puis la relâche trois échantillons après son début, pour que la voix enchaîne sans nouvelle attaque.
- **Répétitions** : comptées depuis le premier pas entendu, pas depuis le début du morceau.
- **Vitesse en hertz** : les pas se suivent à la cadence du moment. Ils ne sont pas calés sur la grille du morceau, qui n'existe pas en hertz.
- **Mesures** : leur début vient du DAW quand il le donne. Un morceau à 7/8 ou un changement de mesure ne décale donc pas les départs calés.
- **Pédale** : elle tient les touches de l'arpégiateur, pas les notes qu'il joue. Les voix hors de sa zone sont tenues normalement.
- **Sortie MIDI** : ce que jouent l'arpégiateur et les clips, avec le décalage exact de chaque note dans le bloc.
- **N7, sauts** : l'arpégiateur et les clips ne reprennent pas une note en son milieu. Quand un saut tombe dans un pas déjà commencé, le scénario exige le silence jusqu'au pas suivant ; auparavant il attendait la fin d'une note jamais commencée.
- **N10, clics** : la recherche porte sur le fondu réel du changement (12 ms) et plus sur 20 ms, où l'attaque d'un accord joué juste avant la demande passait pour un clic (9,7 dB, reproduit hors temps réel). Le seuil n'a pas changé. Contrôle sur 498 changements simulés : 2,1 dB au pire avec le fondu, 60 dB et 232 dépassements si le son est coupé net au même endroit.

## Phase 12 : finition

- **Accordage, La et MPE appartiennent au projet**, pas au preset : changer de son ne désaccorde pas un morceau.
- **Formats d'accordage** : Scala (`.scl` et `.kbm`), SysEx MTS et MTS-ESP. Le format `.tun` n'est pas lu : il n'est pas demandé et sa définition est floue.
- **MPE coupé par défaut**, car il change le sens des canaux MIDI. Un message de configuration MPE le met en marche tout seul, et l'interrupteur le montre. Ensuite, le dernier des deux qui parle décide.
- **Mode « Steps »** : des pas de la gamme du projet. Sans gamme chargée, ce sont des demi-tons. Il réutilise les potentiomètres d'octave et de demi-ton, avec d'autres noms.
- **Glisser vers le DAW** : la dernière minute jouée est gardée à partir du moment où une fenêtre a été ouverte, pour ne rien coûter à un projet qui ne s'en sert pas.
- **Contenu calculé à la demande** : tables, bruits et salles ne sont fabriqués qu'à leur première utilisation, hors du thread audio.
- **Texte des contrôles inactifs** : assez clair pour rester à 4,5:1. C'est le disque qui s'estompe, pas le nom.
- **Une note MPE relâchée** garde son accord et ses axes : son canal appartient au doigt suivant.
- **La en Hz** : sans effet quand une session MTS-ESP donne les hauteurs, puisqu'elle fixe déjà la fréquence de chaque note.
- **Dernière prise** : une seconde de silence arrête l'enregistrement. Ce qui a été joué reste disponible aussi longtemps qu'on veut.
- **JPEG** : la bibliothèque de l'Independent JPEG Group vient avec JUCE. Son texte et sa phrase obligatoire sont dans `THIRD_PARTY.md`, comparé à l'inventaire de JUCE à chaque vérification.
- **Rendus de référence** : `tests/references` garde 13 sons courts, comparés à −80 dB (RMS, par rapport au son). Après un changement voulu du son : `LUMA_WRITE_REFERENCES=1 luma-tests reference_renders`.
- **Projets de la 0.5** : `tests/fixtures/0.5` contient sept états enregistrés par la vraie version 0.5, et leur rendu par cette version. La 1.0 en redonne six à −140 dB près. Le septième, « Night Watch », n'est comparé que réglage par réglage : au septième tour d'un LFO libre qui tombe juste sur une frontière entre deux pas, l'arrondi change le pas, soit 0,33 ms une fois en 1,5 s.
- **Contenu calculé** (tables, bruits, salles, échantillons d'usine) : gardé seulement tant qu'un son s'en sert. Tout garder prenait 70 à 140 Mo de plus après une promenade dans les presets, ce que N10 a montré. Les étapes d'annulation n'en gardent que le nom et le recalculent à l'identique (au pire 0,12 s pour une table) ; les quatre dernières restent entières, pour que l'annulation soit immédiate.
- **Chargements en retard** : tout ce qui se charge en arrière-plan pour le son en cours est abandonné si un autre son est arrivé entre-temps (preset, projet, INIT, annulation d'un preset), ou si le module visé a été remplacé. La dernière demande gagne. Un enregistrement de clip en cours s'arrête aussi, et ses notes ne vont pas dans le nouveau son.

## Nom et apparence, à la demande de l'utilisateur

- **Le projet s'appelle Luma.** `SPEC.md` disait « Houle », nom provisoire, et n'est pas modifié : c'est la règle de l'objectif. Partout ailleurs le nom a changé, identifiants VST3 compris (rien n'avait été publié). Les fichiers écrits sous le premier nom (en-tête `HOUL`, extension `.houle`) se lisent toujours ; les nouveaux portent `LUMA` et `.luma`. Un projet de DAW fait avec l'ancien plugin ne retrouve pas le nouveau, puisque son identifiant a changé.
- **La section 8.3 de `SPEC.md` (palette, police B612, bouton « flotteur ») est remplacée** par une apparence inspirée de Nova : fond presque noir, panneaux sans contour, un seul accent, boutons à arc avec le nom et la valeur à côté, interrupteurs en pastille, police Inter, une couleur par module et par modulateur. Le reste de 8.3 et tout 8.1, 8.2 et 8.4 restent valables : gestes, contraste d'au moins 4,5:1, animations réductibles, pas de faux métal.
- **Contour réservé au clavier** : il montre où est le focus, et l'oscillateur en cours d'édition. Ce qui est en marche se lit à une teinte et à un texte de sa couleur.
- **Ce qui est éteint perd sa couleur** : les boutons d'un module coupé passent au gris, sans descendre sous 4,5:1.

## Le même son sur les trois systèmes

- **Constat, sur macOS** : « Ghost Fleet » s'écartait de sa référence (−74 dB pour −80 demandés). Le dernier bit de `exp2f`, `expf` et `powf` dépend du système. Là où une comparaison décide (un pic du spectre, un grain de plus), un bit suffit à changer le son.
- **Exponentielles, puissances et logarithmes en `float` passent par `same::`** (`core/Math.h`) : calculés en `double` puis arrondis, ils donnent le même résultat partout. Seules les boucles vectorielles AVX2 gardent leur multiplication-addition fusionnée : leur dernier bit peut différer, et l'écart mesuré entre systèmes reste sous −100 dB. Le compilateur n'a pas non plus le droit de fusionner multiplication et addition (`-ffp-contract=off`), dans le cœur comme dans la partie qui calcule les enregistrements d'usine : c'est là que se trouvait l'écart du Mac. Aucune référence n'a été refaite : avec les derniers bits déplacés exprès, tous les rendus restent sous −108 dB.
- **Premier nuage d'une note** : un grain qui finirait à l'instant même où la note commence n'est pas créé, à un dix-millième de sa durée près. Un bit de la densité décidait de son existence, et donc de tous les tirages suivants.
- **Enregistrement lu depuis sa toute fin** : les 16 derniers échantillons sont lus, au lieu d'une boucle vide dont la position n'était pas un nombre.
- **Formants maintenus sous une note très aiguë** : la place lue est bornée au spectre. Elle pouvait dépasser ce qu'un entier contient et faire planter l'hôte.
- **Lecteur FLAC de JUCE** : un fichier abîmé fait déborder ses entiers. Il est compilé avec `-fwrapv`, qui définit ce débordement, et le contrôleur ne le signale plus pour ces deux seuls fichiers de JUCE. Tout le reste est contrôlé.
- **Qualité changée au milieu d'un pas** : le pas en cours est clos avant. Il était préparé pour un autre nombre d'échantillons, et ses glissements (hauteur, volume) dépassaient leur but jusqu'à quatre fois.
- **Sur Windows, le moteur seul est compilé par le Clang de Visual Studio**, s'il est installé (sinon par MSVC) : environ 30 % de temps en moins pour les filtres. Sans lui, `cpu_filters_fast` passait ou non selon la machine de la CI (67 % puis 104,7 %, même code). Les tests et la boucle qui étalonne la machine restent compilés par MSVC, pour que la mesure garde le même sens. Le seuil n'a pas changé.
- **Rien n'est créé à la première utilisation sur le fil audio** : une variable `static` calculée à ce moment-là peut faire attendre un autre fil. Le détecteur des tests voit maintenant aussi ce cas (Linux).
- **Tous les tests qui jouent sont surveillés**, même ceux qui regardent autre chose : une allocation, une libération ou un verrou sur le fil audio fait échouer la suite, avec le nom du test. Le `fuzz` garde le même tampon MIDI d'un bloc à l'autre, comme l'enveloppe VST3 de JUCE et l'application autonome.

## Après la phase 12

- **pluginval sous Linux** : la version 1.0.4 peut planter (code 139) en fermant un plugin, une fois tous ses tests réussis. Elle contient JUCE 8.0.3, dont la boucle d'événements appelle un objet déjà détruit. `tools/verify.py` compile donc la même version avec la correction de JUCE 9 (`tools/pluginval-juce.patch`), sans toucher à ses tests ni au niveau 10. LADSPA, que Luma n'utilise pas, est coupé faute d'en-tête. Mesuré par huit à la fois sur deux cœurs, mêmes sources : 2 387 plantages sur 3 332 passages courts sans la correction, 0 sur 2 011 avec. Windows et macOS gardent la version officielle. Un hôte Linux fait avec cet ancien JUCE peut planter de la même façon en fermant Luma.
- **Import « Estimate »** : une seule transformée pour les deux signaux de la mesure de hauteur, une table de transformée gardée d'une mesure à l'autre, huit harmoniques par passage. Un son de 5 s passe de 1,1 à 0,6 s, et de 11,7 à 7,1 s sous TSan, où deux tests dépassaient leur délai d'une dizaine de secondes. Résultats identiques à sept chiffres sur 90 imports.
- **Fermer la fenêtre pendant un chargement** : un SFZ, une analyse spectrale ou un import de table s'arrêtent dès que plus personne n'attend. Les deux premiers ne le voyaient pas, et l'hôte attendait la fin du chargement. Un instrument inclus dans un preset et la recherche des attaques s'arrêtent aussi. Restent d'un seul tenant, car courts : lire un fichier, préparer une réponse, couper, retourner ou normaliser.
- **Hauteur d'un enregistrement sous 2 000 Hz d'échantillonnage** : la recherche commence au plus tôt au premier décalage. Elle lisait juste avant le tableau.
- **Changer de son pendant que le moteur prend le précédent** : le fil audio regardait si quelqu'un écrivait, puis lisait. Une écriture commencée entre les deux donnait un mélange des deux sons, entendu pendant les 12 ms du fondu (trouvé par la CI sur macOS, reproduit partout par un test plus dense). Le fil audio annonce maintenant qu'il lit ; celui qui écrit attend la fin de cette lecture, 200 ms au plus pour ne jamais figer un hôte. Le fil audio, lui, n'attend jamais. De même, un réglage qu'un clip relâche pendant ce fondu reste où il est : il prenait la valeur du son suivant.
