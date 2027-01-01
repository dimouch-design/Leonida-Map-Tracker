<p align="center">
  <img src="docs/images/banner.png" alt="Leonida-Map-Tracker: collectibles and progress, on the game's own map" width="100%">
</p>

<p align="center">
  <b>Les objets à collectionner et votre progression, sur la carte du jeu elle-même.</b><br>
  <i>Collectibles and your progress, on the game's own map.</i><br>
  <i>Sammelobjekte und dein Fortschritt, direkt auf der Karte des Spiels.</i>
</p>

<p align="center">
  <a href="https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest"><img src="https://img.shields.io/github/v/release/dimouch-design/Leonida-Map-Tracker?style=for-the-badge&logo=github&label=T%C3%A9l%C3%A9charger%20%2F%20Download&color=8b5cf6" alt="Télécharger / Download"></a>
  <a href="https://github.com/dimouch-design/Leonida-Map-Tracker/releases"><img src="https://img.shields.io/github/downloads/dimouch-design/Leonida-Map-Tracker/total?style=for-the-badge&label=t%C3%A9l%C3%A9chargements%20%2F%20downloads&color=22c55e" alt="téléchargements / downloads"></a>
  <a href="CHANGELOG.md"><img src="https://img.shields.io/badge/-Journal%20des%20versions-0ea5e9?style=for-the-badge&logo=bookstack&logoColor=white" alt="Journal des versions"></a>
</p>

<p align="center">
  <sub>Le mod en 10 langues / <i>The mod in 10 languages</i></sub><br>
  <a href="#français"><img src="docs/flags/fr.svg" height="14" alt="" title="Français"> Français</a> · <a href="#english"><img src="docs/flags/gb.svg" height="14" alt="" title="English"> English</a> · <a href="README-DE.md"><img src="docs/flags/de.svg" height="14" alt="" title="Deutsch"> Deutsch</a> · <a href="README-ES.md"><img src="docs/flags/es.svg" height="14" alt="" title="Español"> Español</a> · <a href="README-PT-BR.md"><img src="docs/flags/br.svg" height="14" alt="" title="Português (BR)"> Português (BR)</a> · <a href="README-IT.md"><img src="docs/flags/it.svg" height="14" alt="" title="Italiano"> Italiano</a> · <a href="README-PL.md"><img src="docs/flags/pl.svg" height="14" alt="" title="Polski"> Polski</a> · <a href="README-RU.md"><img src="docs/flags/ru.svg" height="14" alt="" title="Русский"> Русский</a> · <a href="README-ZH.md"><img src="docs/flags/cn.svg" height="14" alt="" title="中文"> 中文</a> · <span title="العربية">العربية</span>
</p>

<p align="center">
  <a href="https://www.codefactor.io/repository/github/dimouch-design/leonida-map-tracker"><img src="https://www.codefactor.io/repository/github/dimouch-design/leonida-map-tracker/badge" alt="CodeFactor"></a>
</p>

<p align="center">
  <sub>Version 1.55 · build du jeu / game build <code>1794606036</code> · VODKA + ViceHook ou/or VISE · par / by <b>Dimouch-Mod</b><br>
  Version dérivée, non officielle, de LeonidaInteractiveMap 1.0.0 (<a href="#licences-and-credits">crédits</a>) · <i>Unofficial derivative, not maintained by the original authors</i></sub>
</p>

---

## Français

Un plugin `.asi` qui pose les objets à collectionner et les points d'intérêt **sur la carte du jeu**, grande carte et mini-carte, et qui **coche tout seul** une grande partie de ce que vous trouvez.

<p align="center">
  <img src="docs/images/carte-fiche-suivi.webp" alt="Carte du jeu avec les icônes du mod, la recherche, la fiche d'un objet avec Itinéraire et Tournée, et le suivi de collecte" width="100%">
  <br><sub>La carte du jeu en 1.33 (thème Stickers, sous VISE) : la recherche du menu, la fiche d'un objet avec ses boutons Itinéraire et Tournée, et le suivi de collecte.</sub>
</p>

- 🗺️ **Plus de 7 700 marqueurs** sur la carte de pause, avec une fiche expliquée en français, à la souris comme à la manette.
- ✅ **Coche automatique** : le mod demande au jeu ce que vous avez trouvé, y compris avant de l'installer pour beaucoup d'objets.
- 💯 **Votre progression vers les 100 %** : ce que le jeu compte, objectif par objectif, et ce qu'il vous reste à faire.
- 📊 **Vos stats** : 50 chiffres tenus par le jeu, pour toute la partie ou la session en cours, et vos records.
- ⭐ **Cent étoiles à gagner** : 33 badges du mod, plus un caché. Ce que vous avez déjà fait compte.
- 🏙️ **Progression par quartier** : 29 quartiers, leur pourcentage, et une tournée de ce qui manque dans chacun.
- 📍 **Mini-carte** : les objets manquants les plus proches, avec les repères du jeu ou les icônes du mod (à activer).
- 🔎 **Filtres, recherche, préréglages** et téléportation, depuis un menu dans le jeu.
- 🧭 **Itinéraire et tournée** : le GPS du jeu vers l'objet le plus proche, ou une tournée des 10 plus proches, un arrêt après l'autre.
- 🎮 **Menu à la manette en jeu** (R3 + ↓) : itinéraire, tournée, téléportation, catégories et affichage, sans lâcher la manette.
- 🙈 **Cercle de recherche** : sans rien dévoiler, chaque objet manquant n'est montré que dans un cercle de 25 à 150 m.
- 🌍 **Français, anglais, allemand, russe, chinois, arabe**, menus et fiches aussi en **espagnol, portugais du Brésil, italien et polonais** (traduction automatique, à relire), et [votre langue](TRADUIRE.md) si vous voulez l'ajouter.

