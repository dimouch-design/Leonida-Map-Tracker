# Leonida-Map-Tracker — documentation technique

**Version `1.57`**, par Dimouch-Mod — édition française de Leonida Interactive Map, version dérivée, **basée sur le projet original LeonidaInteractiveMap 1.0.0** (licence MIT, © LeonidaInteractiveMap Contributors ; voir `LICENSE` et `docs/README-upstream.md`). Ce n'est pas le projet original et il n'est pas maintenu par ses auteurs.

Le numéro de version apparaît dans `ViceHook.log` à la ligne `Initializing LeonidaNativeMap v…`. Jusqu'à la `1.0.0-fr.14`, il reprenait celui de la base suivi de `-fr.N` ; depuis, les versions sont numérotées `1.1`, `1.2`, `1.3`. Le détail de chaque version est dans `CHANGELOG.md`.

## Environnement de test

- **Édition NativeOverlay** (`LeonidaNativeMap.asi`) : les marqueurs sont projetés directement sur la carte du jeu. L'édition Standalone du projet d'origine (`LeonidaMap.asi`, carte dans une fenêtre à part) a été retirée du dépôt le 18 décembre 2026 : elle n'avait jamais été modifiée ni testée, et elle reste dans l'historique Git.
- **VODKA** avec **ViceHook 0.10.0** (officiel) ou **0.3.3** (copie fournie avec Kerosene 0.11), build du jeu `1794606036` (Xbox Series 1.0.2.1). Les décalages mémoire de la caméra de carte et la synchronisation avec le jeu ne valent que pour ce build.
- Écran ultralarge : sortie 3440 × 1440, viewport de l'interface 5160 × 2160, projection de la carte en 3840 × 2160 selon le réglage de VODKA, DPI 144 (150 %).
- **Autres ports** : le mod ne parle qu'à ViceHook, jamais au port lui-même. Il devrait donc fonctionner partout où ViceHook tourne avec ce build du jeu ; pas testé. À regarder en premier : la ligne `verified=1` de `NativeMapCam` dans `ViceHook.log`, l'affichage par-dessus le jeu et le calage des icônes.

## Modifications par rapport à la 1.0.0

### Langues (fichiers par langue depuis la 1.5)

