# Journal des versions

Le numéro apparaît dans `mods\ViceHook.log` à la ligne `Initializing LeonidaNativeMap v…`. Jusqu'à la `1.0.0-fr.14`, il reprenait celui du projet d'origine suivi de `-fr.N` ; depuis, les versions sont numérotées `1.1`, `1.2`, `1.3`…

## 1.58 — 2 janvier 2027

- **95 nouvelles photos dans les fiches** : 131 marqueurs montrent maintenant l'endroit en image (36 avant). Cartes à collectionner, flamants, météorites, montres, sculptures, objets de la Géographie des déchets… Votre propre photo passe toujours avant.
- **PengVIn (Linux) : les marqueurs ne clignotent plus sur la carte en pause** quand vous cochez ou décochez vite des catégories. Par [SansSugar](https://github.com/SansSugar) (pull request 55).
- **Fichiers modifiés à la main ou abîmés** : deux actions sur la même touche dans le `.ini` ne se déclenchent plus ensemble (une seule garde la touche, le journal dit laquelle) ; une position impossible ou un fichier de données abîmé ne peuvent plus arrêter le mod. Rien ne change pour les autres.
- **Avec ViceHook seul, des repères du jeu plus parlants** : cadenas pour les autres coffres-forts et les portes à code, billets pour les coffres jaunes, camionnette pour les SCOOP, point blanc pour les rencontres de rue, avion pour les héliports. Ces catégories avaient toutes le même point. Avec VISE, rien ne change. Merci à hbrar0066 (issue 42).
- **Douze coffres-forts en double n'ont plus qu'un marqueur** : les deux étaient à 3 m l'un de l'autre, pour un seul coffre qui peut être à l'un ou à l'autre endroit. Vos coches sont gardées. Merci à hbrar0066 (issue 42).

## 1.57 — 2 janvier 2027

- **Les trésors des épaves se cochent un par un** quand vous les ramassez, comme les montres ou les météorites : le mod coche le trésor le plus proche de vous. Avant, ceux de Kenton ne disparaissaient de la carte qu'une fois les 30 trouvés. Une épave est cochée avec son dernier trésor ; trois épaves de 6 trésors, que le jeu ne permet pas de distinguer, le sont ensemble. Les trésors ramassés avant cette version restent à cocher à la main tant que leur épave n'est pas finie. Merci à phlosber (issue 53).
- **Clics du menu qui touchaient encore la carte derrière, avec un mod de contrôles clavier et souris** : ce genre de mod peut écouter toutes les fenêtres du jeu qui passent devant, donc aussi le menu. Les clics retenus par le mod lui étaient redonnés sans le vouloir ; ils vont maintenant directement au menu. Pas encore vérifié avec ce mod de contrôles. Merci à hbrar0066 pour ses journaux (issue 42).

## 1.56 — 2 janvier 2027

- **Les 54 succès du jeu, dans la page Succès** : ce qui est en cours avec sa barre, ce qui reste à faire, et ce qui est gagné. Chacun dit ce qu'il demande, dans les 10 langues du mod ; les noms restent en anglais. Aucun autre mod n'est nécessaire.
- **Ce que vous avez déjà gagné est retrouvé tout seul** : le jeu redonne l'avancement de ses succès à chaque chargement de partie, en moins d'une minute. Il ne dit pas quand ils ont été gagnés : ceux d'avant cette version ont une coche, les suivants ont leur date.
- **« SUCCÈS GAGNÉ » en grand dans le jeu**, avec le nom du succès et un son, quelques secondes après l'avoir gagné. Le message est dessiné par le jeu lui-même, avec VISE ; sans VISE, vous entendez le son et le message attend l'ouverture de la carte ou du menu. En russe, polonais, chinois et arabe, le titre est en anglais, car la police du jeu n'a pas forcément ces lettres. Il se coupe dans Réglages > Les plus utiles.
- **« ➜ » mène au lieu le plus proche** pour les succès liés à la carte : cascades, stands de tir, courses, drones, méditation, WAiNK, cartes, gangs, grandes banques…
- **Cinq succès secrets restent cachés** jusqu'à ce que vous cliquiez dessus.
- **Sur l'accueil, les deux succès les plus proches de la fin.**
- **Avec un autre mod de succès** (Meritline, par exemple), les deux fonctionnent ensemble et le mod n'annonce rien, pour ne pas le dire deux fois.
- **Pour lire les succès, le mod se branche sur les messages que le jeu envoie**, sans rien y changer, et seulement sur la version du jeu qu'il connaît. Il ne garde que le numéro de chaque succès, son pourcentage et le jour où il est gagné, dans `stats.json`, sur votre PC. Il ne modifie aucun succès.
- **Sous PengVIn (Linux)**, les succès du jeu ne peuvent pas encore être lus : la page le dit, et les badges fonctionnent comme avant.
- L'endroit où le jeu donne ses succès a été compris grâce à [SumoNoir Achievements](https://github.com/Sumo1433/SumoNoir-Achievements), de SumoNoir (MIT). Merci !

## 1.55 — 1er janvier 2027

- **Un nouveau menu, centré sur votre partie.** Il s'ouvre sur un accueil : l'avancement du jeu, votre session, ce qui est bientôt fini avec un bouton « Y aller », vos objets des sept derniers jours et votre dernier badge. Six pages avec leur icône : Accueil, Carte, Progrès, Stats, Succès, Réglages.
- **Les filtres en familles** : douze grandes tuiles avec leur avancement, à montrer ou cacher d'un clic ; « › » ouvre leurs catégories une par une. La recherche est sur la même page et propose aussi les catégories. Vos filtres et vos préréglages sont gardés tels quels.
- **Une page Stats**, pour toute la partie ou pour la session en cours : 50 chiffres que le jeu tient lui-même, comme le plus long wheelie, les balles tirées, les distances, l'argent ou les étoiles semées. Le mod ne fait que les lire.
- **Cent étoiles à gagner** : 33 badges de trois étoiles et un badge caché. Ce que vous avez déjà fait compte dès le premier lancement. Les objets ramassés par jour et leur record partent de cette version. Tout est dans `stats.json`, à côté de `progress.json`. Les messages se coupent dans Réglages > Les plus utiles.
- **Objectifs et quartiers en tuiles** : chaque objectif a son icône, sa barre et un bouton « ➜ » pour y aller. Ce qui est le plus près de la fin vient en premier, ce qui est fini en dernier. « À cocher » signale ce que le jeu compte et qui manque sur la carte.
- **Ce qui est tout près** : l'accueil montre les deux étoiles les plus proches et ce qu'il reste à faire (« encore 5 m »).
- **Vos records battus** : un message à l'ouverture de la carte, et le record marqué « nouveau » jusqu'à la fermeture du jeu.
- **Des pages plus vivantes** : les barres, l'anneau et les étoiles s'animent à l'ouverture, sauf si les animations de Windows sont coupées.
- **« À faire » sur la fiche** : une ligne dit ce que le marqueur attend de vous, à ramasser, à scanner, cascade, course, braquage… « Sous le pont » précise par exemple qu'il faut passer dessous en avion ou en hélicoptère. Rien quand le nom suffit (distributeurs, arrêts de bus). Les icônes et leurs couleurs ne changent pas. Idée de phlosber (issue 52).
- **Le menu à la manette, en jeu, au même style** : mêmes boutons et mêmes lignes, avec en plus l'objet visé et ce qu'il demande de faire, votre session et l'étoile la plus proche.
- **Les réglages les plus utiles en premier** ; les autres n'ont pas changé, dans leurs sections.

## 1.54 — 1er janvier 2027

- **Les 11 véhicules rares se cochent tout seuls** quand vous montez dedans, à l'endroit de leur marqueur (Seashark Hydroblast, Hauners Ridgway, Buckingham Volatus…). Le mod vérifie que c'est le bon modèle : votre voiture garée à côté ne coche rien. Ceux pris avant cette version restent à cocher à la main.
- **Clics du menu qui touchaient encore le jeu derrière, avec un mod de contrôles clavier et souris** : ce genre de mod peut lire la souris en direct, par une voie que le mod ne retenait pas. Tant que le menu est ouvert, les clics et la molette y sont maintenant retenus aussi. Pas encore vérifié chez quelqu'un qui avait le défaut. Merci à hbrar0066 pour son journal (issue 42).
- **Un journal plus court** : le délai de synchronisation et le pointeur suivi sur la carte n'y sont plus répétés à chaque ouverture de la carte.
- **Échap ferme le menu du mod sans quitter la carte du jeu** : la même pression fermait les deux.
- **La touche `U` efface l'itinéraire plus facilement** : sur la carte, il suffit de viser le point rose ou un repère posé au même endroit (le distributeur d'un commerce, par exemple). Avant, `U` pouvait lancer un nouvel itinéraire au lieu d'effacer l'ancien. Le message précise qu'il disparaît en fermant la carte.
- **La téléportation évite aussi les toits là où la hauteur exacte n'est pas connue** (véhicules rares, trésors, vêtements…) : elle vise la hauteur du sol à cet endroit.
- **Les lieux de braquage fermés se voient sur la carte** : un petit sens interdit sur le marqueur et « Fermé actuellement » sur sa fiche, tant que le jeu garde le lieu fermé (après un braquage, la nuit…). Après un braquage fait devant le mod, la fiche donne aussi une heure de réouverture, à l'heure du jeu : c'est une estimation, d'après un seul commerce chronométré (un peu plus de 12 heures). Si vous masquez les points trouvés, un lieu déjà braqué reste masqué.
- **Votre destination reste visible au bord de la mini-carte** quand vous la placez sur un marqueur du mod dessiné par le jeu, même loin et même déjà trouvé. Par [SansSugar](https://github.com/SansSugar) (pull request 51).
- **PengVIn (Linux) : marqueurs dessinés par le jeu sur la carte en pause**, comme sous Windows. Menu du mod ouvert, la carte se déplace et se zoome toujours au clavier et à la molette ; les messages en chinois s'affichent ; `T` remplace `C` pour marquer un point trouvé, `C` y change déjà la vue de la carte. Par SansSugar (pull request 51).

## 1.53 — 1er janvier 2027

- **Une touche pour masquer ou afficher les points trouvés**, directement sur la carte. Aucune au départ : choisissez-la dans Réglages > Touches (`hide_found_key` dans le `.ini`). Demandé par DecRORO (issue 50).
- **Clics du menu qui touchaient encore le jeu derrière, avec ViceHook seul** : le mod ne gardait que le premier. Il remet maintenant son interception en place après chaque clic. Pas vérifié chez quelqu'un qui avait le défaut : s'il continue, `ViceHook.log` dit maintenant ce qui s'est passé (lignes « Menu: »). Signalé par hbrar0066 (issue 42).
- **Les coffres jaunes se cochent tout seuls**, boîtes de téléphone comprises : celui que vous ouvrez, et ceux déjà ouverts avant cette version que le jeu garde en mémoire. Le jeu oublie les plus anciens : ceux-là restent à cocher à la main, comme deux marqueurs dont le coffre reste à trouver (South Vice Dale County et Southwind). Idée de phlosber (issue 11) ; la liste du jeu a été repérée grâce à [Local-Interactive](https://github.com/Kindeeer/Local-Interactive), de Kindeeer.
- **Tous les coffres jaunes du jeu** : 1 411, boîtes de téléphone comprises, au lieu de 106. La catégorie « Coffre jaune » passe dans un nouveau groupe, « Butin », et elle est éteinte au départ pour ne pas couvrir la carte : si vous l'affichiez, rallumez-la une fois dans les filtres (et dans vos préréglages). Vos coches sont gardées, et les coffres se cochent tout seuls même quand la catégorie est éteinte. Positions d'après les données de [GTAVIMap](https://jeanropke.github.io/GTAVIMap/), de jeanropke.
- **Les conteneurs et les caisses SCOOP** : 133 conteneurs et 277 caisses, dans le groupe « Butin », éteints au départ. Ceux que vous ouvrez se cochent tout seuls, même avant cette version tant que le jeu s'en souvient. Positions d'après les données de GTAVIMap, de jeanropke.
- **321 autres coffres-forts**, dans le groupe « Butin ». Les 22 dont le code est connu et toujours le même ont leur catégorie, « Coffre-fort à code », et le code est sur la fiche. À cocher à la main, sauf exception.
- **Nouveau groupe « Autres lieux »** : 519 rencontres de rue de 70 sortes (elles n'apparaissent pas à chaque passage), 41 héliports, 11 portes à code avec leur code, les 9 effigies de Kirk, les 6 messages en bouteille, et des bornes d'arcade, tables de billard, magazines et livres qui manquaient. À cocher à la main.
- **« Butin » et « Autres lieux » sont éteints au départ et ne comptent pas dans les 100 %.** Positions, codes et noms des rencontres d'après les données de GTAVIMap, de jeanropke.
- **La téléportation vise la hauteur du lieu** au lieu du toit du bâtiment, quand elle est connue (plus de 9 lieux sur 10). Sous l'eau, elle arrive toujours à la surface ; en véhicule, toujours au sol.
- **Des coffres jaunes au bon endroit** : sept marqueurs sont déplacés sur leur coffre, de 4 à 54 m. Six autres sont retirés, ce n'étaient pas des coffres mais des cartes à collectionner déjà sur la carte.

## 1.52 — 31 décembre 2026

- **Marqueurs dessinés par le jeu sous VODKA Native** (VISE) : le choix « Jeu » du réglage « Marqueurs en pause » y manquait, la carte restait en calque. Par [BJ-Hawk](https://github.com/BJ-Hawk) (pull request 44).
- **En mode Jeu, le nom des marqueurs suit la langue du menu** dès qu'on la change, même carte en pause ; il restait dans l'ancienne langue jusqu'au redémarrage du jeu. Par BJ-Hawk (pull request 43).
- **En mode Jeu, les icônes de la carte en pause ne se décalent plus sur les collines** : elles étaient toutes posées à la hauteur du centre de la carte, et montaient ou descendaient ensemble quand on la déplaçait. Chacune est maintenant à la hauteur de son terrain, comme en mode Calque.
- **Un véhicule remarquable qui a deux emplacements se coche aux deux.** Le jeu ne compte le véhicule qu'une fois : scanné au second endroit, il restait « à collecter ». Sept véhicules sont concernés ; ceux déjà cochés à un endroit le sont à l'autre au premier lancement.
- **Un clic dans le menu du mod ne touche plus le jeu derrière** : il pouvait aussi poser une destination sur la carte. La molette non plus. Merci à hbrar0066 (issue 42).
- **Un itinéraire du mod ne reste plus affiché sans bouton pour l'enlever.** Demandé depuis la carte alors qu'une autre destination existait, il était oublié par le mod si la carte restait ouverte plus de deux secondes ; pareil quand son objet était trouvé avec `route_next=0`. L'enlever ne touche plus jamais votre propre destination. Merci à [magdulos85](https://github.com/magdulos85) (issue 46).
- **Le panneau « À collecter à proximité » ne cache plus l'argent, et se déplace.** Il est maintenant sous l'argent ; en jeu, menu ouvert, faites-le glisser à la souris. Sa place est gardée. Demandé par [SeanKR-IRE](https://github.com/SeanKR-IRE) (issue 48).

## 1.51 — 30 décembre 2026

- **Avec ViceHook seul, des icônes ne disparaissent plus de la carte en pause quand on s'en approche** (mini-carte sur « Repères du jeu ») : coffres jaunes, magazines, sports, commerces… Le jeu n'y dessine rien de visible sur la carte ; l'icône du mod reste maintenant affichée. Avec VISE, rien ne change. Merci à [hbrar0066](https://github.com/hbrar0066) (issue 42).
- **Le menu du mod ne se rouvre plus tout seul en quittant le menu pause**, quel que soit l'onglet (VISE). Par [BJ-Hawk](https://github.com/BJ-Hawk) (pull request 40).
- **En arabe, le nom anglais est écrit à côté du nom arabe** pour les lieux, les personnes et les marques ; sur la fiche, il est en dessous. Les 29 quartiers sont traduits. Par [hasanmdaraty](https://github.com/hasanmdaraty) (pull request 41).

## 1.50 — 29 décembre 2026

- **Des photos dans les fiches** : 36 marqueurs montrent maintenant l'endroit en image, surtout des cartes à collectionner et des lieux à scanner. Prises en jeu avec les relevés du mod, d'autres suivront. Votre propre photo passe toujours avant. Avec le cercle de recherche, la photo reste cachée tant que vous n'avez pas demandé l'endroit exact. Pas affichées sous PengVIn.
- **Proposez vos photos** : le bouton « Partager », sur vos propres photos, en prépare une copie dans `LeonidaMap\photos-to-share`. Rien n'est envoyé tout seul : [PHOTOS.md](PHOTOS.md) explique comment la proposer.
- **Le mod en arabe** : menu, menu de la manette et fiches des 5 007 marqueurs, écrits de droite à gauche. Les noms des quartiers restent en anglais, comme les noms dans la bulle du jeu, dont la police n'a pas l'arabe. Pas proposé sous PengVIn. Par [hasanmdaraty](https://github.com/hasanmdaraty) (pull request 39).
- **Thème Stickers : la zone où l'on écrit une note est de nouveau lisible.** Le texte y était foncé sur fond foncé.

## 1.49 — 29 décembre 2026

- **Marqueurs dessinés par le jeu sur la carte en pause** (VISE 1.0 ou plus récent). Nouveau réglage « Marqueurs en pause » : `Calque`, comme avant et par défaut, ou `Jeu`. En mode Jeu, c'est le jeu qui dessine les icônes du mod et qui montre leur nom au survol ; après le changement, reprenez la partie quelques secondes. Le jeu n'accepte qu'environ 2 000 marqueurs à la fois : « Marqueurs au-delà de la limite du jeu » dessine les autres en calque ou les masque. Le mode Jeu occupe 1 824 des 2 048 images de VISE jusqu'à la fermeture du jeu : si d'autres mods en utilisent beaucoup, des marqueurs peuvent manquer. Par [BJ-Hawk](https://github.com/BJ-Hawk) (pull request 31).
- **Les marqueurs ne passent plus par-dessus les menus de la carte** (VISE 1.0 ou plus récent) : colonne des catégories, liste des missions, fiche et actions du jeu. Par BJ-Hawk (pull request 31).
- **Le menu des réglages ne se rouvre plus tout seul** quand on ferme la carte. Par BJ-Hawk (pull request 31).
- **Fiches en russe** : les titres et descriptions des 5 007 marqueurs sont traduits, avec l'aide d'une IA. Merci à psih13 (pull request 33).
- **Chinois simplifié complet** : les titres et descriptions des 5 007 marqueurs MapGenie et les 29 quartiers sont traduits, et les textes du menu sont revus. Par [MrHuangJser](https://github.com/MrHuangJser) (pull request 35).
- **Survol des marqueurs plus fiable sur la carte en pause**, à la souris et à la manette : zones de survol plus larges sur les repères du jeu, et la fiche suit mieux la souris quand on fait glisser la carte. Par MrHuangJser (pull request 36).
- **Bien plus de choses cochées d'après la sauvegarde**, même faites avant l'installation du mod : les 20 labos, les véhicules de Moses et de Randy, des missions secondaires, des rencontres de rue, les abonnements des salles de sport, le mini-golf, les adversaires au billard, des bornes d'arcade, les épaves de Wyman, des montres et des livres. Les objets de Lucia et de Jason sont lus tous les deux. Par MrHuangJser (pull request 37).
- **En chinois, les marqueurs de Gamersky et de MapGenie qui désignent le même objet se cochent ensemble.** Par MrHuangJser (pull request 37).
- **Marqueurs bien plus précis** : environ 4 350 marqueurs sur 5 007 ont maintenant la position et l'altitude lues dans les fichiers du jeu. Quelques-uns étaient à plus de 100 m de leur vraie place. Par MrHuangJser (pull request 38).
- **Marqueurs à leur vraie hauteur** sur la carte en pause inclinée et sur la mini-carte : toits, ponts et collines ; ceux qui sont sous l'eau ou sous terre sont dessinés à la surface. En mode Jeu, les marqueurs de la carte en pause restent à plat : ils peuvent paraître un peu décalés sur les collines. Par MrHuangJser (pull request 38).

## 1.48 — 28 décembre 2026

- **Le numéro de version se lit dans le menu** : en haut de l'onglet Réglages, à droite. Il n'était écrit que dans le journal du jeu.
- **Quartiers sur la carte : les noms et pourcentages ne s'affichaient pas, même carte dézoomée.** Le seuil dépendait de la taille de l'écran et pouvait être hors d'atteinte. Ils apparaissent maintenant dès que la carte montre au moins 4 km de haut, sur tous les écrans.

## 1.47 — 27 décembre 2026

- **MapGenie a maintenant ce que seul Gamersky avait** : 645 marqueurs de plus, décochés par défaut. Nouveaux groupes « Événements et secrets » (204 événements aléatoires, 83 easter eggs…), « Missions » et « Suppléments » (lieux réels, notes de joueurs, trouvailles non vérifiées) ; zones de chasse et animaux uniques dans « Activités ».
- **Une seule carte, plus de source à choisir** : les boutons « Gamersky / MapGenie / Fusionnées » et la touche `Tab` disparaissent du menu, sauf en chinois. `Tab` peut servir à une autre action. En chinois, rien ne change.
- **Ce que vous avez fait avec Gamersky passe chez MapGenie**, au premier lancement et dans toutes les langues sauf le chinois : objets trouvés, notes, places, photos, filtres et préréglages. Les fichiers d'avant sont copiés dans `backups\before-1.47-<date>`. Rien n'est effacé : ce qui n'a pas d'équivalent est gardé tel quel. Si vous n'utilisiez que MapGenie, vos filtres ne changent pas.
- **Guides sous les fiches MapGenie** : banques, bijouteries, prêteurs, laboratoires, opérations des gangs, garages… 195 fiches montrent aussi la marche à suivre de Gamersky, en français et en anglais.
- **Fiches lisibles en entier** : la fiche d'un marqueur grandit avec son texte, puis s'élargit. Au survol, la fin des longs guides était coupée, sans moyen de la lire. Si elle recouvre le marqueur visé, elle passe de l'autre côté de l'écran.
- **Textes de Gamersky** : des remarques déplacées sur le physique ou la couleur de peau, venues du site d'origine, sont retirées des fiches en français et en anglais.

## 1.46 — 27 décembre 2026

- **Source Gamersky : les fiches des marqueurs ne sont plus en chinois.** 3 856 des 4 652 marqueurs décrivent un objet que MapGenie a aussi : ils montrent maintenant sa fiche, dans la langue du mod. Les textes propres à Gamersky (événements aléatoires, easter eggs, guides de braquage, opérations des gangs, lieux réels…) sont traduits en anglais et en français ; les autres langues montrent la fiche MapGenie, sinon l'anglais. En chinois, rien ne change.
- **Recherche rapide avec Gamersky** : les boutons (cartes, flamants, armes, planques, véhicules) étaient en chinois en anglais, en allemand et en russe, et écrivaient du chinois dans le champ de recherche dans toutes les langues. La recherche regarde aussi le nom des groupes, comme « Cartes à collectionner ».
- **Fiches en anglais et en allemand : plus de `**` ni de `||` autour des mots.** Ces marques de mise en forme de MapGenie s'affichaient telles quelles.

## 1.45 — 27 décembre 2026

- **Source Gamersky : les groupes et catégories ne sont plus en chinois** (#32). Les 11 groupes et 109 catégories sont traduits en anglais, français, espagnol, italien, polonais, portugais du Brésil et russe, avec les mêmes noms que pour MapGenie quand ils existent ; l'allemand les avait déjà. Les titres et descriptions des marqueurs Gamersky restent en chinois.

## 1.44 — 26 décembre 2026

- **PengVIn : les icônes du mod s'affichent vraiment sur les repères du jeu, avec VISE** (#28). Le mod joignait VISE, mais ne savait pas lire ses propres images d'icônes sous PengVIn. Essayé en jeu par [ixanza](https://github.com/ixanza). Rien ne change sous Windows.
- **Icônes masquées (touche `O`) : le mod ne travaille plus pour rien sur la carte** (#30). Sa fenêtre était redessinée à chaque mouvement de la carte, jusqu'à la fréquence de l'écran, alors qu'il n'y avait plus d'icônes. Elle ne l'est plus ; si le bandeau de la carte est désactivé aussi, elle est cachée.

## 1.43 — 25 décembre 2026

- **Relevés : une photo et la position de chaque objet ramassé.** Nouveau réglage, **désactivé par défaut**, à côté de la synchronisation avec le jeu. Activé, le mod prend une petite photo par seconde quand vous êtes à pied à moins de 40 m d'un marqueur non trouvé, et garde les dernières au moment du ramassage, avec votre position. Une touche « Photo », à choisir dans les réglages, en prend une à la demande. Tout reste sur votre PC, dans `LeonidaMap\releves` ; rien n'est envoyé. 1 Go de photos au plus. Les photos montrent la seule fenêtre du jeu (Windows 11) ; sous Windows 10 et PengVIn, seules les positions sont notées.
- **Fiches : la photo, la vraie place et votre note.** La fiche montre les photos de vos relevés ; menu ouvert, on passe de l'une à l'autre, on choisit la principale ou on en supprime une. Une carte à collectionner ou un doublon d'or ramassé à plus de 3 m de son marqueur précise ce marqueur ; pour le reste, un bouton « Marqueur ici » le propose, et « Position d'origine » annule. « Modifier la note » réécrit le texte de la fiche. Tout est dans `LeonidaMap\releves\fiches.json` ; les données de la carte ne sont pas modifiées.
- **Téléportation à la bonne hauteur** vers un marqueur précisé : sur le toit où se trouve l'objet, et non dans la rue.
- **Changer de thème en pleine partie : les repères gardaient les icônes du jeu** (avec VISE). Chaque thème prenait de nouvelles places d'icônes chez VISE, 40 au plus par session ; une fois toutes prises, les repères montraient les émojis du jeu (étoile, cœur, appareil photo) jusqu'au redémarrage. Le mod réutilise maintenant ses places : les repères suivent le thème choisi, et une longue partie ne les épuise plus.
- **Objets trouvés avant le mod : 338 de plus se cochent tout seuls au chargement.** Lieux WAiNK et découvertes sous-marines (140 sur 141), art urbain AHOL (103 sur 112), les 54 paniers de basket qui manquaient, les 13 styles de Jason, 13 styles de Lucia sur 15, 13 tatouages de magazine sur 17 et 2 montres. Le mod sait maintenant où le jeu place chacun d'eux : il coche le bon marqueur, au lieu du plus proche de vous. Les autres montres, les météorites, les magazines et les livres trouvés avant le mod restent à cocher à la main.

## 1.42 — 25 décembre 2026

- **Styles de magazine de Jason : six ne se cochaient pas.** Six des treize coiffures et barbes de Jason, dont « Facial Hairstyle - Lumberjack », étaient rangées par erreur avec les livres et les vêtements : le mod voyait le ramassage mais ne trouvait pas le marqueur. Même correction pour neuf identifiants de météorites. Un objet ramassé avant cette version reste à cocher à la main.
- **PengVIn : installation par le lanceur réparée.** Sur les PC où Rust n'a pas de version par défaut, le lanceur n'arrivait pas à compiler le mod (« rustup could not choose a version of cargo to run »). Le mod indique maintenant la version à utiliser, celle de PengVIn. Rien ne change sous Windows. Par [gw1337x](https://github.com/gw1337x) (#29).
- **PengVIn : les icônes du mod sur les repères du jeu, avec VISE** (#28). Le mod joint maintenant le VISE proposé par le lanceur de PengVIn : comme sous Windows, les repères du jeu prennent alors les icônes du mod, sur la mini-carte et sur la grande carte. VISE reste facultatif, et peut démarrer après le mod. Le guide et le mode « Icônes du mod » conseillent donc de nouveau VISE sous PengVIn. Pas encore essayé en jeu. Rien ne change sous Windows.

## 1.41 — 25 décembre 2026

- **Recaler sur la sauvegarde chargée** (#26). Nouveau bouton dans les réglages, à côté de la synchronisation : le mod relit ce que le jeu sait de la sauvegarde chargée et décoche ce qu'elle n'a pas trouvé. Utile quand on recommence une partie ou qu'on charge une sauvegarde plus ancienne. Les kits d'armes et ce que le jeu ne donne que par un nombre (véhicules remarquables, distributeurs) ne sont jamais décochés. L'état d'avant reste dans « Restaurer ma progression ».
- **Véhicules remarquables : deux ou trois scannés coup sur coup.** Le compteur du jeu peut monter de deux ou trois d'un seul coup ; le mod prenait ce saut pour un changement de sauvegarde et ne cochait rien. Il coche maintenant autant de véhicules remarquables non trouvés qu'il en manque, les plus proches de vous et de votre trajet de la dernière minute. Au-delà de trois d'un coup, il ne coche toujours rien. Le journal dit aussi ce qu'il a compris (`2 more`, ou `taken for another save`).
- **PengVIn : le guide ne conseille plus VISE** (#28). Sous PengVIn, le mod ne peut pas joindre VISE : les repères du jeu y gardent les icônes du jeu. La page « Mini-carte » du guide et le message du mode « Icônes du mod » n'y parlent donc plus de VISE. Rien ne change sous Windows.

## 1.40 — 24 décembre 2026

- **Repères de la mini-carte en double ou qui restaient** (avec VISE). Le jeu pouvait répondre qu'un repère du mod n'existait plus alors qu'il était toujours là : le mod l'oubliait, en posait un second, et l'ancien restait. Le mod reconnaît maintenant ses repères à leur position et réessaie de les retirer plus tard. Par [BJ-Hawk](https://github.com/BJ-Hawk) (#25).
- **Manettes PlayStation : lecture directe désactivable.** `playstation_hid=0` dans le `.ini` coupe la lecture directe des manettes PlayStation sur la carte, qui pouvait bloquer la carte avec une manette virtuelle. Les manettes passent alors par ViceHook et XInput. Par BJ-Hawk (#25).
- **Alt+Tab : les touches du mod ne ramènent plus le jeu devant.** Quand une autre fenêtre est au premier plan, les touches du mod (`N`, `O`…) sont ignorées, et un menu resté ouvert se ferme sans reprendre la main au programme où vous êtes. Correctif d'[ENZIAGA](https://github.com/ENZIAGA) (#27).
- **Icônes disparues après le menu ou un Alt+Tab** (#24). Le mod dessine ses icônes dans une fenêtre posée devant le jeu ; si le jeu se replaçait lui-même devant en reprenant la main, les icônes restaient cachées jusqu'au redémarrage. Le mod vérifie maintenant quatre fois par seconde qu'il est toujours devant, et s'y remet sinon (une ligne `Overlay: was behind the game's window` dans le journal le signale). Cause supposée, pas encore confirmée par la personne qui l'a signalé.

## 1.39 — 23 décembre 2026

- **Manette sur la carte : la fiche ne s'ouvrait plus.** Quand le curseur de Windows est caché, le mod suivait le curseur du jeu, resté là où la souris l'avait laissé, au lieu du sélecteur de la manette. Il suit maintenant le sélecteur dès que la carte glisse sans qu'un curseur bouge, et la souris dès qu'elle bouge.
- **Repères du jeu et icônes du mod en double.** Sur sa carte en 3D, le jeu dessine ses repères à la hauteur des bâtiments, au-dessus de l'icône du mod pour le même objet : deux icônes, et le sélecteur de la manette s'accrochait à celle qui n'ouvrait pas la fiche. L'icône du mod est maintenant cachée là où le jeu a son repère (réglage « Repères du jeu » de la mini-carte), et la fiche s'ouvre sur ce repère, à la manette comme à la souris.
- **Itinéraire et tournée : un tracé à part, à côté de votre destination** (avec VISE 0.9.8 ou plus récent). Le mod posait la destination du jeu sur l'objet visé : la vôtre était remplacée, et en poser une autre arrêtait l'itinéraire. Il dessine maintenant son propre tracé, comme celui d'une mission, avec son repère à l'arrivée ; votre destination reste la vôtre et les deux tracés s'affichent côte à côte. Sans VISE 0.9.8, ou si le jeu refuse, rien ne change. Dans le `.ini` : `route_slot` choisit l'emplacement GPS du jeu (2 par défaut ; 1 est celui des missions, le seul où le jeu écrit la distance sous le repère ; 0 reprend la destination du joueur comme avant).
- **Le nom de l'objet dans la fiche du jeu.** Quand le sélecteur de la carte est sur un repère du mod, la petite fiche du jeu affichait « Pick-up ». Elle affiche maintenant le nom de l'objet. `blip_names=0` dans le `.ini` remet le texte du jeu. Méthode trouvée par [MP Framework](https://github.com/MP-Framework/Multiplayer-Framework), qui affiche ainsi le nom des joueurs.
- **Véhicules remarquables cochés au scan.** Le jeu ne dit pas quel véhicule de collection vous avez scanné, seulement combien : quand ce nombre monte de un, le mod coche le véhicule remarquable non trouvé le plus proche de vous (237 véhicules, 25 collections). Ceux scannés avant cette version restent à cocher à la main ; leur nombre est écrit dans le journal au chargement. Méthode du compteur reprise de [Save Garage](https://github.com/NotHGM/save-garage) (NotHGM).

## 1.38 — 23 décembre 2026

- **Restaurer sa progression depuis le menu** : dans les réglages, section « Synchronisation avec le jeu », la ligne « Restaurer ma progression » liste les copies faites chaque jour de jeu (les cinq dernières), avec le nombre de marqueurs trouvés et l'écart avec maintenant. Deux clics sur une copie la remettent en place aussitôt, sans relancer le jeu ; elle remplace tout. La progression d'avant est mise de côté et apparaît dans la liste (les trois dernières), pour pouvoir revenir en arrière. Ce que le jeu dit trouvé est recoché au lancement suivant, si la synchronisation est activée.
- **ReShade** ([signalement 21](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/21)) : avec ReShade, le menu du mod se refermait après une ou deux secondes et aucune icône ne s'affichait. Le mod repère maintenant ReShade, quel que soit le nom de son fichier, et copie son image dans la fenêtre, comme sous Wine ; realwhoissky a confirmé que tout marche avec ReShade activé. `overlay_copy=0` dans le `.ini` le refuse, `overlay_copy=1` le force.

## 1.37 — 22 décembre 2026

- **Progression par quartier** : dans l'onglet 100 %, le bouton « Par quartier » range ce qui est sur la carte en 29 quartiers, avec le pourcentage et ce qu'il reste, les plus avancés d'abord. Un clic ne montre que ce qui manque dans ce quartier (vos filtres reviennent au second clic) et propose une tournée limitée à lui ; mini-carte, itinéraire et suivi de collecte s'y limitent aussi. Sur la grande carte vue de loin, chaque quartier porte son nom et son pourcentage (réglage « Quartiers sur la carte », `show_districts`). À la manette, une ligne « Quartier » dans le menu en jeu. Un objectif que le jeu dit fini ne laisse plus rien à faire. Avec les marqueurs MapGenie seulement. MapGenie ne donne que le centre de ses lieux, pas leurs limites : un objet proche d'une frontière peut être rangé chez le voisin ; `data/districts.txt` permet de le corriger.
- **Mini-carte : moins d'images par seconde perdues avec « Icônes du mod »** ([signalement 10](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/10)) : en conduite, la fenêtre du mod était redessinée environ 138 fois par seconde, bien plus que le jeu (31 images par seconde), ce qui lui coûtait 11 % de ses images (mesuré en jeu en 3440 × 1440). Elle l'est maintenant 20 fois par seconde au plus ; un objet coché ou la mini-carte qui disparaît n'attendent pas, et la grande carte et les menus ne changent pas. Les repères du jeu sous VISE restent conseillés : aucune perte mesurée.
- **Touche `O`** : les objets affichés sur la carte ne se recachent plus quand on la ferme (sous VISE).

## 1.36 — 21 décembre 2026

- **La fiche à la manette, sur la carte de pause** (issue 19) : le sélecteur sur une icône, **maintenir Y/△** une demi-seconde marque l'objet trouvé (comme `C`), **maintenir X/□** téléporte (comme `G`). Un appui court reste au jeu. Sur une icône du mod seule, X pose aussi un repère du jeu (« Ajouter un repère ») : un appui court sur X le retire ; sur une icône du jeu, il ne fait rien d'autre. La fiche montre ces boutons quand la manette déplace le sélecteur, et se remplit pendant l'appui. Boutons réglables dans le `.ini` (`map_pad_collect`, `map_pad_teleport`, `none` pour couper). Manettes Xbox et PlayStation (DualShock 4, DualSense, lues directement par le mod : sur la carte de pause, le jeu ne laisse pas passer leur état autrement). Vérifié en jeu sous VISE 0.9.1 avec une vraie DualSense, et avec des manettes Xbox et DualShock 4 virtuelles.
- **Fiches des marqueurs en espagnol, portugais du Brésil, italien et polonais** : noms des groupes et des catégories, titres (numéros, couleurs des cartes) et descriptions des fiches, dans la langue du menu. Les noms faits main (catégories, rubriques comme « Ubicación », couleurs), les phrases par un traducteur automatique hors ligne (Argos / OPUS-MT, comme pour le français) : à relire, les corrections sont bienvenues. Les noms propres du jeu (équipes, BD, gangs, circuits) restent en anglais. `scripts/localize_markers.py` refait ces fichiers.

## 1.35 — 21 décembre 2026

- **Menus en espagnol, portugais du Brésil, italien et polonais** (`es`, `pt-BR`, `it`, `pl`) : toute l'interface (menu, réglages, fiche, guide, menu à la manette). Traduction automatique, à relire : les corrections sont bienvenues (pull request ou salon #traductions du serveur Fluxer). Les fiches des marqueurs restent en anglais dans ces langues. Au premier lancement, la langue de Windows est choisie si elle en fait partie.

## 1.34 — 20 décembre 2026

- **Menu à la manette, en jeu** (idée et méthode de [CompletionistVI](https://github.com/bigFloofster/completionistVI), réécrites) : R3 + croix bas ouvre un petit menu pendant que vous jouez (pas sur la carte de pause : le jeu y arrête les mods). Croix haut et bas pour choisir, gauche et droite pour régler, A/✕ pour valider, B/○ pour quitter. En haut, votre progression (trouvés, total, reste, avec une barre), l'objet le plus proche ou l'arrêt de la tournée, et combien il en reste à moins de 200 m. Lignes : itinéraire vers le plus proche (ou l'effacer), tournée, téléportation (au plus proche, ou à l'objet de l'itinéraire), catégorie (tous vos filtres, ou une catégorie où il reste quelque chose), longueur de la tournée (5 à 20), cercle de recherche, « Montrer l'endroit exact » (quand l'itinéraire vise un cercle), marquer comme trouvé (l'objet de l'itinéraire, sinon le plus proche à moins de 60 m), et une section **Affichage** : icônes sur la carte, mode de la mini-carte (dont « Rien »), objets trouvés affichés ou cachés. Tant que le menu est ouvert, les boutons qu'il utilise sont retirés au jeu (à pied : tir, visée, saut, roue des armes, téléphone… ; en voiture : toit, phares…). En voiture, la conduite reste au jeu. `pad_menu=0` dans le `.ini` le coupe, `pad_menu_combo` change le raccourci (`down`, `up`, `left`, `right`, `sticks` pour L3 + R3) ; aussi dans les réglages, section Touches. Seulement sur le build connu du jeu. Vérifié en jeu sous VISE 0.9.1.
- **Cercle de recherche (anti-spoiler)** (idée de CompletionistVI) : réglage « Cercle de recherche » (section Sur la carte, ou dans le menu à la manette) : endroit exact (par défaut), 25, 50, 100 ou 150 m. Un objet pas encore trouvé n'est plus montré que par un cercle qui le contient (l'objet n'est jamais au milieu), le même cercle d'une partie à l'autre : sur la carte, sur la mini-carte (avec la zone ronde du jeu sous les repères), pour l'itinéraire, la tournée (un arrêt est atteint dans le cercle), la téléportation et les distances. La fiche cache le texte du guide, qui dit souvent où chercher, et propose « Montrer l'endroit exact » pour cet objet (jusqu'à la fin de la session). Une fois trouvé, l'objet reprend sa place exacte. Vérifié en jeu sous VISE 0.9.1.

## 1.33 — 20 décembre 2026

- **Itinéraire** (idée reprise de [CompletionistVI](https://github.com/bigFloofster/completionistVI)) : la touche `U` (réglable) pose la destination du jeu, avec son trajet GPS. En jeu, sur l'objet non trouvé le plus proche dans vos filtres ; sur la carte, sur le marqueur survolé (le même marqueur une seconde fois efface l'itinéraire). Bouton « ➜ Itinéraire » dans la fiche, menu ouvert. Quand l'objet visé est trouvé, la destination passe au plus proche restant de sa catégorie (`route_next=0` dans le `.ini` pour ne pas le faire). Une destination posée par le joueur ailleurs met fin au suivi. Le jeu met les mods en pause pendant sa carte : depuis la carte, la destination se pose à sa fermeture. Vérifié en jeu sous VISE 0.9.1 (le plus proche, le marqueur survolé, le suivant après une trouvaille) ; pas encore sous ViceHook seul.
- **Tournée** (même idée et même méthode que CompletionistVI) : `Maj` + `U`, ou le bouton « ⟳ Tournée » de la fiche. En jeu, les objets non trouvés de vos filtres ; sur la carte, ceux de la catégorie du marqueur. Les 10 plus proches (`tour_length`, de 5 à 20), et à chaque arrêt le plus proche des arrêts restants depuis votre position (un ordre calculé une fois pour tout le trajet envoyait parfois plus loin : 195 m au lieu de 137, vu en jeu). La destination du jeu passe à l'arrêt suivant quand l'objet est trouvé, ou quand vous êtes passé à moins de 40 m puis repartis à plus de 90 m (beaucoup d'objets ne sont pas signalés par le jeu) ; « Tournée finie ! » au bout. Le même marqueur avec `U`, ou une destination posée par le joueur, arrête la tournée. Vérifié en jeu sous VISE 0.9.1 : le départ (« Tournée, arrêt 1 sur 10 ») et une vraie tournée de deux arrêts, la destination passant seule à l'arrêt suivant.

## 1.32 — 20 décembre 2026

- **VISE conseillé : les repères du jeu prennent les icônes du mod.** Quand le jeu tourne avec [VISE](https://github.com/letilav0/VISE) (qui fait tourner les mods ViceHook), le mode de mini-carte « Repères du jeu » pose ses repères avec les icônes du mod, celles du thème choisi, au lieu de celles du jeu : en couleurs, sur la mini-carte et sur la grande carte, dessinées par le jeu lui-même, donc sans décalage, et le sélecteur de la carte les prend comme les siennes. Le menu (« Repères du jeu (icônes du mod) ») et le guide le disent et le conseillent ; sans VISE, le guide conseille de l'installer. ViceHook seul reste pris en charge, avec les icônes du jeu, en attendant qu'il puisse faire de même ([issue 86 de ViceHook](https://github.com/0x000NULL/vicehook/issues/86)). Jusqu'à 40 familles différentes par partie ; `vise_icons=0` dans le `.ini` garde les icônes du jeu. Vérifié en jeu avec VISE 0.9.1 sous VODKA 0.8.1 (thème Stickers) ; installation sous VISE : dossier `plugins` au lieu de `mods`.
- **Version PengVIn installable depuis le lanceur de PengVIn** : dans **Mods > Browse > Sources**, coller le lien du dossier `native-overlay/leonida-map-tracker` (renommé depuis `native-overlay/pengvin`, pour que le lanceur installe le mod sous le nom `leonida-map-tracker` et non `pengvin`) ; le lanceur compile le mod (Rust et g++), l'installe, et le propose à nouveau quand `version` change dans `mod.toml`. `Cargo.toml` et `build.rs` compilent les mêmes sources que `build.sh` et posent les données, les icônes et les licences à côté. Vérifié par la CI (compilation par Cargo, mise en place comme le lanceur, test sans le jeu), pas encore avec le vrai lanceur. Demandé par [LOCKhart07](https://github.com/LOCKhart07) ([issue 15](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/15)).

## 1.31 — 20 décembre 2026

- **Réglages mieux protégés** : si le fichier de réglages est tenu par un autre programme au lancement (antivirus, synchronisation), un message le dit et le guide ne repose plus ses questions. Un fichier de réglages illisible est gardé à côté (`LeonidaNativeMap.ini.unreadable`) avant que les valeurs par défaut soient écrites, et chaque enregistrement garde les réglages d'avant dans `LeonidaNativeMap.ini.bak`. Un fichier réenregistré par le Bloc-notes (UTF-16 ou marque UTF-8) est lu normalement.
- **Filtres gardés** : si un fichier de données est tenu au lancement, le mod l'attend 2 secondes, et les lignes de `filters.txt` des catégories qui n'ont pas pu être chargées ne sont plus effacées.
- **Synchronisation** : les pauses et le trajet du joueur sont comptés en secondes, plus en images ; à 120 images par seconde, le trajet regardé pour cocher un objet à compteur ne durait que 15 secondes au lieu de 60.
- **Erreurs rattrapées** : une erreur inattendue arrête la partie du mod concernée, avec une ligne dans le journal, au lieu de faire tomber le jeu.
- **Journal** : il n'écrit plus le chemin complet du dossier du mod, qui contenait le nom d'utilisateur Windows.
- **Chinois complet** : les 122 textes qui manquaient (guide, onglet 100 %, touches, messages) sont traduits ; corrections bienvenues.
- **Version PengVIn** : sans la protection des lectures mémoire de PengVIn, la mémoire du jeu n'est plus lue du tout (avant : lue sans protection) ; plus d'appel au jeu pendant l'arrêt ; aucune erreur ne sort vers PengVIn ; la police chinoise n'est cherchée qu'au premier caractère chinois ; un glyphe n'est plus placé deux fois ; livrée avec ses licences.
- Vérifié en jeu sous VODKA 0.8.1 : chinois (menu, réglages, touches), copie `.ini.bak`, message et fichier intact quand les réglages sont verrouillés, journal sans le nom d'utilisateur, fermeture normale du jeu.
- **Dépôt** : pas d'artefact compilé pour les pull requests, vérification de version entre `mod.toml` et le code, scripts d'import qui écrivent par fichier temporaire, icônes de Gamersky téléchargées en HTTPS seulement.

## 1.30 — 19 décembre 2026

- **Allemand** : interface complète, catégories et descriptions de MapGenie ; pour Gamersky, les catégories, les 204 événements aléatoires et les 83 easter eggs. Les noms sont ceux du jeu en allemand quand il en a un. README en allemand : [README-DE.md](README-DE.md). Par [corgan2222](https://github.com/corgan2222) ([pull request 14](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/14)), comme les trois entrées suivantes.
- **Les textes de Gamersky peuvent être traduits** : partie `"gamersky"` des fichiers `markers.<code>.json`, vérifiée par `check_translations.py`.
- **Thème Braise (Ember)** : presque noir, angles droits, un seul accent orange.
- **Trois jeux d'icônes**, au choix avec n'importe quel thème : réglage « Icônes » (`icon_set`) : celles du thème, « Style jeu » (comme les lieux du jeu), « Pastilles » ou « Sombres ». Le réglage par défaut ne change rien pour les autres thèmes. La plupart des dessins viennent de Material Design Icons (Apache-2.0).
- **Outils de recherche : les copies mémoire du radar ne sont plus dans la version publiée** : `cursor_probe=3` et `4`, qui ont servi à mesurer la mini-carte, écrivaient jusqu'à 131 Mo dans `LeonidaMap\minimap_probe` et n'étaient documentés nulle part. Ils n'existent plus que dans une compilation locale (`build-fr\compile-local.cmd`, option `LMAP_RESEARCH`) ; dans la version publiée, `cursor_probe` s'arrête à 2. `stat_watch.txt` (`stat_probe=1`), qui grossissait d'une session à l'autre, repart de zéro une fois passé 1 Mo.
- **Progression : une copie par jour, les cinq dernières gardées** : `progress.json.bak` est remplacée à chaque objet coché, elle ne protège donc pas d'une série de coches faites par erreur. Au premier lancement de chaque jour, le mod copie maintenant la progression dans `LeonidaMap\backups\progress-AAAAMMJJ.json` et garde les cinq derniers jours. Le mod ne relit jamais ces copies : pour revenir à l'une d'elles, jeu fermé, la copier à la place de `progress.json`. Les autres fichiers de ce dossier ne sont pas touchés.
- **Mini-carte : moins de dessins en jeu** : avec les icônes du mod sur la mini-carte, toute la fenêtre du mod était redessinée à chaque image dès que le joueur bougeait ou tournait la caméra, même sans aucun objet à trouver dans les environs. Elle ne l'est plus quand aucun objet n'est assez près pour la mini-carte (cherché quatre fois par seconde, jusqu'à 400 m) et que la liste des objets proches est coupée. De plus, après chaque mouvement de caméra, le retour de la mini-carte à sa place faisait encore redessiner pendant une dizaine de secondes pour un déplacement invisible : il s'arrête maintenant une fois arrivé, en moins d'une seconde. Pas encore mesuré en jeu.
- **Touches du délai : les deux touches à droite de P, sur tous les claviers** : le mod attendait les touches que Windows appelle `[` et `]`, qui ne sont à cet endroit que sur un clavier QWERTY. Sur un AZERTY français c'étaient `)` et `^`, sur un clavier suisse `'` et `^`, alors que les textes annonçaient `[` et `]`. Ce sont maintenant partout les deux touches à droite de P (`[` `]` en QWERTY, `^` `$` en AZERTY, `è` `¨` en suisse), et le menu, le guide et les messages affichent le nom que leur donne votre clavier. Une de ces touches déjà donnée à une action dans le `.ini` reste à cette action.
- **Délai de la mini-carte en jeu : avec Ctrl** : hors de la grande carte, ces touches seules changeaient le délai de la mini-carte et l'enregistraient, ce qui arrivait par mégarde. Il faut maintenant Ctrl (délai du déplacement) ou Ctrl+Maj (délai de la rotation). Sur la grande carte, les touches seules règlent toujours la synchronisation.
- **Fermeture du jeu** : quand le jeu se termine, le mod ne libère plus ses objets graphiques et n'appelle plus ViceHook. Windows a déjà arrêté le fil de la fenêtre à ce moment-là, peut-être en plein dessin, et ces libérations pouvaient bloquer ou planter le jeu à la fermeture. Le rechargement des plugins (Insert) est inchangé. Vérifié en jeu : fermeture normale en 3 secondes, sans erreur.
- **Progression : la copie de secours est reprise quand `progress.json` a disparu** (antivirus, synchronisation, suppression par erreur). Avant, le mod repartait de zéro sans regarder `progress.json.bak`, et le deuxième objet coché remplaçait cette copie : toute la progression était perdue sans message. Maintenant la copie redevient la progression, avec un message au lancement (« Fichier de progression disparu : sa copie est reprise »). Vérifié en jeu : 334 objets retrouvés. Pour repartir de zéro, supprimer les deux fichiers, comme avant.
- **Version expérimentale pour PengVIn (Linux natif)** : PengVIn fait tourner le même build du jeu sous Linux sans Wine et charge des mods natifs. Le mod se compile maintenant aussi pour lui, depuis les mêmes sources, avec `native-overlay/pengvin/build.sh` ; rien ne change pour Windows. Grande carte, mini-carte, menu `N`, synchronisation, téléportation et repères devraient marcher comme sous ViceHook. Testée sans le jeu seulement (un faux PengVIn ouvre le menu et vérifie le dessin, à chaque modification sur GitHub) : pas encore confirmée en jeu. Différence connue : coller dans la recherche ne marche pas. Par [mario-ttide](https://github.com/mario-ttide) ([pull request 13](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/13)).
- **Textes de la version PengVIn** : la police de PengVIn n'a que l'ASCII et quelques symboles ; accents, russe, chinois, `✕`, `▸`, `✓` et `…` s'affichaient en `?`. Le mod dessine maintenant ses textes lui-même, avec Noto Sans (normal et gras) et Noto Sans Symbols 2, livrées dans son dossier `fonts/` (licence SIL OFL 1.1). Le chinois utilise une police CJK installée sur le système (par exemple `noto-fonts-cjk`, `fonts-noto-cjk` ou `wqy-zenhei`) ; sans elle, il reste en `?`. Les quatre emoji des notes chinoises de Gamersky ne sont pas dessinés. Le test sans le jeu vérifie maintenant le menu en anglais, français, russe et chinois.

## 1.29 — 19 décembre 2026

- **Mini-carte : les icônes du mod restent sur la carte quand on tourne la caméra** : le jeu déplace toute sa mini-carte sur le côté quand on tourne (jusqu'à une trentaine de pixels sur un écran de 1440 px de haut), et les icônes du mod restaient à la place de repos. Le mod suit maintenant ce mouvement : il lit la commande « regarder à gauche / à droite » du jeu (souris ou manette) et décale ses icônes de la même façon (`minimap_sway`, mesuré en jeu ; `0 0` le coupe). L'écart pendant une rotation passe d'environ 21 à 9 px.
- **Mini-carte : icônes calées sur la flèche du joueur** : depuis VODKA 0.8, la partie de l'image de la mini-carte montrée par le jeu a changé et les icônes étaient décalées d'une quinzaine de pixels. Elles sont maintenant placées autour de la flèche, qui reste au même endroit du cadre (`minimap_anchor`), ce qui résiste aux prochaines mises à jour.
- **Les icônes du mod sur la mini-carte sont marquées « expérimental »** : si elles se décalent trop chez vous, repassez « Mini-carte » sur « Repères du jeu ». Un message le rappelle quand on les choisit.
- **Guide d'accueil : la mini-carte** : la page « Mini-carte » demande maintenant quoi afficher (icônes du mod, repères du jeu ou rien), puis la taille de la mini-carte du jeu ou le nombre de repères. Ceux qui avaient déjà le mod voient ces pages une fois, à la première ouverture de la carte.
- **Délai de rotation de la mini-carte** réglable en jeu avec Maj+`[` et Maj+`]` (`minimap_turn_delay_ms`, de -100 à 150 ms ; négatif : le mod anticipe la rotation).
- Vérifié en jeu sous VODKA 0.8.1 : les pages du guide, la flèche et le « N » du jeu contre le cadre du mod, et le mouvement de la mini-carte mesuré sur des captures d'écran pendant des rotations.

## 1.28 — 19 décembre 2026

- **Mini-carte : la taille du jeu** : nouveau réglage « Taille de la mini-carte du jeu » (Réglages > Sur la carte), Par défaut ou Grande, comme l'option du jeu (Paramètres > Interface > Taille de la mini-carte). La 1.27 n'était juste qu'avec la grande : avec celle par défaut, les icônes du mod sortaient de la mini-carte. Le cadre suit maintenant la hauteur de l'écran, quel que soit son format (mesuré en 21:9, il retrouve les valeurs 16:9 de Logard0). Un cadre réglé à la main (`minimap_rect_*`) reste prioritaire. Signalé par [hbrar0066](https://github.com/hbrar0066) ([signalement 12](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/12)).
- **Mini-carte : moins de travail pour la carte graphique** : hors de la grande carte, la fenêtre du mod était redessinée à chaque rafraîchissement de l'écran (165 fois par seconde sur un écran 165 Hz), même sans rien de nouveau. Elle ne l'est plus que quand quelque chose change : presque jamais à l'arrêt, au rythme de la mini-carte en mouvement. Signalé par [lunatic316](https://github.com/lunatic316) ([signalement 10](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/10)).
- **Mini-carte : les icônes ne glissent plus quand on marche** : le jeu affiche sa mini-carte un peu après que le mod peut la lire ; les icônes partaient en avance puis se recalaient. Le déplacement est maintenant dessiné avec 40 ms de retard (`minimap_delay_ms`), réglable en jeu avec `[` et `]` quand la mini-carte montre les icônes du mod. La rotation de la caméra, que le jeu montre plus tôt, a son propre délai (`minimap_turn_delay_ms`, 0 par défaut). Il reste un léger glissement quand la caméra tourne vite, à l'étude.
- **Linux / Proton** : sous Wine, la fenêtre copiée est rattachée à celle du jeu (comme ViceHook) pour rester au-dessus, et rend le focus au jeu quand le menu est fermé. D'après le test de [bovetromain-boop](https://github.com/bovetromain-boop) ([signalement 8](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/8)), pas encore confirmé sous Linux.
- Vérifié en jeu sous VODKA : le cadre avec les deux tailles de mini-carte, et le nombre de dessins par seconde à l'arrêt et en marche.

## 1.27 — 18 décembre 2026

- **Les icônes du mod sur la mini-carte** : nouveau réglage « Mini-carte » (Réglages > Sur la carte) : Repères du jeu (par défaut, comme avant), Icônes du mod ou Rien. Avec « Icônes du mod », les repères du jeu disparaissent et le mod dessine ses propres icônes (thème choisi, objets non trouvés des filtres actifs) là où le jeu dessinerait les siennes ; elles tournent et zooment avec la mini-carte. Elles se cachent avec le HUD du jeu : menu pause, caméra d'attente, écran noir, grande carte. La caméra de la mini-carte est lue comme le fait le fork [Leonida-Map-Tracker-3D](https://github.com/Logard0/Leonida-Map-Tracker-3D) de [Logard0](https://github.com/Logard0) (MIT). Le cadre de la mini-carte a été mesuré sur un écran 3440 × 1440 ; sur un autre format, il se règle dans `LeonidaNativeMap.ini` (`minimap_rect_x/y/w/h`, `minimap_view`).
- **Les icônes pâlissent quand la souris s'arrête** sur la grande carte, hors d'une icône du mod : elles cachaient la fiche du jeu sur ses propres repères. Elles reviennent dès que la souris ou la carte bouge. Réglage « Pâlir les icônes à l'arrêt » : 0,5, 1 (par défaut) ou 2 s, ou désactivé.
- Vérifié en jeu sous VODKA : la mini-carte (alignée sur les repères du jeu, en tournant et en roulant, cachée en pause et en caméra d'attente) et la pâleur des icônes.

## 1.26 — 18 décembre 2026

- **Grande carte et menu sous Linux (Proton)** : Wine n'a pas DirectComposition, dont la fenêtre du mod avait besoin ; rien ne s'affichait. Quand elle manque, le mod dessine maintenant la même image et la copie dans une fenêtre ordinaire, comme ViceHook le fait pour Kerosene. Tout devrait s'afficher : icônes, fiche, suivi de collecte et menu `N`. Sous Windows, rien ne change. Pas encore confirmé sous Linux : une [version d'essai](https://github.com/dimouch-design/Leonida-Map-Tracker/releases/tag/linux-test1) attend le retour de [bovetromain-boop](https://github.com/bovetromain-boop) ([signalement 8](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/8)). `overlay_copy=1` dans `LeonidaNativeMap.ini` force ce mode sous Windows, pour l'essayer.
- **Taille de l'interface** : nouveau réglage (Réglages > Apparence), de 80 à 150 %. Il agrandit le menu, la fiche, le suivi et les messages ; les icônes de la carte gardent leur propre taille.
- **Une icône pour chacun des 11 objets de « Géographie des déchets »** (art urbain AHOL) : fauteuil, seau, chaise, cône, benne, frigo, matelas, palette, pneus, télé et roue, dans les trois thèmes, au lieu d'une poubelle commune.
- Le mod est maintenant compilé et testé automatiquement sur GitHub à chaque modification.
- L'édition « Standalone » du projet d'origine (`LeonidaMap.asi`), jamais modifiée ni livrée, est retirée du dépôt.
- Vérifié en jeu sous VODKA (Windows) : la copie d'image forcée (carte, fiche, menu et souris), la taille de l'interface de 80 à 150 %, les nouvelles icônes dans les trois thèmes.

## 1.25 — 18 décembre 2026

- **Coffres jaunes avec la source MapGenie** : ces petites boîtes donnent au hasard de l'argent, un objet ou une carte à collectionner. MapGenie ne les a pas ; les 106 de Gamersky sont ajoutés à son groupe Exploration, catégorie « Coffre jaune », avec leurs notes traduites en anglais et en français. Ils se cochent à la main : le jeu ne dit pas lesquels ont été ouverts. Signalé par [Mathieux83](https://github.com/Mathieux83) ([signalement 9](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/9)).
- Vérifié en jeu sous VODKA : les coffres sur la carte, dans la recherche et leur fiche en français.

## 1.24 — 17 décembre 2026

- **De nouvelles icônes, dessinées pour le mod**, sur toute la grande carte : les 258 catégories de MapGenie et de Gamersky. Trois thèmes : Néon (par défaut), Arcade et Stickers. La mini-carte garde les icônes du jeu.
- **Le menu suit le thème** : couleurs, bords et écriture du menu, des fiches, du suivi de collecte, du guide et des messages. Le thème se choisit d'un clic tout en haut des réglages, sur des boutons qui montrent ses icônes, ou dans le guide de configuration.
- **Onglet Filtres rangé** : ses boutons sont groupés sous trois titres, Source, Filtres rapides et Mes préréglages.
- **Réglages rangés en cinq sections** qui s'ouvrent et se ferment : Apparence, Sur la carte, Touches, Synchronisation avec le jeu, Réglages avancés.
- **Touches réglables dans le menu**, onglet Réglages, sans fermer le jeu : cliquer sur la ligne, puis appuyer sur la nouvelle touche. Une touche déjà prise par une autre action du mod est refusée. Idée de [MoeHero](https://github.com/MoeHero) ([signalement 7](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/7)).
- Dans le menu ouvert, cocher, se téléporter et changer de source suivent maintenant les touches choisies : `C`, `G` et `Tab` y restaient fixes.
- Vérifié en jeu sous VODKA : les trois thèmes, les sections des réglages, l'onglet Filtres et les touches réglables.

## 1.23 — 17 décembre 2026

- **Fiche qui restait bloquée** : un clic sur une icône l'épingle, et sa fiche restait ensuite affichée même en survolant d'autres icônes. Menu fermé, on ne pouvait plus l'enlever. Maintenant, menu fermé, la fiche suit l'icône survolée, et l'épinglée revient ensuite. Menu ouvert, un clic dans le vide de la carte enlève l'épingle, un deuxième ferme le menu. Signalé par [MoeHero](https://github.com/MoeHero), cause trouvée par [Mathieux83](https://github.com/Mathieux83) ([signalement 7](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/7)).
- **Écran blanc sous Linux (Proton) à l'ouverture de la carte** : la fenêtre du mod s'affichait même quand son image n'avait pas pu être préparée. Elle reste maintenant cachée. Sous Proton, la carte et le menu du mod ne s'affichent donc toujours pas, mais le jeu reste visible ; la progression et les repères de la mini-carte continuent. Signalé et expliqué par [bovetromain-boop](https://github.com/bovetromain-boop) ([signalement 8](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/8)).
- **Repères de la mini-carte** : ils restent affichés quand les marqueurs de la grande carte sont masqués (touche `O`, ou `overlay_enabled=0`).
- Testé hors du jeu, sous Windows, avec un affichage refusé exprès ; pas encore essayé sous Linux.
- Vérifié en jeu sous VODKA : la fiche au survol, et l'épingle enlevée par un clic dans le vide.

## 1.22 — 17 décembre 2026

- **Touches communes avec [TrueKeys](https://github.com/FiveNine/truekeys)** (clavier et souris) : `N`, `C` et `Tab` faisaient deux choses à la fois. Le mod les nomme maintenant une fois à l'écran quand TrueKeys est installé, et `Tab` se change aussi, avec `quick_source_key` dans `LeonidaNativeMap.ini`. Les touches par défaut ne changent pas. Signalé par [MoeHero](https://github.com/MoeHero) ([signalement 7](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/7)).
- **Survol à la souris** : quand le curseur de Windows est caché ou bloqué sur la carte, le mod suit le curseur du jeu. Cela devrait rétablir le survol sur les ports qui cachent ce curseur ; le cas n'a pas pu être reproduit.
- Le journal donne la position du curseur de la carte, pour aider les signalements.
- Vérifié en jeu sous VODKA : le survol à la souris et à la manette, inchangé. Avec TrueKeys 0.5.2 : les touches communes et leur message.

## 1.21 — 17 décembre 2026

- **Zoom sans à-coups** : en zoomant, toutes les icônes changent de taille et le mod les refaisait d'un coup. Il en prépare maintenant quelques-unes par image, et l'ancienne est étirée à la bonne taille en attendant. Avec beaucoup d'icônes, la pire image au zoom passe de 20 à 29 ms à 3 ms (mesuré hors du jeu, sur une machine). D'après une idée de [Mathieux83](https://github.com/Mathieux83) ([signalement 5](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/5)).
- Vérifié en jeu : zooms rapides, icônes nettes à l'arrêt, icônes cochées et survol inchangés.

## 1.20 — 17 décembre 2026

Version de corrections, après une relecture complète du mod. Mise à jour conseillée à tous.

- **Progression mieux protégée** : un `progress.json` abîmé, ou bloqué par un autre programme au lancement, était remplacé par un fichier presque vide au premier objet coché. Il est maintenant récupéré autant que possible, jamais écrasé sans avoir été lu, et une copie de secours est gardée à côté. Les réglages, les filtres et les préréglages sont enregistrés de la même façon sûre.
- **Prévenu si la progression ne peut pas être enregistrée** (disque plein, dossier protégé). Le mod réessaie tout seul.
- **Une seule copie du mod à la fois** : la touche `Insert` (rechargement des plugins de ViceHook) laissait deux copies en marche, qui écrivaient dans le même fichier. Si une ancienne copie `.asi` est restée dans le dossier, le mod vous le dit. Cas rencontré par [Mathieux83](https://github.com/Mathieux83) ([signalement 5](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/5)).
- **Autre sauvegarde chargée sans quitter le jeu** : elle ne fait plus cocher des marqueurs par erreur près du joueur.
- **`Alt+F4` avec le menu du mod ouvert** ferme le menu, au lieu d'arrêter le mod sans le dire.
- **Version du jeu inconnue** : le mod le dit, et la téléportation y est coupée.
- Le mod démarre aussi dans un dossier au nom écrit en japonais, en russe, etc., et il se relance si la carte graphique redémarre.
- Vérifié en jeu : un objet coché tout seul, la copie de secours, `Alt+F4` et `Insert` avec ViceHook 0.10.0. Testé seulement hors du jeu : fichiers abîmés ou bloqués, autre sauvegarde, version du jeu inconnue, dossiers. Relu sans être testé : redémarrage de la carte graphique.

## 1.19.1 — 16 décembre 2026

- **La touche `N` ferme bien le menu** : en appuyant un peu longtemps, le menu se refermait puis se rouvrait aussitôt. Un appui, bref ou long, compte maintenant une seule fois. La même protection vaut pour `O`, `C`, `G`, `[` et `]`.
- Vérifié en jeu : `N` avec des appuis brefs et longs, sur la carte et hors de la carte, et `O`. Pas vérifié en jeu : `C`, `G`, `[` et `]`.

## 1.19 — 16 décembre 2026

- **Onglet « 100 % »** dans le menu : le total donné par le jeu et ses 35 lignes, avec le nombre de marqueurs cochés sur la carte, en orange quand le jeu en compte plus. Un clic sur une ligne ne montre que ce qui reste à faire dans cette catégorie ; un second clic rend vos filtres, qui ne sont jamais écrasés. Liste des lignes reprise de [SumoNoir Achievements](https://github.com/Sumo1433/SumoNoir-Achievements) (MIT), merci !
- **Filtre « 100 % »** dans l'onglet Filtres : seulement les catégories qui comptent pour les 100 %, sans celles que le jeu dit finies.
- **Icônes dessinées plus vite** : chacune est préparée une fois, puis recopiée. Au moins 6 fois moins de temps de dessin quand la carte bouge (mesuré sur deux PC). Par [Mathieux83](https://github.com/Mathieux83) ([pull request 6](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/6)).
- **Départ de la carte plus doux** : les icônes ne sautent plus quand la carte repart après un arrêt, et la carte immobile n'est redessinée que toutes les cinq secondes au lieu de deux fois par seconde. Analyse et correctif de Mathieux83 ([signalement 5](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/5)), ajustés pour que les icônes restent avec la carte pendant les à-coups du jeu.
- Le jeu donne un nombre par ligne, pas lesquels : l'onglet montre qu'il manque des marqueurs, pas où. Certaines lignes n'ont pas de marqueur sur la carte (argent, animaux, véhicules scannés, défis…).
- Vérifié en jeu : les 35 lignes lues, un clic sur une ligne et retour aux filtres, le filtre « 100 % », et l'affichage des icônes. Le départ plus doux a été mesuré en simulation.

## 1.18 — 16 décembre 2026

- **Moins de travail pour le processeur quand la carte ne bouge pas** : le mod ne redessine plus ses icônes que si quelque chose change. Avant, il refaisait la même image à chaque rafraîchissement de l'écran, soit jusqu'à deux tiers d'un cœur avec 900 icônes affichées (mesuré sur une machine). Idée de [Mathieux83](https://github.com/Mathieux83) ([signalement 3](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/3)).
- Vérifié en jeu : sur deux ouvertures de la carte, la moitié des images évitées, sans affichage figé. Pas de gain de FPS attendu sur un PC puissant.

## 1.17 — 16 décembre 2026

- **Guide de configuration** : à la première ouverture de la carte, quelques questions simples (langue, marqueurs, mini-carte, suivi des icônes, son, mises à jour), puis les touches à retenir. Vous pouvez y créer votre premier filtre : cochez les familles de marqueurs voulues, donnez-lui un nom, il est rangé avec vos préréglages. Il se rouvre depuis les réglages. Si vous avez déjà le mod, seule la question des mises à jour vous est posée, une fois.
- **Nouvelles versions** : si vous l'acceptez, le mod vous prévient quand une version plus récente est sortie, avec un bouton vers la page de téléchargement. Il consulte sa page GitHub une fois par lancement, n'envoie rien sur vous et n'installe rien tout seul.
- **Russe** : noms des familles et des catégories de marqueurs. Les titres et descriptions des marqueurs restent en anglais. Relecture par un russophone bienvenue.
- Vérifié en jeu : la question des mises à jour, le guide ouvert tout seul sur une nouvelle installation ou depuis les réglages, et un premier filtre créé.

## 1.16 — 16 décembre 2026

- **Un son à la place du message « synchronisé avec le jeu » pendant que vous jouez** : ce message affichait la fenêtre du mod par-dessus le jeu, ce qui faisait chuter la fluidité pendant 4 secondes (signalé par [Mathieux83](https://github.com/Mathieux83)). Le nombre de points cochés s'affiche maintenant à l'ouverture de la carte. Le son se coupe dans les réglages.
- Vérifié en jeu : un objet ramassé, le son, puis le message à l'ouverture de la carte.

## 1.15 — 16 décembre 2026

D'après trois ajouts de [Logard0](https://github.com/Logard0) dans [Leonida-Map-Tracker-3D](https://github.com/Logard0/Leonida-Map-Tracker-3D) (MIT), repris et modifiés. Merci !

- **Téléportation plus sûre** : le mod attend que le sol de la destination soit chargé. S'il n'en trouve pas, il vous ramène à votre point de départ. En mer, vous arrivez à la surface, plus au fond.
- **Délai de synchronisation automatique** (réglage, désactivé par défaut) : calculé d'après la fluidité du jeu, pour que les icônes suivent mieux la carte quand elle bouge. C'est une estimation : le mod voit que la génération d'images est chargée, pas si elle est activée. Votre réglage manuel est conservé ; `[` ou `]` reprend la main.
- **Interface en russe.** Relecture par un russophone bienvenue.
- La fonction du jeu qui donne la hauteur du sol reçoit toujours une mémoire alignée : sans cela, elle peut planter, et ViceHook la coupe pour la session.
- Vérifié en jeu : arrivées au sol en 0,1 s environ, en mer en 1,6 s ; icônes mieux calées avec le délai automatique.

## 1.14 — 16 décembre 2026

- **Grande carte plus fluide**, surtout en zoom avant : le mod ne parcourt plus que les marqueurs proches de la zone affichée, au lieu de tous à chaque image. Merci à [Mathieux83](https://github.com/Mathieux83) ([pull request 4](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/4)).
- **Mini-carte, icônes plus parlantes** : cadenas pour les coffres-forts, personnage pour les contacts, emoji caca pour les labos Kitty Litter, avion pour les drones, base jumps et vols sur la tranche, emoji pistolet pour les stands de tir et Ammu-Nation, fête pour les boîtes de nuit.

## 1.13 — 15 décembre 2026

- **Coffres-forts cochés tout seuls** : les 40, avec l'opération illégale dont ils font partie. Le jeu ne déclare un lieu « nettoyé » qu'une fois ses objets de valeur pris : un coffre vidé dans un lieu pas encore fini est donc coché à la fin du lieu. Ce qui a été fait avant le mod est coché au chargement.
- **Deux opérations illégales de plus** : Nova Auto Junkyard et Illegal Goods Store, soit 40 au lieu de 38.
- **Courses cochées par circuit** : les courses d'un circuit sont cochées ensemble, une fois toutes gagnées. Une course seule reste à cocher à la main : le jeu ne dit pas au mod de laquelle il s'agit.
- **Distributeurs remorquables cochés tout seuls** : les 127, quand vous en arrachez un pendant la partie. Le jeu les compte sans dire lesquels : ceux d'avant le mod restent à cocher à la main. Les distributeurs ordinaires sont des services, il n'y a rien à y terminer.
- **Labos cochés tout seuls** : quand vous en terminez un pendant la partie. Le jeu ne compte que l'ensemble des tâches facultatives : le mod coche le labo si vous êtes sur place (45 m) au moment où ce compte monte. Ceux d'avant le mod restent à cocher à la main.
- Sonde de recherche : compteurs des distributeurs et des labos.
- Vérifié en jeu : un distributeur arraché et un labo terminé sont cochés aussitôt ; au chargement, les 14 coffres-forts des 14 lieux déjà nettoyés sont cochés, sans rien perdre ; le compteur des distributeurs monte de un à chaque distributeur arraché, et celui des tâches facultatives à la fin d'un labo.

## 1.12 — 15 décembre 2026

- **Drones cochés tout seuls** : les 42 parcours Top Fun, dès qu'un parcours est terminé (même sans battre le temps).
- **Défis de course cochés tout seuls** : les 13, dès la médaille de bronze.
- **Stands de tir cochés tout seuls** : 12 stands, quand tous leurs niveaux (3 ou 4) ont au moins le bronze. Les deux accueils et le tir libre n'ont pas de médaille et restent à cocher à la main.
- Comme les cascades et les braquages, ce qui a été fait avant le mod est coché au chargement.
- Les courses restent à cocher à la main : le jeu ne dit pas au mod de quelle course il s'agit.
- Vérifié en jeu : au chargement, un parcours de drone et deux défis de course déjà faits sont cochés ; un stand dont un seul niveau sur quatre a une médaille ne l'est pas.

## 1.11 — 15 décembre 2026

- **Vos préréglages de filtres** : dans l'onglet Filtres, `+` enregistre la sélection affichée sous un nom ; un clic la rappelle. Jusqu'à 8 préréglages, gardés dans `LeonidaMap\presets.txt`. Reprendre un nom existant le remplace ; `✕` au survol, puis un second clic, le supprime.
- Les raccourcis du mod sont ignorés pendant qu'on tape un texte dans le menu.
- Vérifié en jeu : préréglages créés, appliqués, et retrouvés après un redémarrage.

## 1.10 — 15 décembre 2026

- **Zoom de la carte à la molette** : la fenêtre transparente du mod pouvait garder la molette au lieu de la laisser au jeu (signalé par Hamktz, issue 1). Menu fermé, la souris va maintenant entièrement au jeu ; menu ouvert, la molette fait toujours défiler la liste.
- Vérifié en jeu : le zoom à la molette fonctionne sur la carte.

## 1.9 — 15 décembre 2026

- **Filtres gardés d'une partie à l'autre** : les catégories affichées sur la carte sont enregistrées dans `LeonidaMap\filters.txt` dès qu'on les change, et retrouvées au lancement suivant (avant, le préréglage Essentiels revenait à chaque fois). Les boutons Essentiels / Tous / Aucun restent là pour repartir d'une base.
- README : l'introduction précise que le mod travaille sur la grande carte et sur la mini-carte, où ce sont les propres repères du jeu.
- Vérifié en jeu : filtres retrouvés après un redémarrage ; un base jump coché tout seul à l'atterrissage, sur le bon marqueur.

## 1.8 — 14 décembre 2026

- **Braquages cochés tout seuls** : supérettes, magasins d'alcool, fast-foods, bijouteries, prêteurs sur gage, banques et prêts sur salaire (168 lieux) sont lus dans les statistiques du jeu et cochés dès le chargement, y compris ceux braqués avant le mod. Un lieu est coché dès qu'il a été braqué une fois : le jeu n'indique pas au mod s'il a été entièrement vidé.
- Distributeurs, coffres-forts, labos et contacts restent à cocher à la main.

## 1.7 — 14 décembre 2026

- **Cascades cochées toutes seules** : sauts acrobatiques, passages sous un pont et vols sur la tranche (372) sont lus dans les statistiques du jeu et cochés dès le chargement, y compris ceux faits avant le mod.
- **Base jumps et points de méditation** cochés au fil de la partie (le départ du saut est retrouvé sur le trajet des deux dernières minutes).
- Vérifié en jeu : au chargement, un saut fait mais pas coché a été rattrapé ; un nouveau saut s'est coché tout seul.
- Outil de recherche `stat_probe=1` : lit les statistiques du jeu listées dans `data/stat_probe.txt`.

- **Mini-carte** : icône lunettes de soleil pour la famille Style (montres, vêtements, looks de magazine), qui n'avait qu'une pastille de couleur.
- Catalogue de recherche, série 6 : 48 noms d'emojis essayés pour les cartes, magazines et montres ; seules les lunettes existent.

## 1.6 — 14 décembre 2026

- Les deux textes anglais qui nommaient le jeu disent maintenant « the game's map ».
- Bouton de langue : il affiche le code de la langue (par exemple `ES`) quand son fichier manque, et le changement de langue ignore les majuscules des noms de fichiers (`pt-BR` / `pt-br.txt`).
- Message de téléportation jamais coupé, même avec un long titre accentué.
- Contrôle des traductions : un fichier qui n'est pas en UTF-8 est signalé aussi par les tests du mod ; tous les fichiers `markers.*.json` sont vérifiés.
- Modèle de traduction des marqueurs : chaque texte garde sa référence anglaise (`source`), pour qu'une mise à jour des données remplace les textes pas encore traduits.
- Nettoyage : réglages écrits une seule fois par changement de langue ; un nom de fonction ne cite plus le jeu.
- Vérifié en jeu : montres, lieux WAiNK, découvertes sous-marines et météorites sont cochés tout seuls au ramassage (le bon marqueur, à 0–2 m).

## 1.5 — 14 décembre 2026

- **Traductions ouvertes** : chaque langue est désormais un fichier texte (`data/lang/<code>.txt` pour l'interface, `data/markers.<code>.json` pour les marqueurs). Ajouter une langue ne demande ni programmation ni compilation ; le guide [TRADUIRE.md](TRADUIRE.md) explique comment la faire traduire par une IA, la tester et la proposer.
- Le menu propose toutes les langues présentes ; ce qui n'est pas traduit s'affiche en anglais.
- Vérification automatique des traductions proposées, sur GitHub et dans les tests du mod.
- Aucun texte ne change en français, en anglais ou en chinois.

## 1.4 — 14 décembre 2026

- **Rattrapage au chargement des familles par position** (art urbain, montres, tatouages, météorites, WAiNK…) :
  - le mod **apprend** quel code du jeu correspond à quel marqueur quand il coche un objet par proximité (à 25 m au plus), dans `LeonidaMap\learned_items.txt` ; aux chargements suivants, ces objets sont cochés directement, même si la progression a été perdue ;
  - une **famille entièrement trouvée** est cochée en entier au chargement : art urbain AHOL, montres, tatouages, styles de Lucia, et les quatre séries de cartes suivies par le compteur du jeu.
- **Retrait de l'écoute du port UDP 8766** : elle ne servait plus à rien depuis que le mod interroge le jeu lui-même. Le mod n'ouvre plus aucun port réseau.

## 1.3 — 14 décembre 2026

- **Fiche du mod à la manette** : la fiche s'ouvre quand le sélecteur de la manette passe sur une icône du mod. À la manette, le jeu fait défiler la carte sous un sélecteur fixe ; le mod suit ce point dès que la carte défile alors que la souris est immobile, et revient à la souris dès qu'elle bouge.
- **Fiche du jeu sur les repères** : elle s'affichait en carré noir. Elle donne maintenant le nom de l'arme pour les variantes d'armes (par exemple « 1922 L'argenté »), et « Pick-up » pour le reste.
- **Bijouteries** : icône diamant sur la mini-carte.
- Outils de recherche : viseurs du sélecteur (`cursor_probe=1`), étiquette et réglage d'icône dans le catalogue.

## 1.2

- **Une icône par famille sur la mini-carte**, prise parmi celles du jeu : pistolet, billets, voiture, bateau, tête de mort, étoile (cartes), feu (météorites), appareil photo (WAiNK, découvertes sous-marines), yeux (art urbain), cœur (flamants), visage « argent » (doublons, trésors). Réglable dans `data/minimap_icons.txt`.
- **Catalogue de recherche** (`minimap_blip_catalog=1`) : affiche des noms d'icônes autour du joueur pour savoir lesquels existent dans le jeu. Cinq séries ont été faites ; les résultats sont notés dans `data/minimap_catalog.txt`.

## 1.1

- **Repères sur la mini-carte** : le jeu affiche lui-même les 5, 10 ou 20 objets non collectés les plus proches (réglage « Repères sur la mini-carte », désactivé par défaut). Les repères sont retirés proprement quand l'objet est collecté.
- **Magazines, livres et BD cochés au ramassage** : le jeu compte les trouvailles par catégorie. Quand le compteur monte sans qu'un identifiant connu l'explique, le mod coche le marqueur le plus proche de la famille. Même mécanisme pour quatre séries de cartes incomplètes et pour les météorites.
- Sonde de recherche étendue (catégorie, sous-catégorie, totaux de chaque objet) ; relevé des catégories dans `scripts/data/collectable_categories.txt`.
- Retrait du diagnostic des armes portées et du journal du flux d'un plugin tiers.

## 1.0.0-fr.14

- Les opérations illégales et les variantes d'armes sont lues directement dans le jeu. Les annonces d'un plugin tiers ne valent plus que pour ce que le jeu ne permet pas de vérifier : un ancien plugin annonçait comme trouvées des armes seulement débloquées en boutique.
- Première version publique, sous le nom **Leonida-Map-Tracker**.

## 1.0.0-fr.11 à fr.13

- Opérations illégales interrogées par leur statistique « lieu nettoyé », variantes d'armes par l'inventaire des personnages.
- État de la synchronisation écrit dans `sync_state.txt` à chaque nouveauté (changement de personnage, achat).

## 1.0.0-fr.10

- Cochage par position des familles que le jeu ne nomme pas comme la carte (art urbain, montres, météorites, WAiNK…) : le marqueur non collecté le plus proche, à 60 m au plus.
- Table des objets du jeu reconstruite à partir de Save Garage ; doublons et paniers de basket reliés exactement par leur position.
- Import optionnel depuis la sauvegarde du jeu : magazines, braquages, cascades, épave del Ocio.

## 1.0.0-fr.6 à fr.9

- **Synchronisation automatique avec le jeu** : cartes, flamants, boîtes à livres, puis opérations illégales et épaves de Kenton (en bloc).
- Recherche de codes inconnus (`probe_names.txt`) ; retrait du marquage par clic droit.

## 1.0.0-fr.1 à fr.5

- **Suivi de collecte** sur la carte : repositionnable, déplaçable à la souris, regroupé par groupe de catégories.

## Édition française initiale

- Interface en français et 3 155 descriptions MapGenie traduites.
- Icônes alignées sur les écrans ultralarges sous VODKA, sans clignotement pendant les déplacements.
- Base : LeonidaInteractiveMap 1.0.0 (MIT).
