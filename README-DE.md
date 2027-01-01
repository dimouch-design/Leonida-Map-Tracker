<p align="center">
  <img src="docs/images/banner.png" alt="Leonida-Map-Tracker: Sammelobjekte und Fortschritt auf der Karte des Spiels" width="100%">
</p>

<p align="center">
  <b>Sammelobjekte und dein Fortschritt, direkt auf der Karte des Spiels.</b>
</p>

<p align="center">
  <a href="https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest"><img src="https://img.shields.io/github/v/release/dimouch-design/Leonida-Map-Tracker?style=for-the-badge&logo=github&label=Download&color=8b5cf6" alt="Download"></a>
  <a href="https://github.com/dimouch-design/Leonida-Map-Tracker/releases"><img src="https://img.shields.io/github/downloads/dimouch-design/Leonida-Map-Tracker/total?style=for-the-badge&label=Downloads&color=22c55e" alt="Downloads"></a>
  <a href="CHANGELOG.md"><img src="https://img.shields.io/badge/-Versionen%20%28franz%C3%B6sisch%29-0ea5e9?style=for-the-badge&logo=bookstack&logoColor=white" alt="Versionen (französisch)"></a>
</p>

<p align="center">
  <sub>Die Mod in 10 Sprachen</sub><br>
  <a href="README.md#français"><img src="docs/flags/fr.svg" height="14" alt="" title="Français"> Français</a> · <a href="README.md#english"><img src="docs/flags/gb.svg" height="14" alt="" title="English"> English</a> · <b><img src="docs/flags/de.svg" height="14" alt="" title="Deutsch"> Deutsch</b> · <a href="README-ES.md"><img src="docs/flags/es.svg" height="14" alt="" title="Español"> Español</a> · <a href="README-PT-BR.md"><img src="docs/flags/br.svg" height="14" alt="" title="Português (BR)"> Português (BR)</a> · <a href="README-IT.md"><img src="docs/flags/it.svg" height="14" alt="" title="Italiano"> Italiano</a> · <a href="README-PL.md"><img src="docs/flags/pl.svg" height="14" alt="" title="Polski"> Polski</a> · <a href="README-RU.md"><img src="docs/flags/ru.svg" height="14" alt="" title="Русский"> Русский</a> · <a href="README-ZH.md"><img src="docs/flags/cn.svg" height="14" alt="" title="中文"> 中文</a> · <span title="العربية">العربية</span>
</p>

<p align="center">
  <a href="https://www.codefactor.io/repository/github/dimouch-design/leonida-map-tracker"><img src="https://www.codefactor.io/repository/github/dimouch-design/leonida-map-tracker/badge" alt="CodeFactor"></a>
</p>

<p align="center">
  <sub>Stand: Version 1.55 · Spiel-Build <code>1794606036</code> · VODKA + ViceHook oder VISE · Mod von <b>Dimouch-Mod</b><br>
  Inoffizielle Weiterentwicklung von LeonidaInteractiveMap 1.0.0 (<a href="#lizenzen-und-dank">Dank</a>)</sub>
</p>

---

Ein `.asi`-Plugin, das Sammelobjekte und interessante Orte **auf der Karte des Spiels** anzeigt, auf der großen Karte und auf der Minimap. Vieles von dem, was du findest, **hakt es selbst ab**.

<p align="center">
  <img src="docs/images/themes-de.webp" alt="Das Menü der Mod auf Deutsch in den vier Themes Neon, Arcade, Sticker und Glut" width="100%">
  <br><sub>Das Menü in den vier Themes Neon, Arcade, Sticker und Glut, von der Mod außerhalb des Spiels gezeichnet.</sub>
</p>

