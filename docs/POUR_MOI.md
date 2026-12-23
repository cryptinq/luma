# Ce qui dépend de toi

Rien ici ne bloque le développement.

- **Minutes GitHub Actions.** Le dépôt est privé : Windows compte double et macOS dix fois. Je limite la CI aux fins de phase. Vérifie ton quota et ton plafond de dépense dans *Settings → Billing*. **Bloqué depuis le 23 décembre 2026 : GitHub refuse de lancer les travaux (« recent account payments have failed or your spending limit needs to be increased »). Il faut régler le paiement ou relever le plafond, puis relancer : `gh workflow run ci.yml --ref main`.**
- **Un projet de la 0.5 qui ne sonne pas au bit près.** « Night Watch », enregistré avec la 0.5, donne en 1.0 un écart de −37 dB par rapport à l'ancien rendu, là où les six autres sont sous −100 dB. La cause est un arrondi : un LFO change de tour 0,33 ms plus tard, une fois en 1,5 s. Tous ses réglages sont relus exactement ; seul son rendu n'est pas comparé par `old_projects`. Détail dans `docs/DECISIONS.md`.
- **Nom définitif et identifiants** (`cmake/Product.cmake`) : à figer avant la première version publique.
- **Signature** : compte Apple Developer (macOS) et certificat de signature (Windows), si tu en veux.
- **Publication** : rendre le dépôt public et publier une version restent à ta main.

## À écouter et à essayer

**Phase 1.** Ouvre le Standalone (`build/Luma_artefacts/Release/Standalone/Luma`).
- Tiens une note grave en scie (Pos vers 30 %), puis monte de deux octaves note par note : la brillance ne doit pas sauter.
- Unison à 7, puis tourne Detune et Blend : le niveau doit rester stable.
- Joue vite avec Poly à 2 : les notes volées s'éteignent sans clic.

**Phase 3.** Même programme, page Osc.
- Allume le filtre 1, mets Res vers 80 % et tire la courbe de gauche à droite : le balayage doit être continu, sans grain ni clic.
- Parcours les types avec `<` et `>` pendant une note tenue. Dis-moi lesquels te semblent trop forts, trop faibles ou sans intérêt.
- Compare Tide LP 24 et les échelles « acid » et « diode » avec Drive à 50 %.
- Page Global, Variation by voice : 4 pas avec un panoramique et un accord différents, puis joue des accords.

**Phase 4.** Page Osc, oscillateur A en scie.
- Chaque warp : tourne Warp 1 de 0 à 100 % sur une note tenue. Aucun grain, et le niveau reste comparable d'un mode à l'autre.
- FM depuis B, accord de B en « Ratio » : la note doit rester juste à toute profondeur.

**Phase 5.** Page FX, une note courte en scie avec un peu de décroissance.
- Ajoute Distortion, Delay et Reverb, tiens un accord et glisse les modules dans la liste : aucun clic.
- Reverb : compare les cinq caractères à 50 % de mix, Decay à 3 s puis 10 s. Dis-moi si l'un sonne métallique.
- Distortion : passe les 15 formes avec Drive à 50 %. Le niveau doit rester comparable.
- Compressor, 3 bands et Upward à 100 % : c'est l'équivalent du « multibande » très écrasé. Trop fort, pas assez ?

**Phase 6.** Page Osc, bouton Edit de l'oscillateur A, une note tenue.
- Dessine avec Free, puis tire les barres d'harmoniques : le son suit, sans clic.
- Dépose un WAV de voix sur l'oscillateur et compare les modes d'import en balayant Pos.

**Phase 7.** Clique sur le nom du preset, en haut : le navigateur s'ouvre.
- Play, puis parcours les presets avec les flèches du clavier. Note ceux qui te plaisent (étoile) et ceux que tu trouves faibles : je n'ai pu les juger que par la mesure.
- Pour chaque catégorie, dis-moi si le niveau te semble égal d'un preset à l'autre : il est réglé sur la crête, pas à l'oreille.
- Random et Hybrid, dix fois chacun : combien de résultats sont utilisables ?
- Pendant l'écoute, tourne les quatre premières macros.

**Phase 9.** Page Osc, menu de type de l'oscillateur A.
- Sample : dépose une boucle de batterie, choisis Slices « One per Key » et joue à partir de C2. Les attaques doivent être franches.
- Sample : dépose un son tenu, menu de l'affichage, recherche de boucle, puis Forward et Ping-Pong avec Fade à 30 %. Entends-tu le raccord ?
- Multisample : charge un SFZ que tu connais et compare-le à ton lecteur habituel. Dis-moi ce qui diffère (niveau, vélocité, enveloppe).
- Banques gratuites pour essayer : VCSL (Versilian Community Sample Library, CC0, dépôt GitHub `sgossner/VCSL`) et FreePats (`freepats.zenvoid.org`, licence indiquée pour chaque instrument, souvent CC0). Rien n'est joint à Luma : vérifie la licence avant d'en redistribuer.

**Phase 10.** Page Osc, menu de type de l'oscillateur A, un son tenu (voix, corde) puis une boucle de batterie.
- Granular : Speed à 0, déplace la tête à la souris, puis monte Density et Rnd Pos. Le nuage doit rester plein, sans battement ni clic.
- Granular : joue un accord avec une densité de 200. Chaque note s'entend-elle autant ?
- Spectral : joue la même boucle de C2 à C6 et ralentis-la à 25 %. Les attaques restent-elles nettes ? La voix garde-t-elle un timbre naturel avec Keep ?
- Spectral : dépose une image PNG et dis-moi si le résultat te plaît.
**Phase 12.** Page Global, puis un contrôleur MPE si tu en as un.
- Charge un fichier `.scl` et joue une gamme : le nom de l'accordage s'affiche et la hauteur change.
- MPE : bouge un seul doigt d'un accord. Seule sa note bouge, et une note relâchée ne suit plus le doigt suivant.
- Parcours les 200 presets. Les niveaux et l'absence de clic sont mesurés, pas la beauté.
- Joue, attends, puis glisse le bouton de droite de l'en-tête dans une piste : c'est ta dernière prise.

**Autres DAW.** Je n'ai ici que Nova et mes propres hôtes de test. Restent à essayer chez toi, si tu les as : Ableton Live, Bitwig Studio, Cubase, FL Studio, REAPER et Studio One. Pour chacun : ouvrir, jouer, automatiser une macro, sauver, rouvrir, exporter, et choisir Luma comme entrée MIDI d'une autre piste.

**Phase 11.** Pages Arp et Clip, avec un son court.
- Arp : On, tiens un accord et essaie toutes les formes (Shape), puis « Draw a pattern » avec des liaisons (Tie) et des glissés (Slide). Le rythme te paraît-il naturel ?
- Swing à 40 % en bas de l'écran : le balancement te plaît-il, avec un LFO calé en plus ?
- Clip : dépose un fichier MIDI de batterie ou de basse, règle Played by sur une octave et lance les clips au clavier. Le départ calé te convient-il ?
- Clip : enregistre une phrase (Rec, Overdub puis Extend). Les notes tombent-elles où tu les as jouées ?

**Installateurs.** Chaque passage de la CI sur `main` en produit pour les trois systèmes (onglet *Actions*, *Artifacts*). Ils ne sont pas signés : macOS demande d'autoriser le `.pkg` dans *Réglages → Confidentialité et sécurité*, et Windows affiche SmartScreen. Rien n'est publié.

**Le nom.** Avant toute publication, vérifie que « Luma » est libre pour un logiciel audio (marques, autres plug-ins). C'est un mot courant : je n'ai rien vérifié.
