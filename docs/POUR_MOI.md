# Ce qui dépend de toi

Rien ici ne bloque le développement.

- **Minutes GitHub Actions.** Le dépôt est privé : Windows compte double et macOS dix fois. Je limite la CI aux fins de phase. Vérifie ton quota et ton plafond de dépense dans *Settings → Billing*.
- **Nom définitif et identifiants** (`cmake/Product.cmake`) : à figer avant la première version publique.
- **Signature** : compte Apple Developer (macOS) et certificat de signature (Windows), si tu en veux.
- **Publication** : rendre le dépôt public et publier une version restent à ta main.

## À écouter et à essayer

**Phase 1.** Ouvre le Standalone (`build/Houle_artefacts/Release/Standalone/Houle`).
- Tiens une note grave en scie (POS vers 30 %), puis monte de deux octaves note par note : la brillance ne doit pas sauter.
- UNISON à 7, puis tourne DETUNE et BLEND : le niveau doit rester stable.
- Joue vite avec POLY à 2 : les notes volées s'éteignent sans clic.

**Phase 3.** Même programme, page OSC.
- Allume le filtre 1, mets RES vers 80 % et tire la courbe de gauche à droite : le balayage doit être continu, sans grain ni clic.
- Parcours les types avec `<` et `>` pendant une note tenue. Dis-moi lesquels te semblent trop forts, trop faibles ou sans intérêt.
- Compare Tide LP 24 et les échelles « acid » et « diode » avec DRIVE à 50 %.
- Page GLOBAL, VARIATION BY VOICE : 4 pas avec un panoramique et un accord différents, puis joue des accords.

**Phase 4.** Page OSC, oscillateur A en scie.
- Chaque warp : tourne WARP 1 de 0 à 100 % sur une note tenue. Aucun grain, et le niveau reste comparable d'un mode à l'autre.
- FM depuis B, accord de B en « Ratio » : la note doit rester juste à toute profondeur.

**Phase 5.** Page FX, une note courte en scie avec un peu de décroissance.
- Ajoute Distortion, Delay et Reverb, tiens un accord et glisse les modules dans la liste : aucun clic.
- Reverb : compare les cinq caractères à 50 % de mix, DECAY à 3 s puis 10 s. Dis-moi si l'un sonne métallique.
- Distortion : passe les 15 formes avec DRIVE à 50 %. Le niveau doit rester comparable.
- Compressor, 3 BANDS et UPWARD à 100 % : c'est l'équivalent du « multibande » très écrasé. Trop fort, pas assez ?

**Phase 6.** Page OSC, bouton EDIT de l'oscillateur A, une note tenue.
- Dessine avec FREE, puis tire les barres d'harmoniques : le son suit, sans clic.
- Dépose un WAV de voix sur l'oscillateur et compare les modes d'import en balayant POS.

**Phase 7.** Clique sur le nom du preset, en haut : le navigateur s'ouvre.
- PLAY, puis parcours les presets avec les flèches du clavier. Note ceux qui te plaisent (étoile) et ceux que tu trouves faibles : je n'ai pu les juger que par la mesure.
- Pour chaque catégorie, dis-moi si le niveau te semble égal d'un preset à l'autre : il est réglé sur la crête, pas à l'oreille.
- RANDOM et HYBRID, dix fois chacun : combien de résultats sont utilisables ?
- Pendant l'écoute, tourne les quatre premières macros.

**Installateurs.** Chaque passage de la CI sur `main` en produit pour les trois systèmes (onglet *Actions*, *Artifacts*). Ils ne sont pas signés : macOS demande d'autoriser le `.pkg` dans *Réglages → Confidentialité et sécurité*, et Windows affiche SmartScreen. Rien n'est publié.