- 🗺️ **Über 5.000 Markierungen** auf der Pausenkarte, mit Detailkarte, bedienbar mit Maus und Controller.
- ✅ **Automatisches Abhaken:** Die Mod fragt das Spiel, was du gefunden hast. Bei vielen Objekten klappt das auch für Funde vor der Installation.
- 💯 **Dein Weg zu 100 %:** Was das Spiel zählt, Ziel für Ziel, und was dir noch fehlt.
- 📊 **Statistik und Abzeichen:** 50 Werte aus dem Spiel, deine Rekorde und 100 Sterne zum Sammeln. Was du schon geschafft hast, zählt mit.
- 🏙️ **Fortschritt nach Viertel:** 29 Viertel, wie weit jedes ist, und eine Tour zu dem, was dort noch fehlt.
- ↩️ **Fortschritt wiederherstellen:** jeden Spieltag eine Kopie, in den Einstellungen mit zwei Klicks zurückgeholt.
- 🔁 **Mit geladenem Spielstand abgleichen:** Neues Spiel oder älterer Spielstand? Ein Knopf in den Einstellungen entfernt die Häkchen, die dieser Spielstand nicht hat.
- 📍 **Minimap:** Die nächsten fehlenden Objekte, mit den Symbolen des Spiels oder der Mod. Das schaltest du im Menü ein.
- 🔎 **Filter, Suche, eigene Vorlagen** und Teleport, alles im Menü im Spiel.
- 🧭 **Route und Tour:** das GPS des Spiels zum nächsten Objekt, oder eine Tour durch die 10 nächsten, ein Halt nach dem anderen.
- 🎮 **Controller-Menü im Spiel** (R3 + ↓): Route, Tour, Teleport, Kategorien und Anzeige, ohne den Controller loszulassen.
- 🙈 **Suchkreis:** ohne Spoiler, jedes fehlende Objekt erscheint nur in einem Kreis von 25 bis 150 m.
- 🇩🇪 **Deutsch:** Menü, Kategorien, Titel und Ortsbeschreibungen. Die Namen folgen dem deutschen Spieltext, soweit es dort einen gibt.