**Aller à** : [Installation](#installation) · [Raccourcis](#raccourcis) · [Fonctionnalités](#fonctionnalités) · [Ce qui se coche tout seul](#ce-qui-se-coche-tout-seul) · [Problèmes connus](#problèmes-connus)

### Installation

**Avant de commencer** : il faut le jeu lancé avec VODKA et **ViceHook** déjà installé (un fichier `ViceHook.dll` dans un dossier `mods`). Sans ViceHook, le mod ne se charge pas.

**Conseillé pour une expérience optimale : [VISE](https://github.com/letilav0/VISE)** à la place de ViceHook seul. VISE fait tourner les mods ViceHook (il contient son propre ViceHook), et sous VISE les repères du jeu prennent les icônes du mod, en couleurs, sur la mini-carte et sur la grande carte, sans décalage. Il suffit alors de copier `LeonidaNativeMap.asi` et `LeonidaMap` dans `plugins` au lieu de `mods`. ViceHook seul reste pris en charge : il ne sait pas encore afficher ces icônes sur la grande carte ([signalé](https://github.com/0x000NULL/vicehook/issues/86)), et le mod en profitera dès qu'il le pourra. Testé avec VISE 0.9.1 sous VODKA 0.8.1.

**Pas de `ViceHook.dll` ?** C'est un programme séparé, qui n'est pas dans notre archive :

- **Le télécharger** : `ViceHook-<version>-windows-x64.zip` sur la [page officielle de ViceHook](https://github.com/0x000NULL/vicehook/releases/latest) (section *Assets*).
- **L'installer** : jeu fermé, extraire l'archive et lancer `install.bat`. Il trouve le dossier `mods` et y place `ViceHook.dll`.
- **Version** : le mod est testé avec ViceHook 0.10.0 (version officielle) et 0.3.3 (copie fournie avec Kerosene 0.11).

1. **Fermer le jeu.**
2. **Télécharger** le fichier `Leonida-Map-Tracker-<version>.zip` de la dernière version sur la page [Releases](https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest) (section *Assets*).
3. **Extraire** l'archive (clic droit, *Extraire tout*).
4. **Ouvrir le dossier `mods` du jeu** : celui qui contient `ViceHook.dll`, en général `<dossier de VODKA>\mods`.
5. **Copier dedans** les deux éléments du dossier `mods` de l'archive : le fichier `LeonidaNativeMap.asi` et le dossier `LeonidaMap`.
6. **Lancer le jeu**, charger une partie et **ouvrir la carte** : les marqueurs apparaissent. La touche `N` ouvre le menu.

```text
<dossier de VODKA>\
└── mods\
    ├── ViceHook.dll                (déjà présent)
    ├── LeonidaNativeMap.asi        (copié)
    └── LeonidaMap\                 (copié)
        ├── data\                   cartes, textes par langue (lang\), table des objets du jeu, icônes de la mini-carte
        └── icons\                  icônes des marqueurs
```

<details>
<summary><b>Mise à jour, vérification, désinstallation, VISE</b></summary>

- **Avec VISE** (conseillé) : copier les mêmes éléments dans le dossier `plugins` au lieu de `mods`. Le journal est alors `vise.log`, à côté de `vodka.exe`, où les lignes du mod commencent par `[ViceHook] [LeonidaMap]`. Testé avec VISE 0.9.1.
- **Vérifier que ça marche** : `mods\ViceHook.log` doit contenir une ligne `Initializing LeonidaNativeMap v1.55`.
- **Mise à jour** : jeu fermé, remplacer `LeonidaNativeMap.asi` et les dossiers `data` et `icons` (une langue ajoutée par vous et pas encore intégrée au mod est à recopier ensuite dans `data\lang`). Garder `LeonidaNativeMap.ini`, `filters.txt`, `presets.txt`, `progress.json`, `stats.json` et `learned_items.txt` : ce sont vos réglages, vos filtres et préréglages, votre progression et les correspondances apprises en jeu.
- **Un seul mod de carte à la fois** : si `LeonidaMap.asi` (édition d'origine) est dans `mods`, le retirer. Même chose pour une ancienne copie du mod gardée sous un autre nom en `.asi` : elle serait lancée aussi.
- **Votre progression** est dans `LeonidaMap\progress.json`, avec une copie de secours à côté (`progress.json.bak`). Pour repartir de zéro, supprimer les deux, jeu fermé. Le dossier `LeonidaMap\backups` garde en plus une copie par jour de jeu (les cinq dernières) : pour revenir à l'une d'elles, **Réglages > Synchronisation avec le jeu > Restaurer ma progression** (deux clics sur la copie). La progression remplacée reste dans cette liste. À la main, jeu fermé : copier la copie à la place de `progress.json`.
- **Nouvelle partie ou sauvegarde plus ancienne** : **Réglages > Synchronisation avec le jeu > Recaler sur la sauvegarde chargée** (deux clics) relit ce que le jeu sait de la partie chargée et décoche ce qu'elle n'a pas trouvé. Les kits d'armes et ce que le jeu ne donne que par un nombre (véhicules remarquables, distributeurs) restent cochés. L'état d'avant reste dans **Restaurer ma progression**.
- **Désinstaller** : supprimer `LeonidaNativeMap.asi` et le dossier `LeonidaMap`.

</details>

### Raccourcis

| Touche | Action |
|---|---|
| `N` | Ouvrir ou fermer le menu |
| `O` | Afficher ou masquer les icônes du mod sur la carte |
| `C` (`T` sous PengVIn) | Marquer le point survolé comme collecté |
| `G` | Se téléporter au point survolé |
| `U` | Itinéraire : en jeu, vers l'objet non trouvé le plus proche de vos filtres ; sur la carte, vers le point survolé (à nouveau : l'efface). Le suivant est choisi tout seul après chaque trouvaille |
| `Maj` + `U` | Tournée : les 10 objets les plus proches (de vos filtres en jeu, de la catégorie du point survolé sur la carte), un arrêt après l'autre |
| *(à choisir)* | Sur la carte : masquer ou afficher les points trouvés. Aucune touche au départ, à choisir dans Réglages > Touches |
| R3 + ↓ (manette) | En jeu : ouvrir ou fermer le menu à la manette |
| `[` / `]` | Ajuster le délai de synchronisation de la carte (±5 ms) ; en jeu, avec Ctrl, celui de la mini-carte quand elle montre les icônes du mod. Ce sont les deux touches à droite de P : `^` et `$` sur un clavier AZERTY, `è` et `¨` sur un clavier suisse |

**Pour changer une touche** : menu, onglet Réglages, section Touches, cliquez sur la ligne puis appuyez sur la nouvelle touche (Retour arrière : aucune touche).

### Fonctionnalités

#### 🗺️ Sur la grande carte
- **Des icônes dessinées pour le mod**, une par famille d'objets, en **quatre thèmes** : Néon, Arcade, Stickers et Braise. Le menu, les fiches et le suivi de collecte prennent le même style. Le thème se change d'un clic, en haut des réglages.
- **Icônes au choix**, séparément du thème : réglage « Icônes » : celles du thème, « Style jeu » (comme les lieux du jeu), « Pastilles » (rondes, en couleur) ou « Sombres ».
- **Plus de 7 700 marqueurs** : ceux de MapGenie, complétés par ce que seul Gamersky avait (645 marqueurs : événements aléatoires, easter eggs, missions… décochés au départ), et 1 411 coffres jaunes, 133 conteneurs et 277 caisses SCOOP, 321 coffres-forts avec leur code s'il est connu, 519 rencontres de rue et d'autres lieux, éteints au départ. Tous sont posés au bon endroit sur la carte du jeu, y compris sur écran ultralarge, sans clignotement pendant les déplacements.
- **Fiche détaillée** au survol d'une icône : titre, emplacement expliqué en français (3 155 descriptions traduites), distance, **ce qu'il y a à faire** (à ramasser, à scanner, cascade, course…), et si l'objet est déjà collecté.
- **À la souris comme à la manette** : la fiche s'ouvre aussi quand le sélecteur de la manette passe sur une icône ; **maintenir Y/△** la marque trouvée, **maintenir X/□** y téléporte (loin des icônes du jeu, X pose aussi un repère du jeu : un appui court sur X le retire).
- **Guide de configuration** à la première ouverture de la carte : langue, marqueurs, premier filtre, mini-carte, son… Il se rouvre depuis les réglages.
- **Menu** (touche `N`), en six pages : **Accueil** (l'avancement du jeu, votre session, ce qui est bientôt fini avec un bouton « Y aller »), **Carte** (les filtres en douze familles et la recherche), **Progrès**, **Stats**, **Succès** et **Réglages**. En français, anglais, allemand, russe, chinois, arabe, espagnol, portugais du Brésil, italien et polonais. Vos filtres sont **gardés d'une partie à l'autre**.
- **Vos préréglages de filtres** : enregistrez jusqu'à 8 sélections sous un nom (« Cartes », « Braquages »…) avec `+` dans la page Carte, et passez de l'une à l'autre d'un clic.
- **Traductions ouvertes** : chaque langue est un simple fichier texte. Vous pouvez ajouter la vôtre, avec l'aide d'une IA, et la proposer : voir [TRADUIRE.md](TRADUIRE.md).
- **Téléportation** vers un point (touche `G`), au sol ou à la surface de l'eau, avec retour au départ si aucun sol n'est trouvé, et **marquage manuel** (touche `C`).

<p align="center">
  <img src="docs/images/themes-fr.webp" alt="Le menu du mod dans ses quatre thèmes : Néon, Arcade, Stickers et Braise" width="100%">
  <br><sub>Le menu dans ses quatre thèmes : Néon, Arcade, Stickers et Braise (dessiné par le mod hors du jeu, avec des chiffres d'exemple).</sub>
</p>

#### 📷 Relevés : photo et vraie place des objets
- **Éteints par défaut.** À allumer dans Réglages > Synchronisation avec le jeu > « Relevés (photo et position des objets) ». À chaque objet ramassé, le mod garde quelques photos du jeu et votre position. La fiche montre ensuite ces photos, et le marqueur se place là où l'objet était vraiment.
- **Tout reste sur votre PC**, dans `LeonidaMap\releves` : rien n'est envoyé. 1 Go de photos au plus. Les photos demandent Windows 11 ; sous Windows 10 et PengVIn, seules les positions sont notées.
- **Partagez vos photos** : le bouton « Partager » de la fiche en prépare une copie, que vous pouvez proposer pour le mod. [Comment faire](PHOTOS.md).
- **Votre note** : « Modifier la note », dans la fiche, réécrit son texte, relevés allumés ou non.
- **Des photos livrées avec le mod** : 36 fiches montrent déjà l'endroit. Votre propre photo passe avant.

#### 🧭 Itinéraire et tournée
- **Itinéraire** (`U`) : en jeu, le mod pose la destination du jeu, avec son trajet GPS, sur l'objet non trouvé le plus proche de vos filtres ; sur la carte, sur le point survolé. Dès que l'objet est trouvé, la destination passe au plus proche restant de sa catégorie. Avec VISE 0.9.8 ou plus récent, l'itinéraire et la tournée ont leur propre tracé, comme celui d'une mission : votre destination reste la vôtre, et les deux s'affichent côte à côte (`route_slot=0` dans le `.ini` : comme avant).
- **Tournée** (`Maj` + `U`) : les 10 objets les plus proches (de 5 à 20), et à chaque arrêt le plus proche des arrêts restants. La destination avance toute seule quand l'objet est trouvé, ou quand vous êtes passé tout près puis repartis ; « Tournée finie ! » au bout.
- Les deux se lancent aussi depuis la fiche, menu ouvert : boutons « ➜ Itinéraire » et « ⟳ Tournée ».

#### 🎮 Menu à la manette
- **R3 + croix bas**, en jeu (pas sur la carte de pause) : un petit menu qui garde la main sur la manette. Croix haut et bas pour choisir, gauche et droite pour régler, A/✕ pour valider, B/○ pour quitter.
- En haut, votre progression, l'objet le plus proche (ou l'arrêt de la tournée) et combien il en reste à moins de 200 m.
- **Itinéraire**, **tournée** et **téléportation** vers le plus proche, pour tous vos filtres ou une seule catégorie ; longueur de la tournée ; cercle de recherche ; marquer comme trouvé.
- **Affichage** : cacher les icônes sur la carte, changer la mini-carte (jusqu'à « Rien »), cacher les objets trouvés.
- Menu ouvert, ses boutons sont retirés au jeu ; en voiture, la conduite reste au jeu. Le raccourci se change dans les réglages (section Touches) ; `pad_menu=0` dans le `.ini` le coupe.
- Sous Windows, si la carte se fige avec une manette virtuelle, ajoutez `playstation_hid=0` dans la section `[overlay]` de `LeonidaNativeMap.ini`. La détection directe des DualShock 4 et DualSense est activée par défaut. XInput et ViceHook restent disponibles.

#### 🙈 Cercle de recherche (sans rien dévoiler)
- Réglage « Cercle de recherche » (section Sur la carte, ou menu à la manette) : 25, 50, 100 ou 150 m. Chaque objet pas encore trouvé n'est montré que par un cercle qui le contient, toujours le même ; l'objet n'est jamais au milieu.
- L'itinéraire, la tournée, la téléportation et la mini-carte visent le cercle ; la fiche cache le texte du guide. Bloqué ? « Montrer l'endroit exact », dans la fiche ou le menu à la manette.

<p align="center">
  <img src="docs/images/itineraire.webp" alt="Destination du jeu posée par le mod sur un seau à 83 m, repère du jeu avec l'icône du mod" width="70%">
  <br><sub>Tournée lancée depuis la fiche : la destination du jeu est sur le seau le plus proche (83 m). Sous VISE, le repère porte l'icône du mod.</sub>
</p>

#### 💯 Votre progression vers les 100 %
- La page **Progrès** du menu montre le total donné par le jeu et ses **35 objectifs** : histoire, braquages, flamants, cascades, animaux… Le plus près de la fin vient en premier.
- **« À cocher »** : le jeu en compte plus que ce qui est coché sur la carte.
- **Un clic sur un objectif** ne montre que ce qu'il en reste. Un second clic, et vos filtres reviennent. Le bouton **➜** lance l'itinéraire vers le plus proche.
- Le bouton **100 %** de la page Carte n'affiche que les catégories qui comptent, sans celles que le jeu dit finies.
- Certains objectifs n'ont pas de marqueur sur la carte : argent, animaux, véhicules scannés, défis…

<p align="center">
  <img src="docs/images/menu-fr.webp" alt="Quatre pages du menu : Accueil, Progrès, Stats et Succès" width="100%">
  <br><sub>Quatre pages du menu : Accueil, Progrès, Stats et Succès. Menu du mod dessiné hors du jeu, avec des chiffres d'exemple.</sub>
</p>

#### 📊 Stats et succès du mod
- La page **Stats** montre 50 chiffres que le jeu tient lui-même : plus long wheelie, balles tirées, distances, argent gagné, étoiles semées… Pour toute la partie, ou pour la session en cours. Le mod ne fait que les lire.
- La page **Succès** : 33 badges de trois étoiles et un badge caché, 100 étoiles en tout. Ce sont ceux du mod, pas les succès du jeu. Ce que vous avez déjà fait compte dès le premier lancement.
- Un message à l'ouverture de la carte annonce une étoile gagnée ou un record battu ; il se coupe dans Réglages > Les plus utiles.
- Les objets ramassés par jour sont comptés depuis la 1.55. Tout est gardé sur votre PC, dans `LeonidaMap\stats.json`.

#### 🏙️ Progression par quartier
- Dans la page Progrès, **« Par quartier »** range ce qui est sur la carte en 29 quartiers, avec leur pourcentage et ce qu'il reste, les plus avancés d'abord. L'histoire et l'argent gagné n'y sont pas : ils n'ont pas de place sur la carte.
- **Un clic sur un quartier** ne montre que ce qui y manque, sur la carte et la mini-carte, et propose une **tournée** limitée à lui. Un second clic rend vos filtres.
- Sur la grande carte vue de loin, chaque quartier porte son nom et son pourcentage (réglage « Quartiers sur la carte »). À la manette : ligne « Quartier » du menu en jeu.
- Avec les marqueurs MapGenie seulement. MapGenie ne donne que le centre de ses lieux : un objet proche d'une frontière peut être rangé chez le voisin, et `data/districts.txt` permet de le corriger.

#### 📋 Suivi de collecte
- Un panneau indique, groupe par groupe, combien il reste à trouver, avec une barre de progression.
- Il se déplace à la souris quand le menu est ouvert, et se masque dans les réglages.

#### 🔄 Synchronisation avec le jeu
Le mod demande au jeu lui-même ce que vous avez trouvé, sans autre plugin. Ce que le jeu déclare trouvé est coché ; le mod ne décoche jamais rien. Le détail par famille est donné plus bas.

#### 📍 Repères sur la mini-carte
<img src="docs/images/mini-carte.webp" alt="Mini-carte du jeu avec les repères des objets proches, dessinés avec les icônes du mod sous VISE" align="right" width="420">

- Le jeu affiche lui-même sur sa mini-carte les **5, 10 ou 20 objets non collectés les plus proches** (dans un rayon de 300 m).
- **Une icône par famille** : sous VISE, celle du mod, dans votre thème (image ci-contre) ; avec ViceHook seul, une icône du jeu (liste plus bas).
- Un objet ramassé ou coché perd son repère, et le suivant le plus proche en reçoit un.
- Sur la grande carte, la **fiche du jeu** donne le **nom de l'arme** pour les variantes d'armes (par exemple « 1922 L'argenté »), « Pick-up » pour le reste.
- Réglage « Repères sur la mini-carte » dans le menu, **désactivé par défaut**.
- **Avec VISE (conseillé)** : les repères du jeu prennent les icônes du mod, dans le thème choisi, sur la mini-carte et sur la grande carte. C'est le jeu qui les dessine : elles ne se décalent pas, et le sélecteur de la carte les prend comme les siennes. Réglage « Mini-carte » sur « Repères du jeu (icônes du mod) ». Vous pouvez changer de thème en pleine partie ; `vise_icons=0` dans le `.ini` garde les icônes du jeu. La petite fiche du jeu sur un repère du mod donne le nom de l'objet (`blip_names=0` : « Pick-up », le texte du jeu).
- **Ou les icônes du mod** (1.27) : réglage « Mini-carte » sur « Icônes du mod ». Les repères du jeu disparaissent et le mod dessine ses propres icônes, dans le thème choisi, qui tournent et zooment avec la mini-carte. Réglez aussi « Taille de la mini-carte du jeu » comme dans le jeu (Paramètres > Interface > Taille de la mini-carte) : Par défaut ou Grande. **Expérimental** : les icônes suivent le mouvement de la mini-carte quand on tourne la caméra, mais un léger décalage reste possible ; si elles se décalent trop chez vous, repassez sur « Repères du jeu ».

<br clear="right">

<details>
<summary><b>Les icônes de la mini-carte, famille par famille</b></summary>

| Famille | Icône |
|---|---|
| Variantes d'armes | pistolet |
| Braquages, distributeurs remorquables | billets |
| Coffres-forts | cadenas |
| Contacts | personnage |
| Labos Kitty Litter | emoji caca |
| Bijouteries | diamant |
| Doublons d'or, trésors de Kenton | visage « argent » |
| Épaves | bateau |
| Véhicules, sauts acrobatiques, passages sous un pont, courses | voiture |
| Drones, base jumps, vols sur la tranche | avion |
| Stands de tir, Ammu-Nation | emoji pistolet |
| Boîtes de nuit | fête |
| Opérations illégales | tête de mort |
| Cartes à collectionner | étoile |
| Météorites | feu |
| Lieux WAiNK, découvertes sous-marines | appareil photo |
| Art urbain AHOL | yeux |
| Flamants | cœur |
| Style : montres, vêtements, looks de magazine | lunettes de soleil |

</details>

<p align="center">
  <img src="docs/images/fiche-jeu-vise.webp" alt="Fiche du jeu sur un repère d'arme posé par le mod : Nipper .38 Zodiaque" width="80%">
  <br><sub>Sous VISE, les repères du jeu prennent les icônes du mod, et la fiche du jeu donne le nom de l'arme (ici « Nipper .38 Zodiaque »).</sub>
</p>

<p align="center">
  <img src="docs/images/manette-fiche.webp" alt="Sélecteur de la manette sur une carte à collectionner, avec la fiche du mod et celle du jeu" width="100%">
  <br><sub>À la manette : le sélecteur sur une carte à collectionner ouvre la fiche du mod (à droite) et celle du jeu (« Pick-up »).</sub>
</p>

### Ce qui se coche tout seul

Selon la famille, le jeu dit quel objet est trouvé, seulement qu'un objet l'a été, ou rien du tout. Le comportement dépend donc de la famille. En bref :

- **Tout seul, même ce que vous aviez trouvé avant le mod** : cartes, flamants, boîtes à livres, doublons, armes uniques, opérations illégales, cascades, braquages, drones, défis de course, stands de tir, lieux WAiNK, découvertes sous-marines, paniers de basket, presque tout l'art urbain, les styles et les tatouages de magazine, labos, véhicules de Moses et de Randy.
- **Tout seul, mais seulement à partir de maintenant** : magazines, livres et BD, montres, météorites, base jumps, méditation, distributeurs remorquables, véhicules remarquables (au scan), véhicules rares (en montant dedans).
- **À la main** : distributeurs ordinaires, contacts, véhicules remarquables et le reste.

Il y a des exceptions, données dans le tableau.

<details>
<summary><b>Voir le tableau, famille par famille</b></summary>

| Famille | Déjà ramassé avant le mod | Ramassé ensuite |
|---|---|---|
| Cartes à collectionner, flamants, boîtes à livres, doublons d'or, 46 des 100 paniers de basket | ✅ au chargement de la partie | ✅ tout seul |
| Épaves de Kenton et leurs trésors | ✅ en bloc, quand tous les trésors d'une épave sont trouvés | ✅ en bloc |
| Opérations illégales (40) et leurs coffres-forts (40) | ✅ pour les lieux que le jeu déclare nettoyés | ✅ tout seul |
| Variantes d'armes uniques (98) | ✅ quand l'arme est dans l'inventaire de Jason ou de Lucia | ✅ à l'obtention |
| Magazines, livres et BD | ✋ à la main | ✅ par le compteur du jeu, le plus proche dans un rayon de 60 m |
| Lieux WAiNK, découvertes sous-marines, paniers de basket, styles de Jason ; presque tous : art urbain AHOL (103 sur 112), styles de Lucia (13 sur 15), tatouages (13 sur 17) | ✅ au chargement de la partie | ✅ tout seul |
| Le reste de ces familles, montres, météorites, objets sans nom | ✋ à la main, sauf : montres toutes trouvées, quatre séries de cartes complètes et objet déjà reconnu une fois par le mod | ✅ le plus proche dans un rayon de 60 m |
| Cascades : sauts acrobatiques, passages sous un pont, vols sur la tranche (372) | ✅ au chargement de la partie | ✅ tout seul |
| Base jumps (25) | ✋ à la main, sauf tous faits | ✅ le départ le plus proche sur le trajet des deux dernières minutes |
| Points de méditation | ✋ à la main | ✅ le plus proche dans un rayon de 60 m |
| Braquages : supérettes, magasins d'alcool, fast-foods, bijouteries, prêteurs sur gage, banques, prêts sur salaire (168 lieux) | ✅ au chargement, dès qu'un lieu a été braqué une fois | ✅ tout seul |
| Drones Top Fun (42 parcours) | ✅ au chargement, dès qu'un parcours a été terminé | ✅ tout seul |
| Défis de course (13) | ✅ au chargement, dès le bronze | ✅ tout seul |
| Stands de tir (12) | ✅ au chargement, quand tous les niveaux du stand ont au moins le bronze | ✅ tout seul |
| Courses (40) | ✅ par circuit entier, quand toutes ses courses sont gagnées | ✅ par circuit entier |
| Distributeurs remorquables (127) | ✋ à la main | ✅ celui que vous venez d'arracher |
| Labos (20), véhicules de Moses (7) et de Randy (9) | ✅ au chargement de la partie | ✅ tout seul |
| En partie : missions secondaires, rencontres de rue, abonnements des salles de sport, mini-golf, billard, bornes d'arcade, épaves de Wyman | ✅ au chargement, pour ceux que le jeu déclare faits | ✅ tout seul |
| Véhicules remarquables (237) | ✋ à la main : le jeu ne donne que leur nombre | ✅ celui que vous venez de scanner |
| Véhicules rares (11) | ✋ à la main : le jeu n'en garde rien | ✅ quand vous montez dedans, à l'endroit de son marqueur |
| Coffres jaunes (1 411) | ✅ au chargement, pour ceux que le jeu garde en mémoire ; ✋ à la main pour les plus anciens, qu'il oublie | ✅ tout seul, sauf deux marqueurs imprécis |
| Conteneurs (133) et caisses (277) SCOOP | ✅ au chargement, pour ceux que le jeu garde en mémoire | ✅ tout seul |
| Distributeurs ordinaires, contacts | ✋ à la main | ✋ à la main |
| Véhicules remarquables, le reste | ✋ à la main | ✋ à la main |

</details>

<details>
<summary><b>À savoir : délai, armes, titres en plusieurs exemplaires…</b></summary>

- **Délai** : comptez de quelques secondes à une minute entre le ramassage et le cochage. Restez à proximité : le cochage par proximité prend le marqueur le plus proche de vous.
- **Un titre, plusieurs emplacements** : un magazine, un livre ou une BD peut figurer à plusieurs endroits de la carte, mais le jeu ne compte qu'un exemplaire par titre. Les autres emplacements d'un titre déjà trouvé sont à cocher à la main.
- **Armes** : une arme seulement visible en boutique n'est pas cochée, il faut la posséder. Les armes de Jason et celles de Lucia sont lues, quel que soit le personnage joué.
- Un point décoché à la main alors que le jeu le déclare trouvé sera recoché.
- **Le mod apprend** : quand il coche un objet par proximité (à 25 m au plus), il retient quel code du jeu correspond à quel marqueur, dans `LeonidaMap\learned_items.txt`. Au chargement suivant, cet objet est coché directement, même si la progression a été perdue. Une ligne fausse peut être supprimée.

</details>

### Réglages utiles

<details>
<summary><b>Voir les réglages et leurs clés</b></summary>

Tout se règle dans le menu (`N`, onglet Réglages). Les réglages sont enregistrés dans `LeonidaMap\LeonidaNativeMap.ini` :

| Réglage du menu | Clé du fichier | Valeurs |
|---|---|---|
| Langue de l'interface | `ui_language` | `fr`, `en`, `de`, `ru`, `zh`, `es`, `pt-BR`, `it`, `pl`, `ar` |
| Thème des icônes et du menu | `icon_style` | `neon` (par défaut), `arcade`, `stickers`, `ember` |
| Icônes | `icon_set` | `theme` (par défaut), `game`, `dots`, `dark` |
| Suivi de collecte sur la carte | `show_tracker` | `1` / `0` |
| Synchronisation avec le jeu | `game_sync` | `1` (par défaut) / `0` |
| Son quand un point est collecté | `collect_sound` | `1` (par défaut) / `0` |
| Relevés (photo et position des objets ramassés, sur votre PC) | `surveys`, `photo_key` | `0` (par défaut) / `1` ; touche `none` par défaut |
| Prévenir des nouvelles versions | `update_check` | `1` / `0` (par défaut : non, tant que vous n'avez pas accepté) |
| Marqueurs en pause (VISE 1.0 ou plus récent) | `pause_map_renderer` | `overlay` (calque, par défaut), `game` (dessinés par le jeu) |
| Marqueurs au-delà de la limite du jeu | `pause_map_overflow` | `overlay` (calque, par défaut), `hide` (masqués) |
| Mini-carte | `minimap_mode` | `game` (repères du jeu, par défaut), `mod` (icônes du mod), `off` |
| Repères sur la mini-carte | `minimap_blips` | `0` (par défaut), `5`, `10`, `20` |
| Taille de la mini-carte du jeu | `minimap_size` | `normal` (par défaut), `large` |
| Délai de la mini-carte (déplacement, rotation) | `minimap_delay_ms`, `minimap_turn_delay_ms` | ms ; de 0 à 150 et de -100 à 150 ; `40` et `0` par défaut ; en jeu Ctrl+`[` `]` et Ctrl+Maj+`[` `]` |
| *(fichier seulement)* mouvement de la mini-carte quand on tourne | `minimap_sway` | décalage pour une rotation à fond, en hauteurs d'écran : `-0.0188 0.007` ; `0 0` le coupe |
| *(fichier seulement)* place de la flèche du joueur dans le cadre | `minimap_anchor` | de 0 à 1 du cadre : `0.5 0.755` |
| *(fichier seulement)* cadre de la mini-carte réglé à la main | `minimap_rect_x`, `_y`, `_w`, `_h` | de 0 à 1 de la fenêtre ; absent : calculé d'après `minimap_size` et la hauteur de l'écran |
| Pâlir les icônes à l'arrêt | `pin_rest` | secondes : `0` (jamais), `0.5`, `1` (par défaut), `2` |
| *(fichier seulement)* rayon des repères | `minimap_blip_range` | en mètres, `300` par défaut |
| Taille de l'interface | `ui_scale` | de `0.8` à `1.5`, `1` par défaut |
| Taille des icônes | `icon_scale` | de `0.5` à `2`, `1` par défaut |
| Opacité des icônes | `overlay_opacity` | de `0.3` à `1`, `0.94` par défaut |
| *(fichier seulement)* opacité du menu | `menu_opacity` | de `0.4` à `1`, `0.94` par défaut |
| *(fichier seulement)* taille des icônes du mod sur la mini-carte | `minimap_icon_scale` | de `0.4` à `2`, `0.78` par défaut |
| Délai de synchronisation automatique, délai fixe | `auto_sync`, `sync_delay_ms` | `1` / `0` ; ms de -50 à 150, `40` par défaut ; sur la carte `[` `]` |
| Touches | `menu_key`, `overlay_toggle_key`, `quick_collect_key`, `quick_teleport_key`, `quick_source_key` | `N`, `O`, `C` (`T` sous PengVIn), `G`, `TAB` par défaut ; `none` pour aucune |
| Quartiers sur la carte | `show_districts` | `1` (par défaut) / `0` |
| *(fichier seulement)* image copiée dans la fenêtre, comme sous Wine | `overlay_copy` | `1` toujours / `0` jamais pour ReShade ; sans la ligne (par défaut), seulement avec ReShade |

Les icônes de la mini-carte se changent dans `LeonidaMap\data\minimap_icons.txt`, une ligne par famille.

</details>

### Problèmes connus

- **L'écran devient noir quand j'ouvre la carte** : une autre fenêtre (Discord, une notification…) est passée devant le jeu. Un clic ou Alt+Tab le fait revenir ; fermer Discord pendant la partie règle le problème. Ce n'est pas le mod.
- **Un objet ramassé ne se coche pas** : vérifiez sa famille dans le tableau ci-dessus. Pour un magazine, un livre ou une BD, l'emplacement est peut-être un autre exemplaire d'un titre déjà trouvé.
- **Une touche fait deux choses à la fois avec [TrueKeys](https://github.com/FiveNine/truekeys)** : `N` et `C` servent aux deux mods, et le mod vous le rappelle une fois. Choisissez d'autres touches dans le menu, onglet Réglages (par exemple `F9` et `K`).
- **Sous Linux (Proton)** : depuis la 1.26, la carte et le menu du mod devraient s'afficher. Il y manque une partie de Windows (DirectComposition), et le mod passe alors tout seul par une copie de son image, comme ViceHook. Pas encore confirmé sous Linux : dites-nous si ça marche ([signalement 8](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/8)). Le suivi de la progression et les repères de la mini-carte (`minimap_blips=10` dans `LeonidaMap\LeonidaNativeMap.ini`, jeu fermé) y marchent déjà.
- **Rien ne s'affiche** : vérifiez la ligne `Initializing LeonidaNativeMap` dans `mods\ViceHook.log` et le build du jeu (`1794606036` uniquement).
- **Sous PengVIn (Linux natif)** : une version expérimentale du mod pour PengVIn se compile depuis les mêmes sources (`native-overlay/leonida-map-tracker/build.sh`). Copiez `native-overlay/leonida-map-tracker/dist/leonida-map-tracker` dans le dossier des mods de PengVIn et activez le mod dans l'onglet **Mods** du lanceur ; son dossier `LeonidaMap` (réglages, progression) est alors `.pengvin/data/leonida-map-tracker/LeonidaMap` dans ce dossier. Elle marche en jeu chez des joueurs ; nous ne la testons nous-mêmes que sans le jeu : dites-nous si quelque chose ne va pas. Voir [native-overlay/leonida-map-tracker/README.md](native-overlay/leonida-map-tracker/README.md).

### Compatibilité

| | |
|---|---|
| Jeu | build `1794606036` (Xbox Series 1.0.2.1) uniquement |
| Environnement | VODKA avec ViceHook 0.10.0 ou 0.3.3, ou **VISE 0.9.1 (conseillé)** (testés). Devrait aussi fonctionner sur les autres ports qui ont cette version du jeu et ViceHook, mais ce n'est pas testé : [dites-nous si c'est le cas](https://github.com/dimouch-design/Leonida-Map-Tracker/issues). PengVIn (Linux natif) : version expérimentale, essayée en jeu par des joueurs |
| Contrôles | clavier et souris ; manette pour parcourir la carte et pour le menu en jeu |
| Autres mods | utilisé avec Kerosene et Dispatch Life sans conflit constaté ; touches communes avec TrueKeys (voir ci-dessus). Liste ci-dessous |

Sur un autre build, l'affichage sur la carte, la synchronisation et les repères se désactivent. Testé sur une seule machine.

#### Mods testés ensemble

Ils ont tourné avec la carte dans la même partie, sans erreur dans le journal de VISE (28 décembre 2026, carte 1.48). Cliquez sur un nom pour ouvrir la page du mod.

| Mod | Version testée | À quoi il sert |
|---|---|---|
| [Vodka Continued](https://git.gtahub.st/ClemEsBot1/vodka-continued) | 1.1.3 | Lance le jeu |
| [VISE](https://github.com/letilav0/VISE) | 1.2.0 | Fait fonctionner les autres mods |
| [Kerosene](https://github.com/ACDevkit/Kerosene) | 0.15.0-alpha | Menu d'options et de triche |
| [Vice Living](https://github.com/pictoe/vice-living) | 1.21 | Maisons, voitures et commerces à acheter depuis le téléphone |
| [Native First Person](https://github.com/0xAuro/NativeFirstPerson) | 0.6.0 | Première personne à la manette |
| [Meritline](https://github.com/iamdopamine/Meritline) | 1.8.1 | Succès affichés en jeu |
| [GTA VI Spotify Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) | 0.3.4 | Spotify comme station sur la roue des radios |

VISE : 1.2.0 conseillée. Avec la 1.0.1, nous avions une saccade toutes les 2 à 3 secondes ([signalement 523](https://github.com/letilav0/VISE/issues/523)) ; elle a disparu avec la 1.2.0, essayée sur une seule machine. La 0.9.10 fonctionne aussi. Windows Defender signale `vise-luau.asi` chez certains joueurs ([signalement 545](https://github.com/letilav0/VISE/issues/545)) ; chez nous, il n'a rien trouvé.

[Réglages à respecter pour éviter les conflits](docs/MODS-COMPATIBLES.md#français)

### Vie privée et sécurité

- **Internet** : seulement si vous acceptez d'être prévenu des nouvelles versions (question posée par le guide, réglage `update_check`). Le mod consulte alors sa page GitHub une fois par lancement ; il n'envoie rien sur vous ni sur votre partie, mais GitHub voit votre adresse IP, comme tout site. Il ne télécharge et n'installe rien. Sinon, il ne se connecte à rien. Il n'ouvre aucun port réseau.
- Il lit la mémoire du jeu sans la modifier, pose et retire ses propres repères de carte, et pose au jeu des questions en lecture seule pour savoir ce qui est trouvé.
- Il n'écrit que dans son dossier `LeonidaMap` (réglages, progression, journaux).

### Aller plus loin

- [CHANGELOG.md](CHANGELOG.md) : le détail de chaque version.
- [TRADUIRE.md](TRADUIRE.md) : ajouter une langue.
- [LISEZMOI-FR.md](LISEZMOI-FR.md) : la documentation technique (fonctionnement, compilation, tests, scripts, outils de recherche).

---

## English

A `.asi` plugin that puts collectibles and points of interest **on the game's own map**, pause map and minimap alike, and **ticks much of what you find by itself**.

<p align="center">
  <img src="docs/images/carte-fiche-suivi.webp" alt="The game's map with the mod's icons, the search, an item's card with Route and Tour, and the collection tracker" width="100%">
  <br><sub>The game's map in 1.33 (Stickers theme, under VISE): the menu's search, an item's card with its Route and Tour buttons, and the collection tracker (interface in French here, also in English).</sub>
</p>

- 🗺️ **7,700+ markers** on the pause map, each with a detailed card, with the mouse or the controller.
- ✅ **Automatic ticking**: the mod asks the game what you have found, for many items even before you installed it.
- 💯 **Your way to 100%**: what the game counts, goal by goal, and what you have left to do.
- 📊 **Your stats**: 50 figures kept by the game, for the whole save or this session, and your records.
- ⭐ **A hundred stars to earn**: 33 badges of the mod's own, plus a hidden one. What you have already done counts.
- 📍 **Minimap**: the nearest missing items, shown with the game's own blips or the mod's icons (turn it on in the menu).
- 🔎 **Filters, search, presets** and teleport, from a menu inside the game.
- 🧭 **Route and tour**: the game's GPS to the nearest item, or a tour of the 10 nearest ones, one stop after another.
- 🎮 **Controller menu while playing** (R3 + ↓): route, tour, teleport, categories and display, without letting go of the controller.
- 🏙️ **Progress by district**: 29 districts, how far along each one is, and a tour of what is left in it.
- 🙈 **Search circle**: no spoilers, each missing item is only shown in a circle of 25 to 150 m.
- 🌍 **English, French, German, Russian, Chinese, Arabic**, menus and marker cards also in **Spanish, Brazilian Portuguese, Italian and Polish** (machine translation, proofreading welcome), and [your language](TRADUIRE.md#translating-leonida-map-tracker) if you want to add it: each one is a plain text file.

**Jump to**: [Installation](#installation-1) · [Keys](#keys) · [Features](#features) · [What gets ticked automatically](#what-gets-ticked-automatically) · [Known issues](#known-issues)

### Installation

**Requirements**: the game running under VODKA with **ViceHook** installed (`ViceHook.dll` in a `mods` folder).

**Recommended for the best experience: [VISE](https://github.com/letilav0/VISE)** instead of ViceHook alone. VISE runs ViceHook mods (it has its own ViceHook), and under VISE the game's blips show the mod's own icons, in colour, on the minimap and on the pause map, with no drift. Copy `LeonidaNativeMap.asi` and `LeonidaMap` into `plugins` instead of `mods`. ViceHook alone is still supported: it can't show those icons on the pause map yet ([reported](https://github.com/0x000NULL/vicehook/issues/86)), and the mod will use it as soon as it can. Tested with VISE 0.9.1 under VODKA 0.8.1.

**Other ports**: it should also work on those that run the same game build (`1794606036`) with ViceHook, but this is not tested. [Tell us if it does](https://github.com/dimouch-design/Leonida-Map-Tracker/issues).

**No `ViceHook.dll`?** It is a separate program, not included in our archive:

- **Download it**: `ViceHook-<version>-windows-x64.zip` from the [official ViceHook page](https://github.com/0x000NULL/vicehook/releases/latest) (*Assets* section).
- **Install it**: with the game closed, extract the archive and run `install.bat`. It finds the `mods` folder and puts `ViceHook.dll` there.
- **Version**: the mod is tested with ViceHook 0.10.0 (official release) and 0.3.3 (the copy shipped with Kerosene 0.11).

1. **Close the game.**
2. **Download** the `Leonida-Map-Tracker-<version>.zip` file of the latest version from the [Releases](https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest) page (*Assets* section).
3. **Extract** the archive.
4. **Open the game's `mods` folder**: the one holding `ViceHook.dll`, usually `<VODKA folder>\mods`.
5. **Copy into it** both items of the archive's `mods` folder: `LeonidaNativeMap.asi` and the `LeonidaMap` folder.
6. **Start the game**, load a save and **open the map**. `N` opens the menu.

<details>
<summary><b>Updating, checking, uninstalling, VISE</b></summary>

- **With VISE** (recommended): copy the same items into the `plugins` folder instead of `mods`. The log is then `vise.log`, beside `vodka.exe`, where the mod's lines start with `[ViceHook] [LeonidaMap]`. Tested with VISE 0.9.1.
- **Check that it works**: `mods\ViceHook.log` must contain a line `Initializing LeonidaNativeMap v1.55`.
- **Updating**: with the game closed, replace `LeonidaNativeMap.asi` and the `data` and `icons` folders (copy back afterwards into `data\lang` a language of your own not yet part of the mod). Keep `LeonidaNativeMap.ini`, `filters.txt`, `presets.txt`, `progress.json`, `stats.json` and `learned_items.txt`: they hold your settings, filters and presets, progress and the matches learnt in game.
- **One map mod at a time**: remove `LeonidaMap.asi` (original edition) if present, and any older copy of this mod kept under another `.asi` name: it would be loaded too.
- **Your progress** is in `LeonidaMap\progress.json`, with a backup beside it (`progress.json.bak`). To start again from zero, delete both with the game closed. The `LeonidaMap\backups` folder also keeps one copy per day played (the last five): to go back to one, **Settings > Game Sync > Restore My Progress** (two clicks on the copy). The progress it replaces stays in that list. By hand, with the game closed: copy it over `progress.json`.
- **New game or an older save**: **Settings > Game Sync > Resync to the Loaded Save** (two clicks) reads again what the game knows about the loaded save and unticks what that save has not found. Weapon kits and what the game only gives as a number (standout vehicles, ATMs) stay ticked. The state before stays under **Restore My Progress**.
- **Uninstalling**: delete `LeonidaNativeMap.asi` and the `LeonidaMap` folder.

</details>

### Keys

| Key | Action |
|---|---|
| `N` | Open or close the menu |
| `O` | Show or hide the mod's icons on the map |
| `C` (`T` on PengVIn) | Mark the hovered point as collected |
| `G` | Teleport to the hovered point |
| `U` | Route: while playing, to the nearest item left in your filters; on the map, to the hovered point (again: clears it). The next one is picked after each find |
| `Shift` + `U` | Tour: the 10 nearest items (of your filters while playing, of the hovered point's category on the map), one stop after another |
| *(your choice)* | On the map: hide or show the found markers. No key at first, choose one in Settings > Keys |
| R3 + ↓ (controller) | While playing: open or close the controller menu |
| `[` / `]` | Map sync delay (±5 ms); while playing, with Ctrl, the minimap's when it shows the mod's icons. They are the two keys to the right of P, whatever the keyboard calls them |

**To change a key**: menu, Settings tab, Keys section, click the line, then press the new key (Backspace: no key).

If the icons lag behind or run ahead while the map moves, try **Automatic Sync Delay** in the settings.

### Features

- **Icons drawn for the mod**, one per family of items, in **four themes**: Neon, Arcade, Stickers and Ember. The menu, the cards and the collection tracker take the same look. Change the theme with one click, at the top of the settings.
- **Pick the icons apart from the theme**: the "Icons" setting has the theme's own, "As the game" (like the places of the game), "Dots" (round, in full colour) or "Dark".
- **Setup guide** the first time you open the map: language, markers, your first filter, minimap, sound… It can be opened again from the settings.
- **On the pause map**: 7,700+ markers at the right place, ultrawide included, no flicker while panning: MapGenie's, completed with what only Gamersky had (645 markers: random events, easter eggs, missions… hidden at first), and 1,411 yellow boxes, 133 SCOOP containers, 277 SCOOP crates, 321 safes with their code when it is known, 519 street encounters and other places, off at first. A detailed card on hover (title, location, distance, **what there is to do there**, collected or not), **with the mouse or the controller's map selector**. With the controller, **hold Y/△** on the card's item to mark it found, **hold X/□** to teleport there (away from the game's icons, X also adds a game marker: a short press on X removes it). Menu (`N`) in six pages, **Home**, **Map**, **Progress**, **Stats**, **Badges** and **Settings**, with filters (**kept from one session to the next**), **your own filter presets** (up to 8 named selections, one click to switch), search and settings; teleport (`G`) and manual marking (`C`).
<p align="center">
  <img src="docs/images/themes.webp" alt="The mod's menu in its four themes: Neon, Arcade, Stickers and Ember" width="100%">
  <br><sub>The menu in its four themes: Neon, Arcade, Stickers and Ember (drawn by the mod outside the game, with example figures).</sub>
</p>

- **Surveys (off by default)**: turn on Settings > Game Sync > "Surveys (photo and position of finds)" and, for each item you pick up, the mod keeps a few pictures of the game and your position. The card then shows them, and the marker moves to where the item really was. Everything stays on your PC, in `LeonidaMap\releves`: nothing is sent. Pictures need Windows 11; on Windows 10 and PengVIn, positions only. "Edit the note", in the card, rewrites its text with your own note.
- **Share your photos**: the "Share" button of the card makes a copy that you can send for the mod. [How to](PHOTOS.md#share-a-photo-for-the-marker-cards).
- **Photos delivered with the mod**: 36 cards already show the place. Your own photo comes first.
- **Route and tour**: `U` sets the game's destination, with its GPS route, on the nearest item left in your filters (on the map: on the hovered point); once it is found, the destination moves to the nearest one left of its category. `Shift` + `U` starts a tour of the 10 nearest items (5 to 20), each stop the nearest of those left; the destination moves on by itself when the item is found, or when you have been close and walked away. Both also start from the card, menu open ("➜ Route" and "⟳ Tour"). With VISE 0.9.8 or newer, routes and tours get a route of their own, drawn like a mission's: your destination stays yours and both show side by side (`route_slot=0` in the `.ini`: as before).
- **Controller menu**: R3 + D-pad down while playing (not on the pause map) opens a small menu: your progress, the nearest item (or the tour's stop) and how many are left within 200 m; route, tour and teleport to the nearest, for all your filters or one category; tour length; search circle; mark as found; and a **Display** section (icons on the map, the minimap's mode down to "None", found items shown or hidden). Up and down to choose, left and right to change, A/✕ to confirm, B/○ to quit. While it is open its buttons are taken from the game; in a car, driving stays with the game. The shortcut can be changed in the settings (Keys section); `pad_menu=0` in the `.ini` turns it off.
- On Windows, if the pause map freezes with a virtual controller, set `playstation_hid=0` under `[overlay]` in `LeonidaNativeMap.ini`. This skips direct DualShock 4 and DualSense detection, which is on by default. XInput and ViceHook still work.
- **Progress by district**: on the Progress page, "By district" sorts what is on the map into 29 districts, with how far along each one is and what is left. A click shows only what is left there and offers a tour of it; a second click gives your filters back. On the big map seen from far, each district has its name and percentage ("Districts on the map" setting, `show_districts`). With a controller: the "District" line of the in-game menu. MapGenie's markers only; an item near a border may be in the district next door, `data/districts.txt` sets it right.
- **Search circle (no spoilers)**: the "Search circle" setting (On the map section, or the controller menu): 25, 50, 100 or 150 m. Each item not found yet is only shown as a circle that holds it, always the same one; the item is never in its middle. Routes, tours, teleports and the minimap go to the circle; the card hides the guide's text. Stuck? "Show the exact spot", in the card or the controller menu.

<p align="center">
  <img src="docs/images/itineraire.webp" alt="The game's destination set by the mod on a bucket 83 m away, a game blip with the mod's icon" width="70%">
  <br><sub>A tour started from the card: the game's destination is on the nearest bucket (83 m). Under VISE, the blip wears the mod's icon.</sub>
</p>

- **Your way to 100%**: the menu's **Progress** page shows the total given by the game and its **35 goals** (story, robberies, flamingos, stunts, animals…), the nearest to done first. "To tick" means the game counts more than what is ticked on the map. Click a goal to see only what is left of it, click it again to get your filters back; **➜** sets a route to the nearest one. The **100%** button of the Map page shows only the categories that count. Some goals have no marker on the map (money, animals, scanned vehicles, challenges…).
- **Stats**: 50 figures the game keeps itself (longest wheelie, bullets fired, distances, money earned, stars lost…), for the whole save or this session. The mod only reads them.
- **Badges**: 33 badges of three stars and a hidden one, 100 stars in all. They are the mod's own, not the game's achievements. What you have already done counts from the first launch. A message when you open the map tells you about a new star or a record beaten (Settings > Most used to turn it off). Items picked up per day are counted since 1.55. All kept on your PC, in `LeonidaMap\stats.json`.
- **Collection tracker**: a panel showing what is left, group by group, with progress bars. Drag it with the mouse while the menu is open.
- **Game sync**: the mod asks the game itself what you have found, with no other plugin. What the game reports as found is ticked, with a short sound while you play (can be switched off); the mod never unticks anything.
- **Minimap blips**: the game itself shows the **5, 10 or 20 nearest uncollected items** on its minimap (within 300 m), with **one icon per family** taken from the game's own icons (pistol for weapons, cash for robberies, padlock for safes, plane for drones and base jumps, diamond for jewelry stores, star for cards, fire for meteorites, camera for WAiNK spots, eyes for street art, heart for flamingos, sunglasses for the Style family (watches, clothes, magazine looks), skull for illegal operations, and more). On the pause map, the game's card shows the **weapon's name** for weapon variants and "Pick-up" for the rest. "Minimap blips" setting in the menu, **off by default**.
- **With VISE (recommended)**: the game's blips show the mod's own icons, in your theme, on the minimap and on the pause map. The game draws them itself: they don't drift, and the map's cursor picks them like its own. Set "Minimap" to "Game blips (mod icons)". You can change theme while playing; `vise_icons=0` in the `.ini` keeps the game's icons. The game's own card on one of the mod's blips shows the item's name (`blip_names=0`: "Pick-up", the game's text).
- **Or the mod's own icons** (1.27): set "Minimap" to "Mod icons". The game's blips go and the mod draws its own icons, in your theme, turning and zooming with the minimap. Also set "Game's minimap size" as in the game (Settings > Interface > Minimap size): Default or Large. **Experimental**: the icons follow the minimap as it moves while the camera turns, but a slight offset can remain; if they drift too much for you, go back to "Game blips".

<p align="center">
  <img src="docs/images/menu-en.webp" alt="Four pages of the menu: Home, Progress, Stats and Badges" width="100%">
  <br><sub>Four pages of the menu: Home, Progress, Stats and Badges. The mod's menu drawn outside the game, with example figures.</sub>
</p>

<p align="center">
  <img src="docs/images/mini-carte.webp" alt="The game's minimap with the blips of nearby items, drawn with the mod's icons under VISE" width="460">
  <br><sub>The nearest missing items on the game's minimap, with the mod's icons under VISE.</sub>
</p>

<p align="center">
  <img src="docs/images/fiche-jeu-vise.webp" alt="The game's card on a weapon blip set by the mod: Nipper .38 Zodiaque" width="80%">
  <br><sub>Under VISE, the game's card on a weapon blip gives the weapon's name.</sub>
</p>

### What gets ticked automatically

Depending on the family, the game says which item was found, only that one was, or nothing at all. In short:

- **By itself, even what you found before the mod**: cards, flamingos, book swaps, doubloons, unique weapons, illegal operations, stunts, robberies, drones, race challenges, shooting ranges, WAiNK spots, underwater discoveries, basketball hoops, nearly all the street art, magazine styles and tattoos, labs, Moses' and Randy's vehicles.
- **By itself, but only from now on**: magazines, books and comics, watches, meteorites, base jumps, meditation, towable ATMs, standout vehicles (when scanned), rare vehicles (when you get in).
- **By hand**: ordinary ATMs, contacts, standout vehicles and the rest.

There are exceptions, given in the table.

<details>
<summary><b>See the table, family by family</b></summary>

| Family | Collected before the mod | Collected afterwards |
|---|---|---|
| Collectible cards, flamingos, book swaps, gold doubloons, 46 of the 100 basketball hoops | ✅ when the save loads | ✅ automatically |
| Kenton's wrecks and treasures | ✅ as a block, once all of a wreck's treasures are found | ✅ as a block |
| Illegal operations (40) and their safes (40) | ✅ for the locations the game reports as cleared | ✅ automatically |
| Unique weapon variants (98) | ✅ when the weapon is in Jason's or Lucia's inventory | ✅ when obtained |
| Magazines, books and comics | ✋ by hand | ✅ through the game's counter, nearest one within 60 m |
| WAiNK spots, underwater discoveries, basketball hoops, Jason's styles; nearly all of: AHOL street art (103 of 112), Lucia's styles (13 of 15), tattoos (13 of 17) | ✅ when the save loads | ✅ by itself |
| The rest of those families, watches, meteorites, unnamed items | ✋ by hand, except: every watch found, four complete card series, and items the mod has already recognised once | ✅ nearest one within 60 m |
| Stunts: stunt jumps, under the bridge, knife flights (372) | ✅ when the save loads | ✅ automatically |
| Base jumps (25) | ✋ by hand, unless all done | ✅ nearest take-off along the last two minutes' path |
| Meditation spots | ✋ by hand | ✅ nearest one within 60 m |
| Robberies: convenience and liquor stores, fast food, jewelers, pawn shops, banks, payday loans (168 locations) | ✅ when the save loads, once a location has been robbed | ✅ automatically |
| Top Fun drones (42 routes) | ✅ when the save loads, once a route has been finished | ✅ automatically |
| Race challenges (13) | ✅ when the save loads, from bronze up | ✅ automatically |
| Shooting ranges (12) | ✅ when the save loads, once every course of the range has at least bronze | ✅ automatically |
| Races (40) | ✅ a whole circuit at once, when all its races are won | ✅ a whole circuit at once |
| Towable ATMs (127) | ✋ by hand | ✅ the one you have just pulled out |
| Labs (20), Moses' (7) and Randy's (9) vehicles | ✅ when the save loads | ✅ automatically |
| In part: side missions, street encounters, gym memberships, mini-golf, pool, arcade machines, Wyman's Untowables | ✅ when the save loads, for those the game reports as done | ✅ automatically |
| Standout vehicles (237) | ✋ by hand: the game only gives their number | ✅ the one you have just scanned |
| Rare vehicles (11) | ✋ by hand: the game keeps no record of them | ✅ when you get into one, at its marker |
| Yellow boxes (1,411) | ✅ at load, for those the game still remembers; ✋ by hand for the oldest, which it forgets | ✅ by itself, except two imprecise markers |
| SCOOP containers (133) and crates (277) | ✅ at load, for those the game still remembers | ✅ by itself |
| Ordinary ATMs, contacts | ✋ by hand | ✋ by hand |
| Standout vehicles, the rest | ✋ by hand | ✋ by hand |

</details>

Allow a few seconds to a minute after a pickup, and stay close: proximity ticking takes the marker nearest to you. A magazine, book or comic title may appear at several places on the map, but the game counts one copy per title. When the mod ticks an item by proximity (within 25 m), it remembers which game id matches which marker in `LeonidaMap\learned_items.txt`, so that item is ticked straight away at the next load.

### Known issues

- **The screen turns black when opening the map**: another window (Discord, a notification…) came in front of the game. Click or Alt+Tab brings it back; closing Discord while playing fixes it. Not caused by the mod.
- **One key does two things with [TrueKeys](https://github.com/FiveNine/truekeys)**: `N` and `C` are used by both mods, and the mod tells you once. Pick other keys in the menu, Settings tab (for example `F9` and `K`).
- **On Linux (Proton)**: since 1.26 the mod's map and menu should show. A part of Windows (DirectComposition) is missing there, so the mod copies its picture to a plain window instead, as ViceHook does. Not confirmed on Linux yet: tell us whether it works ([issue 8](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/8)). Progress tracking and the minimap blips (`minimap_blips=10` in `LeonidaMap\LeonidaNativeMap.ini`, with the game closed) already work there.
- **Nothing shows up**: check for the `Initializing LeonidaNativeMap` line in `mods\ViceHook.log` and the game build (`1794606036` only).
- **On PengVIn (native Linux)**: an experimental build of the mod for PengVIn is made from the same sources (`native-overlay/leonida-map-tracker/build.sh`). Copy `native-overlay/leonida-map-tracker/dist/leonida-map-tracker` into PengVIn's mods folder and turn the mod on in the launcher's **Mods** tab; its `LeonidaMap` folder (settings, progress) is then `.pengvin/data/leonida-map-tracker/LeonidaMap` in that folder. It works in the game for players who tried it; we only test it without the game ourselves: tell us if something goes wrong. See [native-overlay/leonida-map-tracker/README.md](native-overlay/leonida-map-tracker/README.md).

### Compatibility

| | |
|---|---|
| Game | build `1794606036` (Xbox Series 1.0.2.1) only |
| Environment | VODKA with ViceHook 0.10.0 or 0.3.3, or **VISE 0.9.1 (recommended)** (tested). Other ports with this build and ViceHook should work, [tell us if they do](https://github.com/dimouch-design/Leonida-Map-Tracker/issues). PengVIn (native Linux): experimental build, tried in the game by players |
| Controls | keyboard and mouse; controller to browse the map and for the in-game menu |
| Other mods | used with Kerosene and Dispatch Life, no conflict seen; keys shared with TrueKeys (see above). List below |

On another build, the map display, the game sync and the blips switch themselves off. Tested on one machine only.

#### Mods tested together

They ran with the map in the same game session, with no error in VISE's log (28 December 2026, map 1.48). Click a name to open the mod's page.

| Mod | Tested version | What it does |
|---|---|---|
| [Vodka Continued](https://git.gtahub.st/ClemEsBot1/vodka-continued) | 1.1.3 | Runs the game |
| [VISE](https://github.com/letilav0/VISE) | 1.2.0 | Runs the other mods |
| [Kerosene](https://github.com/ACDevkit/Kerosene) | 0.15.0-alpha | Options and trainer menu |
| [Vice Living](https://github.com/pictoe/vice-living) | 1.21 | Homes, cars and businesses to buy from the phone |
| [Native First Person](https://github.com/0xAuro/NativeFirstPerson) | 0.6.0 | First-person view on a gamepad |
| [Meritline](https://github.com/iamdopamine/Meritline) | 1.8.1 | In-game achievements |
| [GTA VI Spotify Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) | 0.3.4 | Spotify as a station on the radio wheel |

VISE: 1.2.0 recommended. With 1.0.1 we had a stutter every 2 to 3 seconds ([issue 523](https://github.com/letilav0/VISE/issues/523)); it is gone with 1.2.0, tried on one machine only. 0.9.10 works too. Windows Defender flags `vise-luau.asi` for some players ([issue 545](https://github.com/letilav0/VISE/issues/545)); on our side it found nothing.

[Settings to follow to avoid conflicts](docs/MODS-COMPATIBLES.md#english)

### Privacy and safety

**Internet**: only if you agree to be told about new versions (asked by the setup guide, `update_check` setting). The mod then visits its GitHub page once per launch; it sends nothing about you or your game, though GitHub sees your IP address, as any site does. It downloads and installs nothing. Otherwise it connects to nothing. It reads the game's memory without changing it, adds and removes its own map blips, and asks the game read-only questions to know what is found. It opens no network port and only writes inside its own `LeonidaMap` folder.

### Building

Visual Studio Build Tools 2022 (MSVC x64): run `build-fr\compile-local.cmd`, then `build-fr\leonida_native_verify.exe <installed LeonidaMap folder>`. See [LISEZMOI-FR.md](LISEZMOI-FR.md) (French) and [CHANGELOG.md](CHANGELOG.md).

PengVIn build on Linux (g++ 12+ or clang++ 15+): `native-overlay/leonida-map-tracker/build.sh`, then `native-overlay/leonida-map-tracker/tests/smoke.sh`. See [native-overlay/leonida-map-tracker/README.md](native-overlay/leonida-map-tracker/README.md).

---

## Community

Come and talk about the mod on the **[Fluxer server](https://fluxer.gg/3ryuSGXq)**: announcements, help, bugs, ideas, development and translations. Bugs can still be reported in the [issues](https://github.com/dimouch-design/Leonida-Map-Tracker/issues).

## Contributors

- [Mathieux83](https://github.com/Mathieux83) (Star_Lore): faster pause map rendering ([pull request 4](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/4), [pull request 6](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/6)), smoother start of the map and smoother zoom ([issue 5](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/5)) and the VISE install instructions ([issue 2](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/2)).
- [Logard0](https://github.com/Logard0): safer teleport, automatic sync delay, Russian interface and the reading of the minimap's camera (1.27), adapted from [Leonida-Map-Tracker-3D](https://github.com/Logard0/Leonida-Map-Tracker-3D).
- [mario-ttide](https://github.com/mario-ttide): the PengVIn build, the mod as a native Linux mod ([pull request 13](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/13)).
- [corgan2222](https://github.com/corgan2222): the German translation, the Ember theme and the three icon packs ([pull request 14](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/14)).
- [BJ-Hawk](https://github.com/BJ-Hawk): the markers drawn by the game on the pause map ([pull request 31](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/31)), on VODKA Native too ([pull request 44](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/44)) and named in the menu's language ([pull request 43](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/43)), the fix for duplicate minimap blips and the option to turn off direct PlayStation controller reading ([pull request 25](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/25)), and the settings menu that no longer reopens after the pause menu ([pull request 40](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/40)).
- [psih13](https://github.com/psih13): the marker cards in Russian ([pull request 33](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/33)).
- [MrHuangJser](https://github.com/MrHuangJser): the marker cards and districts in Simplified Chinese ([pull request 35](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/35)), more reliable marker hovering on the pause map ([pull request 36](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/36)), the reading of many more finished activities from the save ([pull request 37](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/37)) and the exact places and heights of the markers ([pull request 38](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/38)).
- [hasanmdaraty](https://github.com/hasanmdaraty): the mod in Arabic ([pull requests 39](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/39) and [41](https://github.com/dimouch-design/Leonida-Map-Tracker/pull/41)).

## Licences and credits

Leonida-Map-Tracker is an **unofficial derivative** of **LeonidaInteractiveMap 1.0.0** (MIT, © LeonidaInteractiveMap Contributors). It is not the original project and is not maintained by its authors. The original README is kept in [docs/README-upstream.md](docs/README-upstream.md).

- **Code**: MIT, see [LICENSE](LICENSE). Original project © LeonidaInteractiveMap Contributors; Leonida-Map-Tracker changes © Dimouch-Mod.
- **`assets/data/game_items.txt`**: generated from the game ids listed by [Save Garage](https://github.com/NotHGM/save-garage) (NotHGM), and therefore distributed under **GPL-3.0**, see [assets/data/game_items.LICENSE.md](assets/data/game_items.LICENSE.md).
- **Game categories, minimap icons and the controller's selector**: own research of Leonida-Map-Tracker, read from the game while it runs.
- **Controller menu, search circle, routes and tours**: ideas and methods of [CompletionistVI](https://github.com/bigFloofster/completionistVI) by bigFloofster, rewritten in C++; the names of the game's controls read and switched off by the controller menu are theirs. MIT, see [licenses/CompletionistVI-MIT.txt](licenses/CompletionistVI-MIT.txt).
- **Item names on the game's card**: the text object `MAP::_BLIP_SET_TEXT` reads was worked out by [MP Framework](https://github.com/MP-Framework/Multiplayer-Framework) for its player blips; the mod's own route beside the player's destination uses `VISE::_START_GPS_ROUTE_TO_BLIP` of [VISE](https://github.com/letilav0/VISE) (0.9.8).
- **List of the 100% checklist** (lines, goals, weights and codes): [SumoNoir Achievements](https://github.com/Sumo1433/SumoNoir-Achievements), © 2026 SumoNoir, MIT, see [licenses/SumoNoir-Achievements-MIT.txt](licenses/SumoNoir-Achievements-MIT.txt). The mod asks the game itself for the figures.
- **Names of the game's statistics** (the menu's figures and badges): [gta6-hash-database](https://github.com/NotHGM/gta6-hash-database), © 2026 NotHGM, MIT, see [licenses/gta6-hash-database-MIT.txt](licenses/gta6-hash-database-MIT.txt).
- **Positions of doubloons, basketball hoops, yellow boxes, SCOOPs, more safes with their codes, street encounters and the group More Places**: map data from [jeanropke's interactive map](https://jeanropke.github.io/GTAVIMap/).
- **Map icons and the four themes**: drawn for Leonida-Map-Tracker, MIT like the code. The flat packs ("As the game", "Dots", "Dark") use glyphs from [Material Design Icons](https://pictogrammers.com/library/mdi/), © Pictogrammers, Apache-2.0, see [licenses/Material-Design-Icons-Apache-2.0.txt](licenses/Material-Design-Icons-Apache-2.0.txt).
- **Map data and the original icons**: [MapGenie](https://mapgenie.io/grand-theft-auto-6/maps/leonida) and [Gamersky](https://www.gamersky.com/tools/map/gta6/), as shipped by the original project. French texts are translations of MapGenie's and Gamersky's descriptions.
- **Idea of syncing with the game's own collectible ids, and the list of still-unnamed collectible ids**: [LootGoblinTracker](https://github.com/Matotoru/LootGoblinTracker) by Matotoru. None of its code is included.
- **Runtime**: [ViceHook](https://github.com/0x000NULL/vicehook), [VODKA](https://github.com/skuza-oss/vodka).
- **PengVIn build** (`native-overlay/leonida-map-tracker`): its interface header `sdk/pengvin_mod.h` comes from PengVIn, **GPL-3.0-or-later** ([licenses/GPL-3.0.txt](licenses/GPL-3.0.txt)), so the Linux library built with it is distributed under GPL-3.0-or-later as a whole; the Windows `.asi` does not use it. `third_party/stb_image.h` and `third_party/stb_truetype.h`: Sean Barrett, MIT or public domain. `fonts/` (Noto Sans, Noto Sans Symbols 2): the Noto Project Authors, SIL Open Font License 1.1.

All map data, icons and artwork belong to their respective owners (MapGenie, Gamersky, Rockstar Games). Screenshots are from the author's own game, except the pages of the menu and the four themes, drawn by the mod outside the game. This project contains no game files. It is not affiliated with or endorsed by Rockstar Games, Take-Two Interactive, MapGenie or Gamersky. Use at your own risk.