- **Interface** : `data/lang/<code>.txt` (sources dans `assets/data/lang/`), une ligne `clé = texte` par texte, en UTF-8. `@name` est le nom affiché dans le menu, `@locale` la locale Windows utilisée pour chercher sans tenir compte des accents. `\n` est un retour à la ligne ; un texte entre guillemets garde ses espaces de début et de fin.
- **Anglais intégré** : la table `kUiStrings` (`native-overlay/src/ui_strings_table.inc`) contient le texte anglais de chaque clé ; `en.txt` en est la copie servant de modèle aux traducteurs (un test vérifie qu'ils sont identiques). Une clé absente d'un fichier, ou dont les `%d`/`%s`… diffèrent de l'anglais, s'affiche en anglais : une traduction abîmée ne peut pas faire planter le jeu.
- **Choix de la langue** : `ui_language=<code>` dans le `.ini` (les anciennes valeurs `english`, `french`, `chinese`, `cn` restent comprises). Au premier lancement, la langue de Windows si un fichier existe (`pt-BR`, puis `pt`), sinon l'anglais. Le bouton de langue parcourt les fichiers présents, dans l'ordre des codes. Si le fichier de la langue choisie manque (par exemple après une mise à jour), le réglage est conservé, l'interface s'affiche en anglais, le menu montre `[code]` et le bouton le code en capitales. La comparaison des codes ignore les majuscules (`pt-BR` = `pt-br.txt`). Un fichier qui n'est pas en UTF-8 est signalé par les deux contrôles. Le chinois garde Gamersky comme source par défaut et ses étiquettes de recherche rapide.
- **Marqueurs** : `data/markers.<code>.json` donne les noms de groupes et de catégories (clé : nom anglais) et le titre et la description de chaque marqueur MapGenie (clé : son identifiant, celui de la clé de progression `mg:<id>`). Le français (1 597 titres, 3 155 descriptions, 122 noms) est dans `markers.fr.json` ; `mapgenie.json` ne contient plus que les textes d'origine. Coordonnées, identifiants et clés de progression sont inchangés. Le changement de langue s'applique sans redémarrer, recherche comprise.
- **Scripts** : `scripts/localize_mapgenie_fr.py` produit `markers.fr.json` (modèle Argos EN→FR, plus un glossaire manuel ; outils non versionnés) ; `scripts/make_marker_template.py <code>` prépare le fichier d'une nouvelle langue en gardant ses traductions existantes (chaque marqueur garde son texte anglais sous `source` : un texte encore égal à sa source suit le nouvel anglais après une mise à jour des données) ; `scripts/check_translations.py` contrôle les fichiers (mêmes règles que le mod), lancé aussi par GitHub sur chaque pull request (`.github/workflows/translations.yml`) ; `scripts/snapshot_ui_texts.py` a relevé les textes de la 1.4 qui servent de référence de non-régression (`native-overlay/tests/data/`).
- Guide pour les contributeurs : [TRADUIRE.md](TRADUIRE.md).

### Alignement des icônes en ultralarge

- Avec VODKA, le viewport que rapporte la caméra de carte (5160 × 2160) n'est pas forcément celui qu'utilise sa transformation écran (3840 × 2160 ou la résolution de sortie).
- `NativeMapSnapshot::resolveProjectionExtent` déduit les bonnes dimensions à partir de la projection du centre de la caméra ; `MapProjectionExtent` mémorise le résultat tant que la carte reste ouverte, pour qu'il ne soit pas redétecté pendant un déplacement.
- Le journal contient une ligne `NativeMapCam: projection … camera viewport … output client …` par ouverture de carte.

### Clignotement des icônes

- Si la caméra manque une mise à jour pendant un déplacement, la dernière capture valide est conservée jusqu'à 100 ms (`CameraSyncBuffer::holdLast`), en restant sur la ligne de temps retardée par `sync_delay_ms`, pour éviter un saut de toute la couche d'icônes.
- Le survol entre marqueurs proches a une hystérésis (`InputController::pickProjectedPinNear`) : le marqueur déjà survolé reste sélectionné tant qu'un autre n'est pas nettement plus proche.

### Préréglages de filtres (depuis la 1.11)

- Page Carte, sous les filtres rapides : `+ Enregistrer ces filtres` (ou `+ Préréglage`) ouvre un champ de nom (20 caractères au plus) ; Entrée ou `✓` enregistre, Échap ou `✕` annule. Un clic sur un préréglage l'applique ; il est en violet quand les filtres affichés lui correspondent exactement.
- Enregistrer sous un nom existant, quelle que soit sa casse, le remplace. Suppression : `✕` au survol, puis un second clic sur « Supprimer ? » ; tout autre clic y renonce. 8 préréglages au maximum.
- Un préréglage contient les catégories affichées des deux sources (MapGenie et Gamersky), pas le choix de la source. L'appliquer masque toutes les autres catégories, et met aussi à jour `filters.txt`.
- Fichier `LeonidaMap\presets.txt`, en UTF-8 : une ligne `preset\t<nom>`, puis une ligne `<source>\t<groupe>\t<catégorie>` par catégorie affichée. Une catégorie inconnue de la version installée est conservée dans le fichier.
- Pendant la saisie d'un texte dans le menu (nom ou recherche), les raccourcis du mod reçus par ViceHook sont ignorés : taper un « n » ne ferme pas le menu.

### Molette de la souris sur la carte (depuis la 1.10)

- Windows envoie la molette à la fenêtre placée sous le curseur. La fenêtre du mod, posée sur celle du jeu, avait `WS_EX_TRANSPARENT` sans `WS_EX_LAYERED` : elle ne laissait pas passer la souris vers une fenêtre d'un autre fil d'exécution, et gardait les crans de molette destinés au zoom de la carte.
- Les styles sont définis dans `native-overlay/src/overlay_style.h`. `WS_EX_LAYERED` est permanent ; `WS_EX_TRANSPARENT` n'est retiré que pendant que le menu est ouvert, pour que la molette fasse défiler sa liste.
- Un test crée deux petites fenêtres réelles et vérifie laquelle reçoit la souris, menu fermé puis ouvert.

### Suivi de collecte

- Panneau « SUIVI DE COLLECTE » sur la carte (menu fermé), en haut à droite par défaut, sous l'affichage de l'argent, pour ne recouvrir ni celui-ci ni la légende du jeu à gauche : total restant, puis une ligne par groupe (« Cartes à collectionner », « Exploration »…) qui additionne ses catégories cochées dans Filtres (« reste N · collectés/total ») avec une barre de progression.
- Ordre : groupes commencés, puis non entamés, puis terminés. 12 lignes au maximum.
- La fiche d'un marqueur affiche aussi le compte de sa catégorie.
- Le panneau se déplace à la souris : ouvrir le menu (N), puis glisser le panneau ; la position est enregistrée (`tracker_x` / `tracker_y`, en DIP ; valeur négative = coin par défaut). Choisir un coin dans les Réglages annule la position libre.
- Le panneau « À collecter à proximité » (`show_nearby_hud`, éteint par défaut) se déplace de la même façon, en jeu et menu ouvert, même s'il n'y a rien autour (`nearby_x` / `nearby_y` ; les effacer du fichier le remet à sa place, en haut à droite sous l'argent).
- La fiche du marqueur survolé se place à gauche du panneau quand ils partagent le même coin.
- Réglages (onglet Réglages, enregistrés dans `LeonidaNativeMap.ini`) : « Suivi de collecte sur la carte » (`show_tracker`, activé par défaut) et « Position du suivi de collecte » (`tracker_corner` : `top-left`, `top-right`, `bottom-left`, `bottom-right`).

### Filtres gardés d'une partie à l'autre (depuis la 1.9)

- Les catégories affichées (page Carte) sont enregistrées dans `LeonidaMap\filters.txt` à chaque changement : case d'une catégorie ou d'un groupe, boutons Essentiels / Tous / Aucun, et catégorie activée en épinglant un résultat de recherche. Elles sont relues au chargement des données.
- Une ligne par catégorie, en UTF-8 : `<source>\t<1 affichée, 0 masquée>\t<groupe>\t<catégorie>`, avec les noms d'origine des données (anglais pour MapGenie, chinois pour Gamersky), qui ne dépendent pas de la langue de l'interface. Un test vérifie que chaque couple groupe + catégorie est unique.
- Une catégorie absente du fichier (ajoutée par une mise à jour des données) garde le préréglage Essentiels ; les lignes inconnues ou abîmées sont ignorées. Sans fichier, rien ne change par rapport aux versions précédentes.
- Écriture dans `filters.txt.tmp` puis remplacement, pour ne pas laisser de fichier à moitié écrit. Ni `progress.json` ni le `.ini` ne sont touchés.

### Dessin de la grande carte (1.14 à 1.21)

Les mesures et une grande partie du travail viennent de [Mathieux83](https://github.com/Mathieux83).

- `map_data` (1.14) : les marqueurs sont rangés dans une grille de 512 m ; seules les cases visibles sont parcourues.
- `redraw_gate.h` (1.18) : rien n'est redessiné tant que rien ne change à l'écran, sauf un filet de sécurité toutes les cinq secondes (1.19). Tout ce qui change l'image doit figurer dans `Picture`. Menu ouvert, message ou point épinglé : toujours dessiné. Icônes masquées (`O`) sur la carte : la caméra ne compte plus, seul le bandeau est dessiné, et sans lui la fenêtre est cachée (`OverlayAppState::windowWanted`, #30).
- `pin_sprites.h` (1.19) : chaque icône (catégorie, cochée ou non, taille par pas de 0,5) est dessinée une fois dans une petite image, puis recopiée en un seul appel. Depuis la 1.21, quelques-unes sont préparées par image (6 au moins, puis 1,5 ms au plus ; 6 ms pour celles qui n'ont encore aucune image), et la dernière image connue est étirée en attendant.
- `CameraSyncBuffer::push` (1.19) : après un arrêt de plus de 0,15 s, le départ est étalé sur une image du jeu. Sur une image longue en plein mouvement, non : la carte elle-même saute, et les icônes partiraient avant elle.
- Repères mesurés hors du jeu sur une machine (3440 × 1440) : environ 1,2 ms par image pour 2 560 icônes en déplacement, 3 ms au pire en zoomant, une image de 20 ms environ à l'ouverture de la carte.

### Guide de configuration et avis de nouvelle version (depuis la 1.17)

- `setup_guide.h` : pages du guide, ouvert tout seul à la première carte d'une nouvelle installation (`setup_done=0`), puis depuis les réglages. Une installation d'avant la 1.17 n'a que la question des mises à jour.
- `update_check.*` : la version du mod est dans `kVersion`, nulle part ailleurs dans le code. Si le joueur a dit oui (`update_check=1`), une requête `HEAD` vers `releases/latest` sur GitHub, une fois par lancement ; seule l'adresse de redirection est lue. Rien n'est téléchargé.

### Allemand, thème Braise et jeux d'icônes (1.30, par corgan2222)

- **Allemand** : `assets/data/lang/de.txt` et `assets/data/markers.de.json` (MapGenie, plus pour Gamersky les groupes, les catégories, les 204 événements aléatoires et les 83 easter eggs). Les noms sont ceux du jeu en allemand quand il en a un. README en allemand : `README-DE.md`.
- **Textes de Gamersky traduisibles** : partie `"gamersky"` d'un `markers.<code>.json`, avec les mêmes parties `groups`, `categories`, `markers` et les numéros de `gamersky.json`. `applyTexts` (`map_data.cpp`) applique la partie principale à MapGenie et celle-ci à Gamersky ; `applyMarkerLanguage` remet les deux jeux de données à zéro avant. `check_translations.py`, `make_marker_template.py` et `split_marker_texts.py` gardent et vérifient cette partie. `markers.en.json` n'a que cette partie : MapGenie est déjà en anglais. `data/gamersky_links.txt` relie un marqueur Gamersky au même objet chez MapGenie (une ligne « numéro Gamersky, numéro MapGenie » par paire, appariées par type et par place). Hors du chinois, une fiche Gamersky prend, dans l'ordre : le texte de la langue, celui de MapGenie par ce lien, puis l'anglais.
- **Un objet, plusieurs emplacements** : `data/same_objects.txt` (numéros MapGenie, un groupe par ligne) donne les véhicules remarquables qui ont deux places sur la carte. Le jeu ne les compte qu'une fois : coché ou décoché à une place, il l'est aux autres (`MapDataStore::syncTwins`). `scripts/tests/test_same_objects.py` vérifie la liste d'après les numéros de collection. Les 12 coffres-forts à deux emplacements possibles y sont aussi : un seul est sur la carte, et la coche de l'autre lui revient.
- **Gamersky fusionné dans MapGenie** : `scripts/merge_gamersky.py` ajoute à `mapgenie.json` les marqueurs que seul Gamersky a (même numéro, donc clé `mg:<numéro>`), met ses guides sous les textes MapGenie et complète `gamersky_links.txt`. Les décisions prises à la main (doublons, notes écartées) sont dans `scripts/data/gamersky_merge.txt`. À relancer après une mise à jour des données, après `add_yellow_boxes.py` : ce qu'un passage précédent a ajouté est remplacé. Ce qui n'est pas vérifié va dans une catégorie à part, pour ne pas fausser ce que le jeu compte.
- **Conversion de ce que le joueur a fait avec Gamersky** : `gamersky_fold.h`, appelé au démarrage (`foldGamersky`), à la lecture de `fiches.json` (`foldEdits`, `foldSurveys`) et quand une ancienne copie de la progression est reprise (`restoreProgress`). La correspondance vient de `gamersky_links.txt`. Pas de marque « déjà fait » : une clé convertie n'est plus là. Pour les filtres, c'est `source` dans le `.ini` qui passe à `mapgenie`, écrit en dernier. Avec `source=mapgenie`, les filtres Gamersky sont ignorés : ils ont un état par défaut que le joueur n'a jamais vu. « Autres trouvailles (non vérifiées) » n'est jamais cochée par la conversion. Sans copie possible, rien n'est converti. En chinois (`foldGamersky` faux), rien ne change.
- **Choix de la source** : `Config::sourceChoice()`, vrai en chinois, et ailleurs tant que `source` n'est pas `mapgenie` (copie impossible au démarrage, ou langue changée en pleine partie). La conversion attend alors le lancement suivant : un joueur chinois qui passe un instant à une autre langue garde sa progression Gamersky.
- **Thème Braise** (`ember`, quatrième `UiLook`) : une colonne de plus dans `ui_theme.h` (avec `paler()`), angles droits, un seul accent orange (`0xFF6A1A`). `UiRenderer::initEmber` prépare trois images (`m_dots`, `m_emberGlow`, `m_emberLine`) que `drawEmberPanel` pose sous les grands panneaux ; ce sont des images et non des pinceaux pour que la version PengVIn les dessine aussi. Les cases des catégories cochées sont orange, pas de la couleur de la catégorie.
- **Jeux d'icônes** : réglage « Icônes » (`icon_set` : `theme`, `game`, `dots`, `dark`), séparé du thème. `Config::iconAtlas()` choisit la planche : celle du thème, `game_atlas.png`, `dots_atlas.png`, ou `ember_atlas.png` pour « Sombres ». Six planches en tout (`kIconAtlases`), toutes à la même grille que `arcade_icons.txt`. `IconAtlasManager::setStyle` devient `setAtlas`.
- **Planches plates** : `scripts/build_icon_packs.py` les dessine depuis `scripts/data/icon_glyphs.json` (un glyphe par icône, surtout de Material Design Icons, Apache-2.0, voir `licenses/`) avec un Chrome ou un Edge sans fenêtre ; outil de préparation seulement, le mod n'en a pas besoin.
- **Tests** : 31 réglages au lieu de 30, aller-retour de `icon_set` dans le `.ini`, « Icônes » dans les réglages qui redessinent, l'allemand dans les images des thèmes.

### Mouvement de la mini-carte et flèche (1.29)

- **Mouvement du HUD** (`MinimapHudSway`) : le jeu décale sa mini-carte selon la commande `PAD::GET_CONTROL_NORMAL(0, joaat("INPUT_LOOK_LR"))` (id `0xACD84A9C13C36472`), lue à chaque image du script (`PlayerTelemetry::lookLR`). Mesuré sur des captures d'écran pendant des rotations (16 images/s, flèche du jeu repérée par analyse d'image) : -27 px en x et +10 px en y à fond sur 1440 px de haut, glissé en 0,1 s. Ce décalage n'est pas dans le contexte de vue de la mini-carte (relevés à 10 Hz comparés).
- **Calage sur la flèche** (`MinimapSnapshot::projectToFrame`) : position du joueur au moment de la rotation (`MinimapDelayBuffer::playerAt`), placée en `minimap_anchor` du cadre ; `minimap_view` ne sert plus que pour l'échelle. Délai de rotation négatif : prolongement du dernier changement de caméra (au plus 0,15 s).
- **Guide** : pages `Minimap`, `MinimapSize`, `MinimapBlips` (les deux dernières selon la réponse) ; `minimap_asked` absent → ces pages seules, une fois (`startSetupMinimap`).
- **Réglages du fichier seulement** : `minimap_sway` (décalage pour une rotation à fond, en hauteurs d'écran, `-0.0188 0.007` ; `0 0` le coupe), `minimap_anchor` (place de la flèche dans le cadre, `0.5 0.755`), `minimap_icon_scale` (taille des icônes du mod sur la mini-carte, 0,4 à 2, `0.78`), `menu_opacity` (opacité du menu, 0,4 à 1, `0.94`).

### Photos livrées avec le mod

- `data\photos\<numéro MapGenie>.jpg`, 768 × 432, fabriquées par `scripts/make_card_photos.py` à partir de photos prises en jeu par les relevés. Jamais d'image de MapGenie ni de Gamersky.
- `OverlayAppState::refreshCard` : la photo livrée ne sert que si le joueur n'en a pas (`card.shipped`) ; elle ne peut être ni supprimée ni choisie comme principale.
- Bouton « Partager » (`BTN_PHOTO_SHARE`) : `cardPicture` met la photo du joueur au format des fiches dans `photos-to-share\<numéro>.jpg` ; `make_card_photos.py` reprend telle quelle une image déjà à ce format. Envoi par issue ou pull request, voir `PHOTOS.md`.

### Positions et altitudes des marqueurs (pull request 38)

- `wz` : altitude ; `exact3d` : position et altitude lues dans les fichiers du jeu. Vérifié sur neuf cartes à collectionner relevées en jeu : 3 à 8 m d'écart avant, 0,4 à 1,4 m après.
- La carte en pause montre la surface de l'eau et du sol : un marqueur plus bas y est dessiné à la surface (`aboveSurface`), comme le jeu le fait pour ses propres repères.
- `Runtime3dRefiner` corrige un marqueur d'après l'objet vu près du joueur. Une position `exact3d` n'est jamais remplacée par celle du lieu de découverte : pour une cascade, c'est un point en l'air après le tremplin.

### Taille de la mini-carte et redessin (1.28)

- **Cadre** (`Config::minimapFrame`) : en unités de hauteur d'écran (`min(H, W × 9/16)`), ancré en bas à gauche. Par défaut : gauche 0,0306, largeur 0,2771, hauteur 0,1542 ; grande : 0,0292, 0,3861, 0,2139 ; marge du bas 0,0271. Mesuré en jeu en 3440 × 1440 dans les deux tailles. `minimap_rect_*` n'est écrit dans le `.ini` que s'il diffère des valeurs de la 1.27, qui valaient pour la grande taille.
- **Redessin** (`RedrawGate`) : hors de la grande carte, l'image n'est plus « vivante » ; elle compare aussi la carte ouverte, la hauteur du joueur, la caméra d'attente, la pause, la taille de la mini-carte et la liste des objets proches.
- **Délai de la mini-carte** (`MinimapDelayBuffer`) : les lectures de la caméra de la dernière demi-seconde, avec la position du joueur. La matrice est prise `minimap_turn_delay_ms` plus tôt (interpolée), et les icônes sont décalées du déplacement du joueur entre ce moment et `minimap_delay_ms` plus tôt (`shiftWx/Wy`). Touches Ctrl+`[` `]` (Ctrl+Maj pour la rotation) hors de la grande carte quand `minimap_mode=mod`. Les touches du délai sont prises par leur place sur le clavier, les deux à droite de P (`delay_keys.h`), et les textes qui les citent les montrent sous le nom que leur donne le clavier.
- **Proton** : sous Wine (`wine_get_version` dans ntdll), la fenêtre copiée a pour propriétaire celle du jeu ; menu fermé, `WM_MOUSEACTIVATE` répond `MA_NOACTIVATE` et une activation rend le focus au jeu.

### Mini-carte et icônes qui pâlissent (1.27)

- **Mini-carte** (`minimap_cam.*`, repris du fork MIT de Logard0) : parmi les contextes de vue de la carte (`0x07BC7E60`), celui qui n'est pas `pausemap` et dont la cible fait 994 × 624 ; matrice composée comme pour la grande carte. `renderMinimapIcons` projette les points non trouvés à moins de 350 m, ramène la partie de la cible montrée par le HUD (`minimap_view`) au cadre à l'écran (`minimap_rect_*`), et coupe au cadre. Mesures faites en 3440 × 1440 contre les repères du jeu (`cursor_probe=3` : cadre, joueur, repères du jeu gardés, relevés de la vue dans `minimap_probe\`).
- **HUD caché** : la vue de la mini-carte ne change pas en pause ; le mod la cache quand la télémétrie du script ne bouge plus depuis 0,25 s (les scripts s'arrêtent en pause), quand `IS_CINEMATIC_IDLE_CAM_RENDERING` est vrai, écran noir ou grande carte ouverte.
- **Pâleur** (`updatePinFade`) : souris immobile `pin_rest` secondes hors d'une icône du mod → icônes à 12 %, retour au moindre mouvement de la souris ou de la carte.

### Linux, taille de l'interface et icônes des déchets (1.26)

- **Copie d'image** (`overlay_window.cpp`) : si `CreateSwapChainForComposition` ou DirectComposition échoue (Wine), `initGraphics` recrée la fenêtre sans `WS_EX_NOREDIRECTIONBITMAP` et dessine dans une texture D3D11 ; `presentCopy` la relit (texture `STAGING`) et la donne à la fenêtre par `UpdateLayeredWindow`. Menu ouvert, le fond est un noir d'alpha 1/255 pour que la fenêtre prenne la souris partout. `overlay_copy=1` force ce mode. Tests : `test_no_graphics.cpp` (pas de carte graphique, puis pas de DirectComposition) et la souris en mode copie dans `test_verify.cpp`.
- **Taille de l'interface** (`ui_scale`, 0,8 à 1,5) : l'image est dessinée au DPI de la fenêtre multiplié par cette taille (`uiDpi()`), et la souris lue de même ; `renderNativeMapPins` divise le rayon des icônes par la taille pour qu'elles n'en dépendent pas.
- **Icônes des déchets** : 11 dessins (`armchair` à `rim`) dans `scripts/data/arcade_icons.txt` (Arcade), avec leurs versions Néon et Stickers dans les planches `assets/icons`.
- **CI** : `.github/workflows/build.yml` compile le mod et lance les deux tests sous Windows.

### Succès du jeu (1.56)

- **Lecture** : `achievements.cpp` remplace, dans la table des imports du jeu, l'adresse de `HCHttpCallRequestSetRequestBodyBytes` et de `HCHttpCallRequestSetRequestBodyString` (`libHttpClient.GDK.dll`). Chaque appel continue vers la fonction d'avant sans changement. Le corps JSON `progressUpdate` donne `id` et `percentComplete` ; rien d'autre n'est gardé. Larp vide l'index des imports de l'image : la liste est lue à sa place dans le build connu (`kGameImportList`), et les noms des deux fonctions sont vérifiés. Sinon, rien n'est installé et la page le dit.
- **Début** : un fil lancé au chargement du module, 8 s après, pour passer après les autres mods de succès (le script du mod ne démarre que plus d'une minute après le jeu). `AchievementWatch::others()` dit si l'adresse menait déjà à un autre mod : dans ce cas, pas d'annonce.
- **Nouveau ou redonné ?** `AchievementFeed` (`achievement_list.h`) : rien n'est nouveau avant la fin du premier envoi (15 s de silence, ou 90 s de jeu sans rien) ; ensuite, un succès gagné au milieu d'autres qui n'ont pas bougé vient d'un chargement.
- **Annonce** : `game_notice.h`, `notice_show` de VISE, genre « big ». Au journal : `Achievements: 26 told, 12 won`, puis `Achievements: number N won`. `achievement_notice=0` la coupe.
- **Enregistrement** : `stats.json`, `"achievements":{"7":[100,20270102]}` : pourcentage, puis jour (0 : pas gagné ; 1 : gagné, jour inconnu).
- **Textes** : `ach.N.about` dans `assets/data/lang` ; icônes et lieux dans `achievement_list.h`.
- Essai : compilé avec `LMAP_ACHIEVEMENT_TRIAL`, le mod affiche le message écrit dans `LeonidaMap\succes_message.txt` (`genre 0-4|titre|texte`).

### Menu, stats et badges (1.55)

- **Pages** : `MenuTab` (`app_state.h`) ; Accueil, Stats, Succès et menu à la manette dans `menu_pages.cpp`. `menu_tiles.h` range les catégories en douze familles. Les lignes de la liste ont une hauteur variable.
- **Statistiques** : `game_stats.h` en donne 50 (nom, type, unité). Le fil de script les lit avec `STAT_ID_GET_INT` / `STAT_ID_GET_FLOAT`, propriétaire `story000` (Jason et Lucia réunis). **Lecture seule** : aucune fonction d'écriture n'est appelée. Au journal : `Statistics: 50 of 50 answered by the game`.
- **Session, jours et records** : `play_stats.h`, `play_board.h`. Plus de 6 objets d'un coup (rattrapage au chargement) ne comptent pas comme ramassés ce jour-là.
- **Badges** : `badges.h`, 33 badges de trois étoiles et un caché. `stats_store.cpp` enregistre `LeonidaMap\stats.json` ; le supprimer remet les jours et les badges à zéro, et ceux-ci reviennent d'après les chiffres du jeu. `badge_notice=0` coupe les messages.
- **« À faire » sur la fiche** : `todo_line.h` (issue 52).
- Identifiants des statistiques : [gta6-hash-database](licenses/gta6-hash-database-MIT.txt) (MIT).

### Véhicules rares (1.54)

- Les 11 marqueurs « Rare Vehicle » (catégorie 29092) ne sont comptés nulle part par le jeu. `rare_vehicles.h` donne le modèle de chacun ; le marqueur est coché quand le joueur, vu à pied juste avant (`BoardingWatch`), est vu assis dans un véhicule de ce modèle à moins de 15 m. Rien n'est coché après un écran noir ni si le joueur était déjà au volant, et rien n'est jamais décoché.
- Clé d'un modèle : moitié basse du MurmurHash3 x64-128 (graine 0) de son nom en minuscules. `GET_ENTITY_MODEL` : on n'en compare que les 32 bits bas.
- Dans le journal, à moins de 60 m d'un de ces marqueurs, même sans coche : `Rare vehicles: model … got into at (…), … m from mg:…`. Si le modèle écrit n'est pas celui attendu, c'est cette ligne qui permet de corriger la table.

### Coffres jaunes (1.25)

- MapGenie n'a pas les coffres jaunes (contenu aléatoire). `scripts/add_yellow_boxes.py` copie ceux de Gamersky (catégorie 10296, mêmes numéros) dans le groupe `Loot` (« Butin », éteint au départ) de `mapgenie.json`, avec les notes de `scripts/data/yellow_boxes.txt` (anglais et français, traduites à la main), et nomme la catégorie dans `markers.fr.json` et `markers.ru.json`. `sync_map_data.py` l'appelle après chaque synchro.
- Le même script ajoute à la même catégorie les 1 311 autres coffres et boîtes de téléphone de `scripts/data/all_yellow_boxes.txt` (données de GTAVIMap), numéro = 10 milliards + leur numéro là-bas. Pas de texte par marqueur : `applyTexts` traduit le début du titre. De même pour les SCOOP (`scripts/data/scoops.txt`, catégories 900102 et 900103) ; Les coffres-forts et le groupe `More Places` (« Autres lieux ») viennent de `scripts/data/more_places.txt`, leurs textes de `more_places_texts.json` (partie `phrases` des `markers.<langue>.json`). `loot_markers.h` relie ce que le jeu déclare ouvert à son marqueur. Lancer `merge_gamersky.py` ensuite.

### Icônes, thèmes et touches (1.24)

- **Icônes du mod** : `scripts/data/arcade_icons.txt` fait foi (dessins, palette, catégorie vers icône) ; `scripts/build_arcade_icons.py` en fait `assets/icons/{neon,arcade,stickers}_atlas.png` et `assets/data/arcade_icons.txt`, et `--png <dossier>` une image par icône, plus `collected.png` (pour un futur rendu par ViceHook, qui ne garde que 64 images). `IconAtlasManager::art` prend l'icône du mod quand la catégorie en a une, celle de sa source sinon.
- **Thèmes du menu** : `ui_theme.h` dit ce que devient chaque couleur de l'interface dans chaque thème ; `UiRenderer::rgba` l'applique, `raw` garde la couleur telle quelle (icônes, familles). Formes dans `drawPanel`, `drawPillButton`, `drawValue`, `drawSection` ; écriture Consolas pour Arcade. Le test vérifie un contraste d'au moins 4,5 pour les textes.
- **Touches réglables** : `KeyAction`, `Config::setKey`, capture dans `InputController::captureKey` ; `keyQuietUntil` empêche la même pression, reçue aussi par ViceHook, d'agir. Le contrôle à la manette a été essayé puis abandonné : ViceHook ne cache au jeu que la croix, A et B.
- **Réglages en sections** (`settingsOpen`) et onglet Filtres rangé sous trois titres (remplacé en 1.55 par la page Carte, en douze familles).

### Affichage impossible et fiche épinglée (1.23)

- **Fenêtre cachée sans ses graphismes** : sous Proton, DirectComposition manque et la fenêtre vide couvrait le jeu de blanc. `syncToGameWindow` ne la montre que si `graphicsReady()`, et `setMenuMode` refuse d'ouvrir un menu invisible, qui garderait le clavier. Nouvelles tentatives après 2 s, 4 s… jusqu'à 60 s.
- **Repères de la mini-carte** : dessinés par le jeu, ils ne dépendent plus de `overlay_enabled`.
- **Fiche affichée** (`activeDetailMarker`) : menu ouvert, l'icône épinglée d'abord ; menu fermé, l'icône survolée d'abord.
- **`leonida_no_graphics_verify.exe <dossier assets>`** (`tests/test_no_graphics.cpp`) lance la vraie fenêtre hors de l'écran, avec DirectComposition refusé puis rendu.

### Souris sur la carte et TrueKeys (1.22)

- **Curseur du jeu** : `native_map_cam.cpp` lit aussi le curseur propre à la carte (`vpCtx + 0x19A58`, en pixels de la projection), au centre avec une manette. `steeredMapCursor` ne le suit que si le curseur de Windows est caché ou bloqué (`windowsCursorUsable`) et que celui du jeu n'est pas au centre ; sinon rien ne change. Adresse vérifiée en jeu sous VODKA ; le suivi lui-même n'y a jamais eu à servir.
- **Journal** : `Map cursor: the game has it at …` à chaque ouverture de la carte (10 fois au plus), pour les signalements.
- **`key_conflicts.h`** : TrueKeys est reconnu à son `truekeys.ini`, cherché près du programme, dans le dossier courant et près des fichiers de la ligne de commande. Les touches communes (d'après ses réglages par défaut) sont nommées une fois à l'écran (`truekeys_told`).

### Fiabilité (depuis la 1.20)

- `safe_file.h` : `progress.json`, le `.ini`, `filters.txt` et `presets.txt` sont écrits dans un fichier `.tmp`, poussés sur le disque, puis échangés. La progression remplacée devient `progress.json.bak`. Un fichier tenu par un autre programme n'est jamais pris pour un fichier absent : rien n'est écrit par-dessus, et sa lecture est retentée toutes les cinq secondes pour la progression.
- Progression abîmée : copie gardée sous `progress.json.damaged-<date>`, puis clés encore lisibles et copie de secours réunies. Un marqueur décoché juste avant peut revenir.
- Progression disparue (`progress.json` absent, `progress.json.bak` présent) : la copie de secours est reprise et réécrite comme progression. Sans les deux fichiers, c'est une nouvelle installation.
- Copies datées (`ProgressStore::keepDatedCopy`, appelée au chargement) : `backups\progress-AAAAMMJJ.json`, une par jour, faite au premier lancement du jour quand la progression a été lue normalement et n'est pas vide ; les cinq dernières sont gardées. Le mod ne supprime que les fichiers qui portent exactement ce nom.
- Retour à une copie (`ProgressStore::copies` et `restore`, `MapDataStore::restoreProgress`) : la copie remplace toute la progression. Celle d'avant est d'abord écrite dans `backups\before-restore-AAAAMMJJ-HHMMSS.json` (les trois dernières sont gardées), sauf si une copie lisible contient déjà la même chose. Si l'une des deux écritures échoue, rien ne change. Une progression encore jamais lue (fichier tenu par un autre programme) n'est pas remplacée.
- Recalage sur la sauvegarde chargée (1.41, `resyncRequested`, `resyncUnticks` dans `game_sync.cpp`, `MapDataStore::resyncProgress`) : à la demande, le fil du jeu relit tout (60 s au plus, abandonné si une autre sauvegarde se charge) et rend ce que le jeu dit trouvé ou non. Sont décochés : les objets que le jeu connaît un par un, les ensembles incomplets, les objets appris, les bassins entiers sans aucun trouvé. Jamais les kits d'armes (inventaires pas tous lisibles) ni les compteurs. Le résultat passe par `restoreProgress` : l'état d'avant reste dans les copies.
- `single_instance.h` : une seule copie du mod par jeu (mutex et événement nommés d'après le processus). La plus récente demande à l'autre de s'arrêter et démarre ensuite. Avec ViceHook 0.10.0 et plus, `unloadHandlerRegister` retire aussi les repères de la mini-carte ; avec une version plus ancienne, des repères en double peuvent rester jusqu'au prochain chargement. Une copie d'avant la 1.20 ne sait pas céder la place : le joueur est prévenu.
- Autre sauvegarde chargée (`SaveWatch`, `PassFinds` dans `game_sync.h`) : joueur absent un instant, total du 100 % qui baisse ou bondit, ou plus de quatre trouvailles d'un coup. Ce que le jeu déclare alors est relu comme au premier chargement, sans cochage par position.
- `game_build.h` : sur un autre build que celui connu, la carte et la téléportation sont coupées et le joueur est prévenu.

### Progression vers les 100 % (depuis la 1.19)

- Le mod lit la statistique `totalprogressmade` (`0xD3526971`, propriétaire `story000`, nombre décimal) avec `STAT_ID_GET_FLOAT` : sans qualificatif, le total ; avec celui d'une ligne, la part faite en pour cent. Les 35 lignes, objectifs, poids et codes sont dans `game_progress.h`, d'après [SumoNoir Achievements](https://github.com/Sumo1433/SumoNoir-Achievements) (MIT).
- Lecture toutes les cinq secondes environ pendant la partie (les scripts du jeu s'arrêtent quand sa carte est ouverte). Vérifié en jeu : 35 réponses sur 35, et la somme des lignes pondérées redonne le total. Pas vérifié : si chaque ligne change dès l'action faite ou seulement à la sauvegarde.
- Rien n'est coché à partir de ces chiffres : le jeu donne un nombre par ligne, pas lesquels. Le nombre de marqueurs cochés n'est affiché que pour les lignes où un marqueur vaut une unité du jeu.
- Un clic sur une ligne met de côté les filtres du joueur, en mémoire seulement : `filters.txt` n'est pas touché, et ils reviennent au second clic, en ouvrant la page Carte ou au prochain lancement.

### Repères sur la mini-carte (depuis la 1.1)

Le mod demande au jeu de poser ses propres repères sur les objets non collectés les plus proches du joueur ; le jeu les dessine lui-même sur la mini-carte. Ils apparaissent aussi sur la grande carte, à côté des icônes du mod (le jeu ne permet pas de les y masquer : vérifié en jeu).

- Réglage « Repères sur la mini-carte » dans le menu : désactivé (par défaut), 5, 10 ou 20. Clé `minimap_blips` du fichier `LeonidaNativeMap.ini`.
- Seules les catégories activées de la source affichée comptent, dans un rayon de `minimap_blip_range` mètres (300 par défaut). La liste est recalculée chaque seconde : un objet coché ou ramassé perd son repère, le suivant le plus proche en reçoit un.
- Icône par famille (depuis la 1.2) : `data/minimap_icons.txt`, une règle par ligne `<style> <icône ou -> <catégorie ou groupe MapGenie>` ; la règle d'une catégorie l'emporte sur celle de son groupe, le reste garde le style par défaut (`minimap_blip_style`, `blip_style_pickup_object`). Icônes dont l'existence est vérifiée : pistolet pour les variantes d'armes ; billets pour les braquages, doublons et trésors de Kenton ; bateau pour les épaves ; voiture pour les véhicules, cascades et courses ; tête de mort pour les opérations illégales. Pour les familles sans icône connue (cartes, exploration, art urbain, WAiNK, style, sports, activités), seul le style change. Si le jeu refuse un style, le style par défaut est utilisé. Sans le fichier, seule la règle des armes s'applique.
- Fiche du jeu (depuis la 1.3) : sur la grande carte, le sélecteur du jeu ouvre une fiche sur nos repères ; sans texte, elle s'affichait en carré noir. Le mod lui donne un texte du jeu avec `_SET_BLIP_LABEL_KEY(repère, clé de texte)` : pour les variantes d'armes, l'identifiant du kit, qui est la clé du nom de l'arme dans le texte du jeu (affiché dans la langue du jeu, par exemple « 1922 L'argenté ») ; pour le reste, la clé `0x33E2E9FD` (« Pick-up »). Vérifié en jeu : les identifiants des autres familles (opération, carte, flamant, boîte à livres, livre, panier) ne sont pas des clés de texte. Réglable par les lignes `label <type> item|0x…` de `data/minimap_icons.txt`. Les repères s'affichent aussi sur la grande carte, quel que soit le réglage de l'icône.
- Sélecteur de la manette (depuis la 1.3) : à la manette, le jeu fait défiler la carte sous un sélecteur fixe, qui se trouve sur le point visé par la carte (gestionnaire de carte `+0x430`, vérifié en jeu avec `cursor_probe=1`, qui dessine ce point et le centre de la carte). Dès que la carte défile alors que la souris est immobile, la fiche du mod suit ce point au lieu de la souris ; elle revient à la souris dès qu'elle bouge.
- Catalogue de recherche : avec `minimap_blip_catalog=1` dans le `.ini`, le mod pose une fois par session, autour du joueur, les noms de `data/minimap_catalog.txt` (12 par cercle, à 40, 80, 120 et 160 m, dans le sens des aiguilles d'une montre à partir du nord), pendant cinq minutes, et note dans `ViceHook.log` l'emplacement de chacun. Le jeu ne permettant pas de relire l'icône d'un repère, c'est le seul moyen de savoir si un nom d'icône existe.
- Fonctions du jeu utilisées, sur la version 1794606036 uniquement : `BLIP_ADD_FOR_COORDS(style, position)`, `DOES_BLIP_EXIST(repère)`, `REMOVE_BLIP(adresse du repère)`. La dernière lit le repère à l'adresse fournie puis le met à zéro (vérifié dans le code du jeu), il faut donc lui passer une adresse et non la valeur.
- Si le jeu refuse un repère, la fonction s'arrête pour la session et l'écrit dans `ViceHook.log`.
- **Icônes du mod sous VISE** (`vise_icons.h`, `icon_pixels.h`) : quand `vise_core.dll` est chargé, `ViseMapIcons::attach` prend la table de VISE (`vise_core_get_gameui_api`, en-têtes copiés dans `native-overlay/src/vise/`, MIT). Le fil de dessin lit la planche du thème en pixels (`loadPictureRgba`, WIC, Windows seulement) et découpe l'icône de chaque catégorie (`ownRect`) ; le fil du jeu en fait une image (`map_sprite_add`, RGBA, `FRAME_NONE`) et un style (`map_style_add`, parent : celui des planques) nommés `leonida_icon_<numéro>`, et pose le repère avec ce style au lieu de la règle de `minimap_icons.txt` (pas de `SET_BLIP_SPRITE`). VISE garde 64 noms d'images et 64 de styles pour tous les mods : le mod en prend 40 au plus et ne peut pas les rendre, donc il les réutilise : quand le thème ou les catégories changent, un nom qu'aucun repère n'affiche plus (`BlipTracker::usesStyle`) reçoit une autre image. VISE garde aussi chaque image faite (256 pour tous les mods) : une icône reprend le nom qu'elle avait, et le mod en fait 200 au plus ; au-delà, l'icône du jeu. `VISE_ERR_UNAVAILABLE` (jeu pas prêt) : redemandé au tour suivant ; `VISE_ERR_NOT_SUPPORTED` : coupé pour la session. À la sortie (`leaveGame`), les repères sont retirés, puis les styles et les images rendus. `vise_icons=0` dans le `.ini` garde les icônes du jeu. Le menu et le guide disent « icônes du mod » et conseillent ce mode quand VISE est là (`viseFound`). Sous ViceHook 0.24, `mapSpriteAdd` ne montre l'image du mod que sur la mini-carte (icône de banque sur la grande carte, [issue 86 de ViceHook](https://github.com/0x000NULL/vicehook/issues/86)) : pas utilisé pour l'instant.

### Itinéraire et tournée (1.33)

- Touche `route_key` (U) : `InputController::performRoute`. La destination du jeu est posée par le fil du jeu (`SharedBridge::requestRoute`, `HUD::_SET_NEW_WAYPOINT_AT_COORD` 0x43D5F41AED047FF0 : x, y, z en flottants puis 0) et effacée par `SET_WAYPOINT_OFF` ; `IS_WAYPOINT_ACTIVE` et `_GET_WAYPOINT_COORDS` sont relus toutes les 10 images dans la télémétrie (`waypointActive`, `waypointWx/Wy`). Le jeu arrête les scripts des mods pendant sa carte : une destination demandée depuis la carte est posée à sa fermeture.
- En jeu, le plus proche non trouvé des filtres (`MapDataStore::nearestUncollectedRef`) ; sur la carte, le marqueur de la fiche. Sous VISE, les touches reçues par ViceHook arrivent après la fermeture de la carte : la touche n'est prise par ce chemin que carte ouverte ; en jeu, seulement par la lecture directe (`GetAsyncKeyState`).
- Suivi (`followRoute`) : l'objet trouvé (`collectedCached`), le plus proche restant de sa catégorie (`route_next`) ; une destination du joueur à plus de 15 m de la nôtre arrête le suivi. Pas tant que la demande attend la fermeture de la carte (`SharedBridge::routePending`) : la destination lue date alors d'avant elle. `clearRoute` enlève l'itinéraire du mod ; `RouteRequest::ownOnly` interdit de toucher à la destination du joueur.
- Tracé à part (`gps_route.h`, VISE 0.9.8 ou plus récent) : quand VISE offre `VISE::_START_GPS_ROUTE_TO_BLIP` (numéro 0x5649534547505332, appelé comme une fonction du jeu par le pont ViceHook) et que le jeu a `PATH::_STOP_ROUTE_IN_GPS_SLOT` (0xFD65655FBAC675BE), le fil du jeu pose un repère de style objectif (0x1857A152, modificateur 0x11FE3AE6, couleur 0x0490DEB3) et lance le tracé vers lui dans l'emplacement `route_slot` (2 ; 0 : la destination du joueur). `GpsRoute` : `set` (l'ancien tracé d'abord, puis son repère), `clear`, `poll` (repère disparu avec une autre partie). Tant que ce tracé est en place, `waypointActive` et `waypointWx/Wy` de la télémétrie décrivent ce tracé et non la destination du joueur : le fil de l'interface n'a pas changé, et une destination du joueur n'arrête plus le suivi. Un refus du jeu : la destination du joueur jusqu'à la fin de la session.
- Nom sur la fiche du jeu (`blip_text.h`) : `MAP::_BLIP_SET_TEXT` (0x6D506409F43F5177) reçoit le repère et un objet texte, à +0x18 un fournisseur dont la quatrième méthode rend la chaîne C, que le jeu copie pendant l'appel (trouvé par MP Framework, `mods/sixm/src/playerblips.rs`). `blipTextFor` retire `~`, `<`, `>` (balises du jeu) et les caractères de contrôle, 48 caractères au plus. `blip_names=0` : le texte de la clé (`label` de `minimap_icons.txt`). Sur le build connu seulement.
- Tournée (`Maj` + U, `startTour`) : `route_plan.h` choisit les plus proches (et les ordonne : glouton puis 2-opt, méthode de CompletionistVI) ; en cours de route, `goToTourStop` prend toujours le plus proche des arrêts restants depuis le joueur ; arrêt suivant si trouvé, ou atteint (`kTourReachM` 40 m) puis quitté (`kTourLeftM` 90 m) ; `tour_length` 5 à 20.

### Menu à la manette (1.34)

- `pad_menu.h` : la méthode de CompletionistVI, réécrite. Le fil du jeu lit les boutons par les commandes du jeu (`PAD::IS_CONTROL_PRESSED`, puis `GET_CONTROL_UNBOUND_NORMAL`, qui bouge encore là où le jeu a coupé la commande) ; menu fermé, seulement les deux boutons du raccourci. Ouvert, il coupe chaque image `PAD::DISABLE_CONTROL_ACTION` sur la liste à pied ou en véhicule (noms de commandes de CompletionistVI), et le tir à pied (`DISABLE_PLAYER_FIRING`). Pas sur la carte de pause ni le menu du mod ; seulement sur le build connu (`padMenuNativesPresent`).
- `PadMenu::update` donne une `PadCommand` au fil de l'interface (`SharedBridge::pushPadCommand`), qui la fait par `InputController::onPadCommand` avec les mêmes fonctions que le clavier (`routeFromPlayer`, `startTour`, `teleportTo`, `collectMarker`, `executeButton` pour les réglages d'affichage). L'interface dit au fil du jeu les lignes cachées (`padHiddenRows` : « Montrer l'endroit exact » seulement quand l'itinéraire vise un cercle).
- `.ini` : `pad_menu` (1), `pad_menu_combo` (`down`, `up`, `left`, `right`, `sticks`).

### Cercle de recherche (1.34)

- `search_circle.h` : le centre du cercle d'un objet, calculé depuis sa place (FNV-1a au décimètre) : un angle et une distance entre 0,2 et 0,8 du rayon. `MapDataStore::shownPos`, `vague` et `reveal` ; `Marker::revealed` ne dure que la session. `OverlayAppState::markerWorldPos` passe par `shownPos` : carte, mini-carte, repères du jeu, itinéraire, tournée, téléportation et distances suivent. « Marquer comme trouvé » à la manette cherche, lui, l'objet réel (`nearestUncollectedRef(..., exact=true)`).
- Repères du jeu : sous chaque repère, une zone ronde `MAP::BLIP_ADD_FOR_RADIUS` (0x15C345EFBC2ED6F4) avec le style de zone de recherche du jeu (0xDE4F6F5C, celui de CompletionistVI). Tournée : un arrêt est atteint dans le cercle, quitté au-delà du rayon + 50 m.
- `.ini` : `search_circle` (0, 25, 50, 100, 150).

## Reprendre ce qui a été collecté avant le mod

Le jeu ne connaît les objets que par un code interne, sans position. `data/game_items.txt` relie ces codes aux marqueurs MapGenie, avec des règles vérifiées chacune en jeu sur des points déjà cochés à la main :

- cartes à collectionner : même nom de personne, couleur comparée sur son dernier mot ;
- variantes d'armes uniques : le titre du marqueur commence par le nom du jeu ;
- flamants : « Cocaine Flamingo N » est le N-ième code de flamant, dans l'ordre des noms ;
- boîtes à livres : « Book Swap N » est `collectiblelibrarybook00N` ;
- opérations illégales : même nom que le marqueur ;
- doublons et une partie des paniers de basket : position exacte connue, marqueur le plus proche.

### Synchronisation automatique (depuis la 1.0.0-fr.6)

Le mod coche lui-même les objets que le jeu déclare trouvés, en ajout seul (il ne décoche jamais) :

- `data/game_items.txt` (généré par `scripts/build_game_item_map.py`) associe le code du jeu à la clé de progression du marqueur ;
- cartes, flamants et boîtes à livres : le fil de script interroge le jeu avec `_COLLECTABLE_GET_NUM_FOUND`, quelques objets par tick, puis recommence régulièrement, ce qui prend aussi en compte les ramassages en cours de partie (uniquement sur le build `1794606036`) ;
- opérations illégales : le fil de script lit la statistique `ganglocationcleared` de chaque lieu (`STAT_ID_GET_BOOL`) ; variantes d'armes : il regarde si le kit est dans l'inventaire d'un des personnages (`_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID`). Seul l'inventaire du personnage joué est lisible ; celui de l'autre s'ajoute quand on change de personnage. Ce que le jeu a répondu est écrit dans `sync_state.txt`. Vérifié en jeu : 14 lieux sur 14, et un compte d'armes cohérent avec le compteur « Variantes » du jeu. Le mod n'écoute plus aucun plugin de suivi (port UDP 8766 retiré en 1.4) ;
- trésors de Kenton : le jeu les numérote de 1 à 30 sans nom, mais les range en cinq catégories, une par épave. Leurs tailles en désignent deux (5 et 7 trésors) ; les trois autres en ont 6 chacune et partagent un lot (`treasure6`). Un trésor ramassé en cours de partie coche le plus proche du joueur, à 60 m au plus ; un lot complet coche aussi ses épaves (`<lot>_wreck`, un sous-lot sans code). Même règle pour les quatre doublons du Nuestra Señora del Ocio. Pas encore vu en jeu ;
- familles sans nom commun avec la carte (art urbain AHOL, montres, paniers de basket, tatouages et coiffures de magazine, doublons, météorites, lieux WAiNK et découvertes sous-marines, lectures et autres objets que le jeu ne nomme pas) : quand le jeu commence à déclarer l'objet trouvé en cours de partie, le mod coche le marqueur non collecté le plus proche du joueur dans la famille, à 60 m au plus (vérifié en jeu : art urbain à 3–13 m ; montres, lieux WAiNK, découvertes sous-marines et météorites à 0–2 m, en 1.6). Voir plus bas pour ce qui a été ramassé avant la session ;
- compteurs de catégorie (depuis la 1.1) : le jeu range chaque objet à collectionner dans une catégorie et compte les trouvailles par catégorie (`_COLLECTABLE_GET_CATEGORY`, `_COLLECTABLE_CATEGORY_GET_NUM_FOUND`). Pour les familles dont tous les codes ne sont pas connus — magazines, livres et BD (45 objets dans le jeu, 16 codes connus), quatre séries de cartes, météorites — une ligne de type `n` associe la catégorie à une famille de marqueurs. Quand le compteur monte de plus que ce qu'expliquent les codes connus de la catégorie, et que l'écart se confirme au passage suivant, le mod coche le marqueur non collecté le plus proche du joueur dans la famille (60 m au plus). Les magazines ont un code par numéro et non par titre : les noms `collectiblemagazine<thème>` existent dans le jeu mais répondent toujours 0. Les catégories répondues par le jeu sont dans `scripts/data/collectable_categories.txt` (option `--categories` du générateur) ; elles ont été relevées avec la sonde de recherche, qui écrit maintenant pour chaque ligne de `probe_names.txt` (nom, ou code écrit `0x…`) le nombre trouvé, le nombre remis, la catégorie et les totaux de la catégorie ;
- réglage « Synchronisation avec le jeu » (`game_sync` dans le `.ini`, activé par défaut) ; le journal contient des lignes `Game sync: …`. Depuis la 1.16, un son signale un point coché pendant le jeu (`collect_sound`) et le nombre s'affiche à l'ouverture de la carte : un message en jeu afficherait la fenêtre du mod par-dessus le jeu et ferait baisser la fluidité.
- réglage « Relevés » (`surveys` dans le `.ini`, 0 par défaut) et touche `photo_key` (aucune par défaut) : `SurveyDesk` (`survey_desk.cpp`). Le fil du jeu lit à chaque image le nombre trouvé de chaque catégorie (`pickup_watch.h`) et signale une hausse de 1 à 4 ; l'objet est ensuite cherché en priorité dans sa catégorie. `SurveyRecorder` photographie la fenêtre du jeu sur son propre fil (`game_capture.cpp`, Windows Graphics Capture, milieu de l'image en 16:9) et écrit `LeonidaMap\releves\releves.jsonl` (une ligne par relevé) et `releves\photos`. Mesuré en jeu le 25/12 : pour une carte, le compteur monte pendant le geste ; pour un art d'Ahol, 0,7 à 2,4 s après l'affichage du nom.
- fiches : `marker_edits.cpp` (`releves\fiches.json` : position, note, photo principale), appliqué par `MapDataStore::applyEdits` par-dessus `ox, oy` ; `survey_index.cpp` range les relevés par marqueur et décide des corrections (`correctionFor`, catégories de `preciseCategory`) ; `photo_view.cpp` lit une photo sur son propre fil ; `text_box.h` est la zone de texte de la note.

### Cascades et points de méditation (depuis la 1.7)

Le jeu les enregistre comme des statistiques du propriétaire `story000` (tables de Save Garage, vérifiées en jeu avec `stat_probe=1`) :

- identifiant d'une statistique pour `STAT_ID_GET_INT` / `STAT_ID_GET_BOOL` : champs de 32 bits `{base, qualificatif, propriétaire}` (`lmap::makeStatId`). Pour un lieu de gang, le lieu est le **propriétaire**, sans qualificatif, d'où le `{ganglocationcleared, lieu}` des opérations ;
- cascade : `completionstate.<code>` (0 pas faite, 1 faite, 3 faite avec son défi). La sonde a lu 6 sauts faits, autant que le compteur du jeu `uniquestuntscompleted.stuntjumps`, et les 5 cochés à la main en faisaient partie ;
- point de méditation : `0xA74BEE3D.<code>` (oui/non) ; 2 faits, autant que `uniquemeditations`.

Dans `data/game_items.txt` (générateur `scripts/build_game_item_map.py`) :

- type `t` : 372 cascades reliées à leur marqueur exact (130 sauts, 202 passages sous un pont, 40 vols sur la tranche) par le nom du lieu dans `ui/map/places.json` de Save Garage, puis par position pour les rares noms ambigus ; cochées au chargement, y compris celles faites avant le mod ;
- type `j` : 25 base jumps, sans lien connu, famille `base_jump` ; le jeu déclare le saut fait à l'atterrissage, loin du marqueur (le départ) : le mod cherche le marqueur le plus proche le long des positions du joueur des deux dernières minutes ;
- type `m` : 18 points de méditation (11 marqueurs sur la carte), famille `meditation`, marqueur le plus proche dans un rayon de 60 m.

Les deux derniers types profitent des correspondances apprises et de la règle « famille entière » (base jumps : 25 codes pour 25 marqueurs). Les véhicules remarquables ne sont pas des statistiques.

### Lieux de braquage (depuis la 1.8)

Le jeu compte les braquages de chaque lieu dans la statistique `robbed.<lieu>` du propriétaire `story000` (sonde : 16 lieux non nuls pour 19 lieux braqués au compteur général, qui compte aussi deux commerces du passage scénarisé de l'histoire et un kiosque). Ce compteur dit « braqué au moins une fois » ; l'état « entièrement braqué » (caisse, coffre, chambre forte) est dans une autre partie de la sauvegarde, que le mod ne peut pas lire. Règle choisie par l'utilisateur : un lieu braqué une fois est coché.

La liste des 175 lieux (code, type, nom) vient de `engine/robberies.py` de Save Garage. Le générateur les relie aux marqueurs du groupe « Robberies » par le nom ; la carte écrit les banques et prêts « <lieu> <marque> [Big] Bank » là où le jeu écrit « <marque> - <lieu> », et la taille indiquée par Save Garage ne correspond pas toujours au classement de la carte : le nom de la bonne taille est essayé d'abord, les autres formes ensuite parmi les marqueurs libres. Résultat : 160 lieux reliés exactement (type `r`), 4 noms présents deux fois sur la carte (deux grandes Lombank d'Ocean Beach, trois paires de supérettes) en familles de deux départagées par position (type `q`), 7 lieux sans marqueur ignorés. Distributeurs, coffres-forts, labos et contacts ne sont pas dans cette liste.

### Drones, défis de course et stands de tir (depuis la 1.12)

Statistiques lues avec `STAT_ID_GET_INT`, vérifiées en jeu le 15 décembre 2026 avec la sonde (`lmap::gameStatOf` donne la statistique et le seuil de chaque type) :

- type `d`, parcours de drone : `completionstate.<routea|routeb|routec>`, propriétaire = le lieu (`draperisland`…) ; 1 terminé, 3 sous le temps à battre. Coché dès 1. La description du marqueur donne le lieu (« Type ») et le numéro du parcours ;
- type `h`, défi de course : `highestmedal.<défi>`, propriétaire `story000` ; 1 terminé sans médaille, 2 bronze, 3 argent, 4 or. Coché dès 2 ;
- type `a`, niveau d'un stand de tir : `highestmedal.<beginner|intermediate|advanced|master>`, propriétaire = le stand (`rodgersundeadrange`…), même échelle. Les niveaux d'un stand forment un lot : son marqueur est coché quand tous ont au moins le bronze.

Les lignes `d` et `a` de `data/game_items.txt` portent en plus le propriétaire et le qualificatif ; leur premier champ est le code de « propriétaire.qualificatif ». Les noms viennent de Save Garage ; cinq défis qu'il ne connaît que par leur code ont été retrouvés par calcul (`scripts/make_stat_probe.py`). Vérifiés en jeu par une activité : le parcours « Draper Island Terminal », le défi « Dirt Track Trial » et le stand Zombie (Novice). « Speedway Trial » de Boone (`hamletambienttimetrial`) est relié par élimination.

Courses : le jeu les compte par code (`raceswon.<code>`, victoires seulement), sans nom connu, et plusieurs partent du même endroit ; elles ne sont pas reliées une à une (voir les circuits, 1.13). Seule « Mud Club - Oval - Skid Loop » est identifiée (`e9bf7da0`).

### Coffres-forts, circuits, distributeurs et labos (depuis la 1.13)

- Coffres-forts : chaque ligne `+ <opération> <coffre>` de `data/game_items.txt` coche le coffre avec son opération illégale (`ganglocationcleared`). 39 des 40 marqueurs se disent « Key Valuable » d'une opération, le dernier (entrepôt de Brooks Boatworks) est sur le même site ; chacun est relié à l'opération la plus proche (105 m au plus). Selon les guides cités par Save Garage, un lieu n'est nettoyé qu'une fois tous ses objets de valeur pris.
- Opérations ajoutées : « Nova Auto Junkyard » s'appelle « M7 Compound » dans Save Garage (`compoundm7junkyard`) ; « Illegal Goods Store » (`compoundpttyillegalgoodsstore`) a la même statistique mais ne compte pas dans les 39 du 100 %.
- Type `v`, circuit : `uniqueraceswon.<groupe>`, propriétaire `story000`, nombre de courses différentes gagnées. Ses courses forment un lot, coché quand ce nombre atteint celui des marqueurs du circuit (dernier champ de la ligne).
- Type `x`, distributeurs remorquables : `robbed.atmrobberylocations`, propriétaire `story000`, monte de un quand un distributeur est arraché (vérifié en jeu le 15 décembre 2026 sur deux d'entre eux ; l'argent arrive plus tard, dans `robbedcashvalue.atmrobberylocations`). À chaque hausse de un, le mod coche le marqueur « ATM (Towable) » le plus proche du trajet de la dernière minute (30 m au plus du trajet, 150 m au plus du joueur). Les marqueurs déjà cochés comptent dans la recherche : arracher deux fois le même n'en coche pas un voisin.
- Depuis la pull request 37, les labos sont lus un par un (type `b` : `_IS_STATE_FLAG_OF_CONTENT_LOCATION_SET(lieu, 7)`), comme des missions et rencontres (`b`, `M` : médaille de la mission, `F` : rencontre épuisée, lue en mémoire, jamais décochée par le recalage). Vu en jeu le 29 décembre 2026 : 20 labos sur 20. Les 11 identifiants `collectiblemagazine…` répondent toujours 0 : les magazines restent suivis par position. Le compte d'une catégorie comprend les doubles.
- Type `y`, labos (avant) : `sidetaskscompleted`, propriétaire `story000`, compte toutes les tâches facultatives. Vu en jeu le 15 décembre 2026 : 69 → 70 à la fin de « North Crosstown Lockup Lab », le joueur à 7 m du marqueur. À chaque hausse de un, le mod coche le labo situé à 45 m au plus du trajet des dix dernières secondes (25 m au premier essai : « Central Crosstown Lockup Lab » manqué, le joueur à 25,7 m ; deux labos sont à 66 m l'un de l'autre au moins). Une autre tâche facultative terminée au même endroit cocherait le labo à tort. `numcompleted.syntheticslabmissions` existe mais n'a pas bougé. `ao_deal_t_synth` est la mission « Take Out Kitty Litter ».
- Type `u`, véhicules remarquables (237 marqueurs, 25 collections) : le catalogue du jeu compte tous les véhicules rencontrés (`studied.vehicles`, propriétaire `story000`) et, parmi eux, les modèles de base (`studied.<2b12592f>`, la ligne « BASE MODEL VEHICLES » de la liste des 100 %) ; la différence est le nombre de véhicules remarquables entrés au catalogue (source : `engine/compendium.py` de Save Garage, vérifié par son auteur sur une vingtaine de sauvegardes). Le jeu ne dit pas lequel : à chaque hausse de un pendant la partie, le mod coche le véhicule remarquable non coché le plus proche du joueur (60 m, ou le long des dix dernières secondes de trajet). Ceux rencontrés avant le mod restent à cocher à la main ; leur nombre est écrit dans `vise.log` au chargement (« standout vehicles in the game's compendium »). Vérifié en jeu le 23 décembre 2026 : le compteur monte au moment du scan, le véhicule a été trouvé à 2 m du joueur. Depuis la 1.41, une hausse de deux ou trois entre deux lectures coche autant de véhicules, cherchés le long de la dernière minute du trajet (`CounterRise::rise`, `counterMostAtOnce`) ; au-delà, c'est pris pour une autre sauvegarde.

### Rattrapage au chargement des familles par position (depuis la 1.4)

Aucune fonction du jeu ne donne la position d'un objet à collectionner (vérifié dans la table des natives du build `1794606036` : seules existent les fonctions de comptage et de catégorie). Au chargement, le mod sait donc qu'un objet d'une famille par position est trouvé, sans savoir lequel des marqueurs c'est. Trois cas sont rattrapés :

- **correspondance apprise** : quand un objet de type `p` est coché par proximité à 25 m au plus, le couple code → marqueur est ajouté à `LeonidaMap\learned_items.txt` (à côté de `progress.json`, conservé lors des mises à jour). Aux chargements suivants, si le jeu déclare ce code trouvé, ce marqueur est coché directement ; en cours de partie aussi, sans recherche du plus proche. Un marqueur appris qui n'appartient pas à la famille du code est ignoré. Une ligne fausse peut être supprimée à la main, jeu fermé ;
- **famille entière** : pour les familles qui ont autant de codes que de marqueurs (depuis les places relevées ci-dessous : art urbain AHOL 9, montres 32, tatouages 4, styles de Lucia 2), quand le jeu déclare tous les codes trouvés, tous les marqueurs sont cochés ;
- **catégorie entière** : pour un compteur de catégorie (type `n`) dont le total du jeu (`_COLLECTABLE_CATEGORY_GET_NUM_COLLECTABLES`) égale le nombre de marqueurs de la famille (les quatre séries de cartes `cat_*` : 24, 24, 36 et 18), quand le compteur atteint ce total, tous les marqueurs sont cochés. Les magazines (45 objets pour 60 emplacements) ne sont jamais concernés.

Le reste de ce qui a été ramassé avant le mod est à cocher à la main tant que la famille n'est pas terminée.

**Places relevées dans les fichiers du jeu** (`scripts/data/collectable_markers.txt`, `link_known_markers`) : 338 codes qui se cochaient par position ont maintenant leur marqueur (type `c`) et se cochent au chargement. Le jeu donne la place de ces codes dans `story000.rpf` : `data/metadata/progression/collectibles_story000.zmt` (code, catégorie, position) et les zones `levels/americas/gameshapes/americasstory000.rpf` (code, forme) ; lus avec vicerpf (`convert`). Chaque code est relié au marqueur le plus proche de sa famille (51 m au plus) ; les 50 couples déjà appris en jeu concordent tous, et chaque catégorie du jeu tombe sur une seule catégorie de la carte. Trois couples de 63 à 136 m sont reliés par élimination (seul code et seul marqueur restants). Sans place : météorites, magazines et livres, presque toutes les montres. Cinq codes de la catégorie `C8922BEB` n'ont pas de marqueur sur la carte.

### Import depuis la sauvegarde du jeu

Pour ce que le jeu ne permet pas d'interroger en direct (braquages, cascades, magazines), `scripts/import_save_progress.py` lit le résultat de l'analyse d'une **copie** de la sauvegarde et ajoute les points correspondants à `progress.json` (ajout seul, sauvegarde `.before-save-import.bak`). Il ne lit ni ne modifie jamais la sauvegarde elle-même.

L'analyse est faite par des outils tiers, volontairement hors de ce dépôt :

- [Save Garage](https://github.com/NotHGM/save-garage) (GPL-3) : moteur de lecture et `ui/map/places.json` ;
- [LootGoblinTracker](https://github.com/Matotoru/LootGoblinTracker) : `server/save_parser_bridge.py`, qui produit le JSON attendu par notre script (il cherche Save Garage dans son dossier `vendor/save-garage`) ;
- les sauvegardes sont chiffrées : les quatre valeurs nécessaires viennent de l'outil de déchiffrement référencé par Save Garage (`KEYS_SOURCE_URL` et son empreinte SHA-256 dans `engine/xboxsave.py`), lu comme du texte ; paquet Python `cryptography` requis. Ces valeurs ne doivent pas être versionnées.

Les sauvegardes sont dans `<jeu>\data\7952987A\saves\…\SARC00xx~…\v…\0` (`SARC0015` est la sauvegarde automatique). Procédure, jeu fermé : copier le fichier `0` le plus récent, lancer `save_parser_bridge.py <copie> --keys <keys.json>` et rediriger sa sortie vers un fichier, puis lancer notre script sans `--apply` pour voir, avec `--apply` pour écrire.

Règles, vérifiées sur des points déjà cochés à la main :

- magazines : le jeu n'a qu'une entrée par titre (11 titres), trouvable à plusieurs endroits ; tous les emplacements d'un titre trouvé sont cochés. 11:59 et Foiled ne sont pas encore départagés entre « conspiracy » et « prepper » ;
- braquages : même nom que le marqueur ;
- cascades : le code de la sauvegarde a une position exacte dans `places.json` ; marqueur du même type le plus proche (5 sauts sur 5 retrouvés, à 7–62 m) ;
- épave del Ocio : quatre trouvailles sans nom, cochées d'un bloc avec l'épave quand les quatre sont trouvées (règle aussi appliquée par le mod).

Restent non reliables faute de position ou de nom : montres ramassées avant le mod (sauf famille terminée ou correspondance apprise, voir plus haut), véhicules remarquables scannés avant le mod, points de méditation.

### Origine des codes

Les codes du jeu et leurs noms viennent de [Save Garage](https://github.com/NotHGM/save-garage) (NotHGM, GPL-3) : son moteur liste les objets à collectionner, les cartes, les kits d'armes et les lieux des gangs. Les 99 doublons et 46 paniers de basket sont reliés à leur marqueur exact grâce aux positions de son `ui/map/places.json`, elles-mêmes issues de [la carte interactive de jeanropke](https://jeanropke.github.io/GTAVIMap/), dont les conditions autorisent la réutilisation des données. Le générateur prend un checkout de Save Garage en argument (`--save-garage`) ; rien n'en est copié ici, sauf les codes qui se retrouvent dans la table générée, distribuée pour cette raison sous GPL-3 (`assets/data/game_items.LICENSE.md`). Le lien entre chaque code et un marqueur de la carte est fait par `scripts/game_item_rules.py`.

L'idée de s'appuyer sur ces codes vient de [LootGoblinTracker](https://github.com/Matotoru/LootGoblinTracker) (Matotoru), un tracker externe dont le plugin annonce les objets trouvés sur le port local. Aucune partie de son code n'est reprise ; seuls les identifiants des objets que personne n'a encore nommés (son `server/unnamed_collectibles.json`, option `--unnamed-ids`) sont ajoutés au lot « divers » de la table, avec mention de la source.

### Recherche de codes inconnus

Pour les familles dont on ne connaît pas les codes (magazines, livres, BD…) : placer dans `Vodka\mods\LeonidaMap\` un fichier `probe_names.txt` (un nom candidat par ligne, `#` pour un commentaire). Une fois la partie chargée, le mod interroge le jeu pour chaque nom et écrit `probe_results.txt` (`<réponse> <nom>`). Sans ce fichier, rien n'est fait.

### Import ponctuel

Procédure : capturer le flux UDP d'un plugin de suivi pendant le chargement d'une partie (un objet JSON par ligne), fermer le jeu, puis lancer `scripts/import_game_progress.py` sans `--apply` pour voir ce qui serait ajouté, et avec `--apply` pour écrire. Le jeu doit être fermé : le mod garde la progression en mémoire et réécrirait le fichier.

## Compiler et tester

Prérequis : Visual Studio Build Tools 2022 (MSVC x64).

```powershell
.\build-fr\compile-local.cmd
```

```powershell
.\build-fr\leonida_native_verify.exe <dossier LeonidaMap installé>
```

Lancé depuis la racine du dépôt, il compare aussi les textes aux relevés de la 1.4 (`native-overlay/tests/data/`). Les scripts Python ont leurs propres tests : `python -m unittest discover -s scripts/tests`.

Le programme de vérification (`native-overlay/tests/test_verify.cpp`) contrôle la configuration, la projection (dont les cas ultralarges), la synchronisation caméra, les données françaises, le suivi de collecte, les fichiers de langue (lecture, repli sur l'anglais, contrôles des contributions, textes de la 1.4 inchangés en anglais, français et chinois, textes des marqueurs par langue), la table des objets du jeu (familles, ensembles, compteurs de catégorie), le rattrapage au chargement (correspondances apprises, familles et catégories entières), le choix des objets proches pour la mini-carte, les règles d'icônes et d'étiquettes, et un rendu Direct2D hors écran. Il ne modifie ni `progress.json` ni le `.ini`.

### PengVIn (Linux natif, expérimental)

PengVIn fait tourner le même build du jeu nativement sous Linux et charge des mods natifs (`.so`). `native-overlay/leonida-map-tracker/` compile les sources de `native-overlay/src` **sans les modifier** contre des en-têtes Windows de remplacement (`include/`) et une couche qui fait avec l'interface de PengVIn ce que le mod demande à Windows et à ViceHook (`src/`) : le script de ViceHook devient une fibre de PengVIn, les natives passent par `natives.invoke`, les `__try` par `memory_ext.run_guarded`, la fenêtre du mod prend le focus exclusif de PengVIn quand le menu est ouvert, et chaque image Direct2D est enregistrée (triangles en pixels avec un bord d'un pixel qui s'efface, pour l'anticrénelage ; textes) puis dessinée par le rappel `overlay` de PengVIn.

Prérequis : g++ 12 ou plus récent (ou clang++ 15).

```sh
native-overlay/leonida-map-tracker/build.sh
native-overlay/leonida-map-tracker/tests/smoke.sh
```

Le dossier du mod est `native-overlay/leonida-map-tracker/dist/leonida-map-tracker` (`mod.toml`, `libleonida_map_tracker.so`, `fonts/`, `LeonidaMap/`). Le test lance le mod sans le jeu dans un faux PengVIn, ouvre le menu avec `N`, vérifie qu'il dessine, qu'il prend et rend le focus et qu'il s'arrête vite, et laisse l'image du menu dans `native-overlay/leonida-map-tracker/build/smoke_menu.rgba`. La CI le compile et le lance sous Ubuntu à côté de la compilation Windows. Détails et licences (l'en-tête de PengVIn est sous GPL-3.0-or-later) : [native-overlay/leonida-map-tracker/README.md](native-overlay/leonida-map-tracker/README.md).

## Installer

1. Fermer le jeu (le `.asi` est verrouillé tant qu'il tourne).
2. Sauvegarder le `.asi` installé **hors de** `mods` (un `.asi` laissé dans `mods` serait chargé).
3. Copier `build-fr\LeonidaNativeMap.asi` dans `Vodka\mods\`.
4. Copier `assets\data\game_items.txt`, `minimap_icons.txt` et `minimap_catalog.txt` dans `Vodka\mods\LeonidaMap\data\` (synchronisation avec le jeu, icônes de la mini-carte, catalogue de recherche).
5. Les données et réglages restent dans `Vodka\mods\LeonidaMap\` (`data\`, `icons\`, `LeonidaNativeMap.ini`, `progress.json`).

Ne pas toucher aux réglages graphiques du jeu ni aux autres mods pour corriger un problème propre à NativeOverlay.

## Raccourcis (édition NativeOverlay)

| Touche | Action |
|---|---|
| N | Ouvrir ou fermer le menu |
| O | Afficher ou masquer les marqueurs |
| C | Marquer le point survolé comme collecté |
| G | Se téléporter au point survolé |
| R3 + ↓ (manette) | En jeu, ouvrir ou fermer le menu à la manette (`pad_menu_combo`) |
| Tab | En chinois seulement : changer de source (MapGenie, Gamersky, les deux) ; toutes ces touches se changent dans le menu, onglet Réglages |
| [ / ] | Ajuster le délai de synchronisation (±5 ms) ; coupe le délai automatique (`auto_sync` dans le `.ini`) |

## Outils de recherche

Désactivés par défaut, à activer dans `LeonidaNativeMap.ini` le temps d'une session :

| Clé | Effet |
|---|---|
| `minimap_blip_catalog=1` | pose une fois les noms de `data/minimap_catalog.txt` autour du joueur, pendant cinq minutes, pour savoir quelles icônes existent |
| `cursor_probe=1` | dessine sur la grande carte le centre de la carte (cyan) et le point visé (magenta), qui est sous le sélecteur de la manette |
| `cursor_probe=2` | en plus, relève dans `cursor_probe.txt` ce qui change dans les objets de la carte |
| `stat_probe=1` | lit une fois les statistiques du jeu listées dans `data/stat_probe.txt` (cascades, points de méditation, compteurs ; fichier produit par `scripts/make_stat_probe.py --save-garage <checkout>`) et écrit les réponses dans `stat_probe_results.txt`, avec un résumé par famille dans `ViceHook.log`. Relit ensuite toutes les cinq secondes les activités (lignes `act.` : courses, défis, drones, stands de tir, distributeurs, labos) et ajoute chaque changement à `stat_watch.txt`, avec la position et le trajet du joueur. Rien n'est coché |
| `cursor_probe=3` | **compilation locale seulement** : en plus, copie chaque seconde la mémoire du radar dans `minimap_probe\NNN.bin` (400 fichiers au plus, environ 44 Mo) et garde les repères du jeu à côté des icônes du mod, pour les aligner |
| `cursor_probe=4` | **compilation locale seulement** : idem dix fois par seconde (1200 fichiers au plus, environ 131 Mo, heures dans `times.txt`), et relève la rotation de la mini-carte à chaque lecture dans `minimap_probe\track.csv` (200 000 lignes au plus) |
| fichier `probe_names.txt` | interroge le jeu sur chaque nom ou code (`0x…`) et écrit ses réponses dans `probe_results.txt` |

## Communauté

Viens parler du mod sur le **[serveur Fluxer](https://fluxer.gg/3ryuSGXq)** : annonces, aide, bugs, idées, développement et traductions. Les bugs peuvent toujours être signalés dans les [issues](https://github.com/dimouch-design/Leonida-Map-Tracker/issues).

## Contributeurs

- [Mathieux83](https://github.com/Mathieux83) (Star_Lore) : affichage plus rapide de la grande carte ([pull request 4](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/4), [pull request 6](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/6)), départ de la carte plus doux et zoom sans à-coups ([signalement 5](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/5)) et installation avec VISE ([signalement 2](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/2)).
- [Logard0](https://github.com/Logard0) : téléportation plus sûre, délai de synchronisation automatique, interface en russe et lecture de la caméra de la mini-carte (1.27), repris de [Leonida-Map-Tracker-3D](https://github.com/Logard0/Leonida-Map-Tracker-3D).
- [mario-ttide](https://github.com/mario-ttide) : la version PengVIn, le mod en mod Linux natif ([pull request 13](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/13)).
- [corgan2222](https://github.com/corgan2222) : la traduction allemande, le thème Braise et les trois jeux d'icônes ([pull request 14](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/14)).
- [BJ-Hawk](https://github.com/BJ-Hawk) : les marqueurs dessinés par le jeu sur la carte en pause ([pull request 31](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/31)), aussi sous VODKA Native ([pull request 44](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/44)) et avec leur nom dans la langue du menu ([pull request 43](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/43)), la correction des repères en double de la mini-carte et la lecture directe des manettes PlayStation désactivable ([pull request 25](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/25)).
- [psih13](https://github.com/psih13) : les fiches des marqueurs en russe ([pull request 33](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/33)).
- [MrHuangJser](https://github.com/MrHuangJser) : les fiches des marqueurs et les quartiers en chinois simplifié ([pull request 35](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/35)), le survol plus fiable des marqueurs sur la carte en pause ([pull request 36](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/36)), la lecture de bien plus d'activités terminées dans la sauvegarde ([pull request 37](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/37)) et les positions et altitudes exactes des marqueurs ([pull request 38](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/38)).
- [hasanmdaraty](https://github.com/hasanmdaraty) : le mod en arabe ([pull request 39](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/39)).

## Non versionné

- Binaires compilés (`*.asi`, `*.exe`, `*.obj`) et outils de traduction (`build-fr/translation-tools`).
- Réglages et progression personnels (`*.ini`, `progress.json`).