**Direkt zu:** [Installation](#installation) · [Deutsch einstellen](#deutsch-einstellen) · [Tasten](#tasten) · [Funktionen](#funktionen) · [Was wird automatisch abgehakt?](#was-wird-automatisch-abgehakt) · [Bekannte Probleme](#bekannte-probleme)

## Installation

**Voraussetzung:** Das Spiel läuft unter VODKA, und **ViceHook** ist installiert (`ViceHook.dll` in einem Ordner `mods`).

**Empfohlen für das beste Ergebnis: [VISE](https://github.com/letilav0/VISE)** statt ViceHook allein. VISE führt ViceHook-Mods aus (es bringt sein eigenes ViceHook mit), und unter VISE zeigen die Symbole des Spiels die Symbole der Mod, in Farbe, auf der Minimap und auf der großen Karte, ohne Verrutschen. Kopiere dann `LeonidaNativeMap.asi` und `LeonidaMap` in `plugins` statt `mods`. ViceHook allein geht weiterhin: Es kann diese Symbole auf der großen Karte noch nicht zeigen ([gemeldet](https://github.com/0x000NULL/vicehook/issues/86)). Getestet mit VISE 0.9.1 unter VODKA 0.8.1.

**Andere Portierungen** mit demselben Spiel-Build (`1794606036`) und ViceHook sollten auch gehen, das ist aber nicht getestet.

**Dir fehlt `ViceHook.dll`?** Das ist ein eigenes Programm und nicht im Archiv der Mod:

1. Lade `ViceHook-<Version>-windows-x64.zip` von der [offiziellen ViceHook-Seite](https://github.com/0x000NULL/vicehook/releases/latest) (Abschnitt *Assets*).
2. Beende das Spiel, entpacke das Archiv und starte `install.bat`. Es findet den Ordner `mods` selbst.

Getestet ist die Mod mit ViceHook 0.10.0 und 0.3.3.

**Die Mod installieren:**

1. **Beende das Spiel.**
2. **Lade** `Leonida-Map-Tracker-<Version>.zip` von der Seite [Releases](https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest) (Abschnitt *Assets*).
3. **Entpacke** das Archiv.
4. **Öffne den Ordner `mods` des Spiels.** Das ist der Ordner mit `ViceHook.dll`, meist `<VODKA-Ordner>\mods`.
5. **Kopiere** beides aus dem Ordner `mods` des Archivs dorthin: `LeonidaNativeMap.asi` und den Ordner `LeonidaMap`.
6. **Starte das Spiel**, lade einen Spielstand und **öffne die Karte**. Mit `N` öffnest du das Menü.

<details>
<summary><b>Aktualisieren, prüfen, entfernen, VISE</b></summary>

- **Mit VISE** (empfohlen): Kopiere dieselben Dateien in den Ordner `plugins` statt `mods`. Das Protokoll ist dann `vise.log` neben `vodka.exe`; die Zeilen der Mod beginnen mit `[ViceHook] [LeonidaMap]`. Getestet mit VISE 0.9.1.
- **Prüfen, ob es läuft:** In `mods\ViceHook.log` steht eine Zeile `Initializing LeonidaNativeMap v1.55`.
- **Aktualisieren:** Beende das Spiel und ersetze `LeonidaNativeMap.asi` sowie die Ordner `data` und `icons`. Behalte `LeonidaNativeMap.ini`, `filters.txt`, `presets.txt`, `progress.json`, `stats.json` und `learned_items.txt`. Darin stecken deine Einstellungen, Filter, Vorlagen, dein Fortschritt und die gelernten Zuordnungen.
- **Nur eine Karten-Mod auf einmal:** Entferne `LeonidaMap.asi` (die ursprüngliche Ausgabe) und ältere Kopien dieser Mod unter anderem Namen. Sie würden sonst mitgeladen.
- **Dein Fortschritt** liegt in `LeonidaMap\progress.json`, daneben eine Sicherung (`progress.json.bak`). Um bei null zu beginnen, beende das Spiel und lösche beide.
- **Entfernen:** Lösche `LeonidaNativeMap.asi` und den Ordner `LeonidaMap`.

</details>

## Deutsch einstellen

Öffne die Karte und drücke `N`. Wähle in den Einstellungen unter „Sprache / Language“ **Deutsch**.

| Quelle | Auf Deutsch |
|---|---|
| Menü und Meldungen | vollständig |
| MapGenie | alle Kategorien und Beschreibungen. Titel, die Eigennamen sind, bleiben unverändert |
| Ergänzungen von Gamersky | alle Kategorien, dazu die 204 Zufallsereignisse und 83 Easter Eggs. Die übrigen auf Englisch |

Einen Fehler in der Übersetzung gefunden? Eröffne gern ein [Issue](https://github.com/dimouch-design/Leonida-Map-Tracker/issues) oder einen Pull Request. Wie Übersetzungen aufgebaut sind, steht in [TRADUIRE.md](TRADUIRE.md#translating-leonida-map-tracker).

## Tasten

| Taste | Wirkung |
|---|---|
| `N` | Menü öffnen oder schließen (Filter, Suche, Einstellungen) |
| `O` | Symbole der Mod auf der Karte zeigen oder ausblenden |
| `C` | Punkt unter dem Mauszeiger als gesammelt markieren |
| `G` | Zum Punkt unter dem Mauszeiger teleportieren |
| `U` | Route: im Spiel zum nächsten fehlenden Objekt deiner Filter, auf der Karte zum Punkt unter dem Mauszeiger (nochmal: löschen). Nach jedem Fund geht es zum nächsten |
| `Umschalt` + `U` | Tour: die 10 nächsten Objekte (im Spiel aus deinen Filtern, auf der Karte aus der Kategorie des Punkts), ein Halt nach dem anderen |
| R3 + ↓ (Controller) | Im Spiel: das Controller-Menü öffnen oder schließen |
| `[` / `]` | Abgleich mit der Karte um 5 ms verschieben. Im Spiel gilt das für die Minimap, wenn sie Mod-Symbole zeigt |

**Taste ändern:** Öffne im Menü die Einstellungen, klick im Abschnitt „Tasten“ auf die Zeile und drücke die neue Taste. Mit der Rücktaste entfernst du die Belegung.

Laufen die Symbole beim Verschieben der Karte voraus oder hinterher? Dann probier in den Einstellungen den automatischen Abgleich.

## Funktionen

- **Eigene Symbole**, eines je Art von Objekt, in **vier Themes**: Neon, Arcade, Sticker und Glut. Menü, Detailkarten und Sammelstand nehmen denselben Stil an. Du wechselst mit einem Klick ganz oben in den Einstellungen.
- **Symbole unabhängig vom Design:** Die Einstellung „Symbole“ bietet „Wie Design“, „Spielstil“ (wie die Orte im Spiel), „Farbpunkte“ (rund, kräftige Farben) und „Dunkel“.

<p align="center">
  <img src="docs/images/icon-packs.webp" alt="Die drei Symbolsätze Spielstil, Farbpunkte und Dunkel" width="720">
  <br><sub>Von oben: Spielstil, Farbpunkte, Dunkel.</sub>
</p>

- **Einrichtung beim ersten Öffnen der Karte:** Sprache, Markierungen, erster Filter, Minimap, Ton. Du kannst sie in den Einstellungen erneut öffnen.
- **Auf der Pausenkarte:** über 5.000 Markierungen: die von MapGenie, ergänzt um die 645, die nur Gamersky hat (Zufallsereignisse, Easter Eggs, Missionen…). Die ergänzten sind anfangs ausgeblendet. Sie sitzen auch im Ultrawide-Format richtig. Beim Überfahren erscheint eine Detailkarte mit Titel, Ort, Entfernung und Status, **mit der Maus oder dem Auswahlkreis des Controllers**. Mit dem Controller: **Y/△ halten**, um das Objekt der Detailkarte als gefunden zu markieren, **X/□ halten**, um dorthin zu teleportieren (abseits der Symbole des Spiels setzt X auch eine Markierung des Spiels; kurz X drücken entfernt sie).
- **Filter und Vorlagen:** Filter bleiben bis zur nächsten Sitzung erhalten. Bis zu acht eigene Zusammenstellungen speicherst du unter einem Namen.
- **Aufzeichnungen (standardmäßig aus):** Ist die Einstellung „Aufzeichnungen (Foto und Position der Funde)“ an, behält die Mod bei jedem aufgehobenen Objekt ein paar Bilder des Spiels und deine Position. Die Karte des Objekts zeigt sie danach, und die Markierung rückt dorthin, wo das Objekt wirklich lag. Alles bleibt auf deinem PC (`LeonidaMap\releves`), nichts wird gesendet. Bilder nur unter Windows 11. Mit „Notiz bearbeiten“ schreibst du deine eigene Notiz.
- **Fotos auf den Karten:** 36 Markierungen zeigen den Ort im Bild, weitere folgen. Mit „Teilen“ bereitest du eine Kopie deines eigenen Fotos für die Mod vor; nichts wird von selbst gesendet: [PHOTOS.md](PHOTOS.md#share-a-photo-for-the-marker-cards) (Englisch und Französisch).
- **Route und Tour:** `U` setzt das Ziel des Spiels samt GPS-Route auf das nächste fehlende Objekt deiner Filter (auf der Karte: auf den Punkt unter dem Mauszeiger). Ist es gefunden, springt das Ziel zum nächsten seiner Kategorie. `Umschalt` + `U` startet eine Tour durch die 10 nächsten Objekte (5 bis 20); das Ziel rückt von selbst weiter, wenn das Objekt gefunden ist oder du nah dran warst und weitergehst. Beides geht auch über die Knöpfe der Detailkarte bei offenem Menü. Mit VISE 0.9.8 oder neuer bekommen Route und Tour eine eigene Route, gezeichnet wie die einer Mission: dein Ziel bleibt deins, und beide werden nebeneinander angezeigt (`route_slot=0` in der `.ini`: wie bisher).
- **Controller-Menü:** R3 + Steuerkreuz unten öffnet im Spiel (nicht auf der Pausenkarte) ein kleines Menü: dein Fortschritt, das nächste Objekt (oder der Halt der Tour) und wie viele im Umkreis von 200 m fehlen; Route, Tour und Teleport zum nächsten, für alle Filter oder eine Kategorie; Länge der Tour; Suchkreis; als gefunden markieren; dazu der Abschnitt **Anzeige** (Symbole auf der Karte, Modus der Minimap bis „Nichts“, gefundene Objekte zeigen oder ausblenden). Hoch und runter zum Wählen, links und rechts zum Ändern, A/✕ bestätigt, B/○ beendet. Solange es offen ist, nimmt es dem Spiel seine Tasten; im Auto bleibt das Fahren beim Spiel. Die Tastenkombination änderst du in den Einstellungen (Abschnitt Tasten); `pad_menu=0` in der `.ini` schaltet es ab.
- **Suchkreis (ohne Spoiler):** Einstellung „Suchkreis“ (Abschnitt Auf der Karte, oder im Controller-Menü): 25, 50, 100 oder 150 m. Jedes noch nicht gefundene Objekt erscheint nur als Kreis, der es enthält, immer derselbe; das Objekt liegt nie in seiner Mitte. Route, Tour, Teleport und Minimap zielen auf den Kreis; die Detailkarte blendet den Text des Guides aus. Kommst du nicht weiter? „Genauen Ort zeigen“, auf der Detailkarte oder im Controller-Menü.

<p align="center">
  <img src="docs/images/itineraire.webp" alt="Ziel des Spiels, von der Mod auf einen Eimer in 83 m gesetzt" width="70%">
  <br><sub>Eine Tour, über die Detailkarte gestartet: Das Ziel liegt auf dem nächsten Eimer (83 m). Mit VISE trägt die Markierung das Symbol der Mod.</sub>
</p>

- **Dein Weg zu 100 %:** Die Seite **Fortschritt** zeigt den Gesamtwert des Spiels und seine **35 Ziele**, das fast geschaffte zuerst. Klick auf ein Ziel, um nur den Rest davon zu sehen. Ein zweiter Klick bringt deine Filter zurück. Manche Ziele haben keine Markierung, zum Beispiel Geld, Tiere oder Herausforderungen.

<p align="center">
  <img src="docs/images/menu-de.webp" alt="Vier Seiten des Menüs: Start, Fortschritt, Statistik und Abzeichen" width="100%">
  <br><sub>Vier Seiten des Menüs: Start, Fortschritt, Statistik und Abzeichen. Von der Mod außerhalb des Spiels gezeichnet, mit Beispielwerten.</sub>
</p>

- **Sammelstand:** eine Tafel, die je Gruppe zeigt, was noch fehlt. Bei geöffnetem Menü ziehst du sie mit der Maus.
- **Abgleich mit dem Spiel:** Was das Spiel als gefunden meldet, wird abgehakt, auf Wunsch mit einem kurzen Ton. Die Mod nimmt nie einen Haken weg.
- **Symbole auf der Minimap:** Das Spiel zeigt die **5, 10 oder 20 nächsten fehlenden Objekte** im Umkreis von 300 m. Das ist anfangs **ausgeschaltet**.
- **Mit VISE (empfohlen):** Die Symbole des Spiels zeigen die Symbole der Mod in deinem Theme, auf der Minimap und auf der großen Karte. Das Spiel zeichnet sie selbst, sie verrutschen nicht. Stell „Minimap“ auf „Spiel (Mod-Symbole)“. Das Theme lässt sich im Spiel wechseln; `vise_icons=0` in der `.ini` behält die Symbole des Spiels. Die kleine Karte des Spiels auf einem Symbol der Mod zeigt den Namen des Objekts (`blip_names=0`: „Pick-up“, der Text des Spiels).
- **Oder die Symbole der Mod:** Stell „Minimap“ auf „Mod“. Dann zeichnet die Mod ihre eigenen Symbole in deinem Theme. Stell auch „Minimap-Größe im Spiel“ so ein wie im Spiel. Das ist **experimentell**: Verrutschen die Symbole zu stark, geh zurück auf „Spiel“.

<p align="center">
  <img src="docs/images/mini-carte.webp" alt="Minimap des Spiels mit den Symbolen der Mod unter VISE" width="460">
  <br><sub>Die nächsten fehlenden Objekte auf der Minimap, mit den Symbolen der Mod unter VISE.</sub>
</p>

## Was wird automatisch abgehakt?

Je nach Art sagt das Spiel genau, welches Objekt du gefunden hast, nur dass es eines war, oder gar nichts. Kurz gesagt:

- **Von selbst, auch Funde vor der Mod:** Sammelkarten, Flamingos, Buchtausch, Dublonen, einzigartige Waffen, illegale Operationen, Stunts, Überfälle, Drohnen, Rennherausforderungen, Schießstände, WAiNK-Locations, Unterwasserentdeckungen, Basketballkörbe, fast die ganze Streetart, Styles und Tattoos aus Magazinen, Labore, Fahrzeuge von Moses und Randy.
- **Von selbst, aber erst ab jetzt:** Magazine, Bücher und Comics, Uhren, Meteoriten, Basejumps, Meditation, abschleppbare Geldautomaten, außergewöhnliche Fahrzeuge (beim Scannen).
- **Von Hand:** normale Geldautomaten, Kontakte, außergewöhnliche Fahrzeuge und der Rest.

Die Ausnahmen stehen in der Tabelle.

<details>
<summary><b>Tabelle nach Art des Objekts</b></summary>

| Art | Vor der Mod gefunden | Danach gefunden |
|---|---|---|
| Sammelkarten, Flamingos, Buchtausch, Golddublonen, 46 der 100 Basketballkörbe | ✅ beim Laden des Spielstands | ✅ automatisch |
| Kentons Wracks und Schätze | ✅ zusammen, sobald alle Schätze eines Wracks gefunden sind | ✅ zusammen |
| Illegale Operationen (40) und ihre Tresore (40) | ✅ für Orte, die das Spiel als erledigt meldet | ✅ automatisch |
| Einzigartige Waffenvarianten (98) | ✅ wenn die Waffe im Inventar von Jason oder Lucia ist | ✅ beim Erhalt |
| Magazine, Bücher und Comics | ✋ von Hand | ✅ über den Zähler des Spiels, das nächste im Umkreis von 60 m |
| WAiNK-Locations, Unterwasserentdeckungen, Basketballkörbe, Jasons Styles; fast alle: Streetart von Ahol (103 von 112), Lucias Styles (13 von 15), Tattoos (13 von 17) | ✅ beim Laden des Spielstands | ✅ automatisch |
| Der Rest dieser Arten, Uhren, Meteoriten, unbenannte Objekte | ✋ von Hand. Ausnahmen: eine ganz gefundene Art (Streetart, Uhren, Tattoos, Lucias Styles, vier Kartenserien) und Objekte, die die Mod schon einmal erkannt hat | ✅ das nächste im Umkreis von 60 m |
| Stunts: Stuntsprünge, unter der Brücke, Messerflüge (372) | ✅ beim Laden des Spielstands | ✅ automatisch |
| Basejumps (25) | ✋ von Hand, außer alle sind geschafft | ✅ der nächste Absprungort auf deinem Weg der letzten zwei Minuten |
| Meditationsorte | ✋ von Hand | ✅ der nächste im Umkreis von 60 m |
| Überfälle: Minimärkte, Spirituosenläden, Fastfood, Juweliere, Pfandleihhäuser, Banken, Payday Loans (168 Orte) | ✅ beim Laden, sobald ein Ort einmal ausgeraubt wurde | ✅ automatisch |
| Top-Fun-Drohnen (42 Strecken) | ✅ beim Laden, sobald eine Strecke geschafft ist | ✅ automatisch |
| Rennherausforderungen (13) | ✅ beim Laden, ab Bronze | ✅ automatisch |
| Schießstände (12) | ✅ beim Laden, sobald jeder Parcours mindestens Bronze hat | ✅ automatisch |
| Rennen (40) | ✅ eine ganze Strecke auf einmal, wenn alle ihre Rennen gewonnen sind | ✅ eine ganze Strecke auf einmal |
| Abschleppbare Geldautomaten (127) | ✋ von Hand | ✅ der, den du gerade herausgerissen hast |
| Labore (20), Fahrzeuge von Moses (7) und Randy (9) | ✅ beim Laden des Spielstands | ✅ von selbst |
| Teilweise: Nebenmissionen, Begegnungen auf der Straße, Mitgliedschaften im Fitnessstudio, Minigolf, Billard, Spielautomaten, Wymans Autoteile | ✅ beim Laden, wenn das Spiel sie als erledigt meldet | ✅ von selbst |
| Außergewöhnliche Fahrzeuge (237) | ✋ von Hand: das Spiel nennt nur ihre Anzahl | ✅ das gerade gescannte |
| Normale Geldautomaten, Kontakte | ✋ von Hand | ✋ von Hand |
| Außergewöhnliche Fahrzeuge, der Rest | ✋ von Hand | ✋ von Hand |

</details>

Nach einem Fund kann es ein paar Sekunden bis eine Minute dauern. Bleib so lange in der Nähe, denn die Mod nimmt die nächstgelegene Markierung.

## Bekannte Probleme

- **Der Bildschirm wird beim Öffnen der Karte schwarz:** Ein anderes Fenster liegt vor dem Spiel, etwa Discord oder eine Benachrichtigung. Ein Klick oder Alt+Tab holt das Spiel zurück. Das liegt nicht an der Mod.
- **Eine Taste tut zwei Dinge mit [TrueKeys](https://github.com/FiveNine/truekeys):** Beide Mods benutzen `N` und `C`. Nimm in den Einstellungen andere Tasten, zum Beispiel `F9` und `K`.
- **Linux (Proton):** Seit 1.26 sollten Karte und Menü erscheinen, bestätigt ist das noch nicht. Rückmeldungen sammelt das [Issue 8](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/8).
- **Es erscheint gar nichts:** Such in `mods\ViceHook.log` nach `Initializing LeonidaNativeMap` und prüfe den Spiel-Build. Die Mod läuft nur mit `1794606036`.

## Verträglichkeit

| | |
|---|---|
| Spiel | nur Build `1794606036` (Xbox Series 1.0.2.1) |
| Umgebung | VODKA mit ViceHook 0.10.0 oder 0.3.3, oder **VISE 0.9.1 (empfohlen)** |
| Steuerung | Tastatur und Maus; Controller (Xbox, DualShock 4, DualSense) für die Karte, die Detailkarte und das Menü im Spiel |
| Andere Mods | mit Kerosene und Dispatch Life benutzt, ohne Konflikt. Gemeinsame Tasten mit TrueKeys, siehe oben |

Mit einem anderen Build schalten sich Kartenanzeige, Abgleich und Minimap-Symbole selbst ab.

### Zusammen getestete Mods

Sie liefen mit der Karte in derselben Spielsitzung, ohne Fehler im Protokoll von VISE (28. Dezember 2026, Karte 1.48). Ein Klick auf den Namen öffnet die Seite der Mod.

| Mod | Getestete Version | Wozu sie dient |
|---|---|---|
| [Vodka Continued](https://git.gtahub.st/ClemEsBot1/vodka-continued) | 1.1.3 | Startet das Spiel |
| [VISE](https://github.com/letilav0/VISE) | 1.2.0 | Lässt die anderen Mods laufen |
| [Kerosene](https://github.com/ACDevkit/Kerosene) | 0.15.0-alpha | Options- und Trainer-Menü |
| [Vice Living](https://github.com/pictoe/vice-living) | 1.21 | Häuser, Autos und Geschäfte über das Handy kaufen |
| [Native First Person](https://github.com/0xAuro/NativeFirstPerson) | 0.6.0 | Egoperspektive mit dem Controller |
| [Meritline](https://github.com/iamdopamine/Meritline) | 1.8.1 | Erfolge im Spiel |
| [GTA VI Spotify Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) | 0.3.4 | Spotify als Sender im Radio-Rad |

VISE: 1.2.0 empfohlen. Mit 1.0.1 hatten wir alle 2 bis 3 Sekunden einen Ruckler ([Meldung 523](https://github.com/letilav0/VISE/issues/523)); mit 1.2.0 ist er weg, getestet auf nur einem Rechner. 0.9.10 funktioniert auch. Windows Defender meldet `vise-luau.asi` bei manchen Spielern ([Meldung 545](https://github.com/letilav0/VISE/issues/545)); bei uns hat er nichts gefunden.

[Einstellungen, die Konflikte vermeiden (Englisch)](docs/MODS-COMPATIBLES.md#english)

## Datenschutz und Sicherheit

Die Mod geht **nur ins Internet, wenn du Hinweise auf neue Versionen erlaubst** (`update_check`). Dann ruft sie einmal je Start ihre GitHub-Seite auf. Sie sendet nichts über dich oder dein Spiel, GitHub sieht aber wie jede Website deine IP-Adresse. Sie lädt nichts herunter und installiert nichts.

Die Mod liest den Speicher des Spiels, ohne ihn zu ändern. Sie setzt und entfernt eigene Kartensymbole und schreibt nur in ihren Ordner `LeonidaMap`.

## Selbst bauen

Du brauchst die Visual Studio Build Tools 2022 (MSVC x64).

1. Starte `build-fr\compile-local.cmd`. Das Ergebnis ist `build-fr\LeonidaNativeMap.asi`.
2. Prüfe es mit `build-fr\leonida_native_verify.exe <installierter Ordner LeonidaMap>`.
3. Kopiere die `.asi` nach `mods` und den Inhalt von `assets` nach `mods\LeonidaMap`.

Wie du eine weitere Sprache hinzufügst, steht in [TRADUIRE.md](TRADUIRE.md#translating-leonida-map-tracker) (Englisch und Französisch).

## Community

Sprich mit uns über den Mod auf dem **[Fluxer-Server](https://fluxer.gg/3ryuSGXq)**: Ankündigungen, Hilfe, Fehler, Ideen, Entwicklung und Übersetzungen. Fehler kannst du weiterhin in den [Issues](https://github.com/dimouch-design/Leonida-Map-Tracker/issues) melden.

## Lizenzen und Dank

Der Code steht unter der [MIT-Lizenz](LICENSE): ursprüngliches Projekt © LeonidaInteractiveMap Contributors, Leonida-Map-Tracker © Dimouch-Mod. `assets/data/game_items.txt` beruht auf [Save Garage](https://github.com/NotHGM/save-garage) und steht unter [GPL-3.0](assets/data/game_items.LICENSE.md).

Die Kartendaten stammen von [MapGenie](https://mapgenie.io/grand-theft-auto-6/maps/leonida) und [Gamersky](https://www.gamersky.com/tools/map/gta6/). Die deutschen Texte sind Übersetzungen davon, die Namen im Spiel sind mit [gta6-text-lang](https://github.com/psviethoa/gta6-text-lang) abgeglichen. Die flachen Symbolsätze nutzen Motive aus [Material Design Icons](https://pictogrammers.com/library/mdi/) (© Pictogrammers, [Apache-2.0](licenses/Material-Design-Icons-Apache-2.0.txt)). Die vollständige Liste der Quellen und Beitragenden steht in der [README](README.md#licences-and-credits).

Kartendaten, Symbole und Grafiken gehören ihren jeweiligen Eigentümern (MapGenie, Gamersky, Rockstar Games). Das Projekt enthält keine Spieldateien. Es steht in keiner Verbindung zu Rockstar Games, Take-Two Interactive, MapGenie oder Gamersky. Benutzung auf eigene Gefahr.
