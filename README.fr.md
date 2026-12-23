# Luma

[English](README.md) · [Guide](docs/GUIDE.md) · [Journal des changements](CHANGELOG.md)

Un synthétiseur hybride libre et gratuit : un plug-in VST3 et une application autonome pour Windows, macOS et Linux. Toutes les fonctions sont ouvertes. Ni compte, ni télémétrie, ni accès au réseau.

![La page des oscillateurs](docs/images/osc.png)

## Ce qu'il fait

- **Trois oscillateurs** : table d'ondes, échantillon, multi-échantillon (SFZ), nuage de grains ou resynthèse spectrale, plus un sub et un bruit. Jusqu'à 16 voix d'unisson, deux déformations chacun, et FM, PM, AM ou RM depuis n'importe quelle source.
- **Un éditeur de tables d'ondes** : dessin, harmoniques, formules, import de sons et d'images, jusqu'à 256 images.
- **Deux filtres** parmi environ quatre-vingts types, en série ou en parallèle, dont un que l'on dessine.
- **La modulation à la souris** : quatre enveloppes, dix LFO, huit macros, 64 lignes dans la matrice, chacune avec sa courbe et une seconde source.
- **Trois chaînes d'effets**, avec séparation par bandes ou milieu/côtés, et une sortie directe qui les évite.
- **Un arpégiateur et des clips** : douze emplacements chacun, piano roll, automations, sortie MIDI vers d'autres pistes.
- **MPE et accordages** : fichiers Scala, MTS-ESP, MIDI Tuning Standard, la de 380 à 500 Hz.
- **Contenu** : 200 presets, 80 tables d'ondes, 30 bruits, 20 réponses impulsionnelles, 60 formes de LFO et 20 arpèges, tous sous CC0.

| Mixeur | Effets |
|:---:|:---:|
| ![Mixeur](docs/images/mix.png) | ![Effets](docs/images/fx.png) |
| **Arpégiateur** | **Clips** |
| ![Arpégiateur](docs/images/arp.png) | ![Clips](docs/images/clip.png) |
| **Matrice** | **Éditeur de tables d'ondes** |
| ![Matrice](docs/images/matrix.png) | ![Éditeur de tables d'ondes](docs/images/table.png) |

L'interface et le [guide](docs/GUIDE.md) sont en anglais. Les changements sont dans le [journal](CHANGELOG.md).

## Installer

**Aucune version n'est encore publiée.** D'ici là, compile Luma, ou prends les installateurs que chaque passage réussi de la CI sur `main` joint en *artifacts*.

Les fichiers se vérifient avec les sommes de `SHA256SUMS-*.txt`. Rien n'est signé pour l'instant.

**Windows 10 ou plus récent (x64).** Lance `Luma-…-Windows.exe`. Le plug-in va dans `C:\Program Files\Common Files\VST3`. Windows peut afficher un avertissement bleu, car le programme n'est pas signé : *Informations complémentaires*, puis *Exécuter quand même*. Sans l'installateur, ouvre le zip et copie `Luma.vst3` dans ce dossier.

**macOS 11 ou plus récent (Apple Silicon et Intel).** Ouvre `Luma-…-macOS.pkg`. macOS le bloque la première fois : ouvre *Réglages Système → Confidentialité et sécurité* et choisis *Ouvrir quand même*. Le plug-in va dans `/Library/Audio/Plug-Ins/VST3`. Si ton logiciel le refuse encore, lance `sudo xattr -dr com.apple.quarantine /Library/Audio/Plug-Ins/VST3/Luma.vst3`.

**Linux (x86-64, glibc 2.35 ou plus récente : Ubuntu 22.04, Debian 12, Fedora 36).** Extrais l'archive et lance `./install.sh` : le plug-in va dans `~/.vst3`, l'application dans `~/.local/bin`. `./install.sh --remove` les enlève. Tes presets ne sont jamais touchés.

Demande ensuite à ton logiciel de musique de chercher les nouveaux plug-ins.

## Limites connues

- VST3 et application autonome seulement : ni AU (donc pas de Logic Pro), ni AAX, ni CLAP, ni LV2.
- Il ne lit pas les presets d'autres synthétiseurs, mais lit leurs tables d'ondes quand ce sont des fichiers WAV.
- Les accordages sont ceux de Scala (`.scl` et `.kbm`), pas `.tun`.
- Enregistrer la sortie MIDI dépend de l'hôte : certains ne prennent pas le MIDI d'un plug-in.
- Les types granulaire et spectral sont les plus lourds. *Global → Oversampling* à 1x divise par deux le coût de tout le reste.

## Compiler

Les commandes et les outils nécessaires sont dans le [README anglais](README.md#build).

## Licence

Le programme est un logiciel libre, sous [GNU Affero General Public License, version 3](LICENSE). Son contenu est dans le domaine public sous [CC0](tools/factory/LICENSE.txt) : ce que tu fais avec est à toi. Les parties écrites par d'autres sont dans [THIRD_PARTY.md](THIRD_PARTY.md).

VST est une marque déposée de Steinberg Media Technologies GmbH.
