<p align="center">
  <img src="docs/images/banner.png" alt="Leonida-Map-Tracker: znajdźki i postępy na mapie gry" width="100%">
</p>

<p align="center">
  <b>Znajdźki i twoje postępy, prosto na mapie gry.</b>
</p>

<p align="center">
  <a href="https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest"><img src="https://img.shields.io/github/v/release/dimouch-design/Leonida-Map-Tracker?style=for-the-badge&logo=github&label=Pobierz&color=8b5cf6" alt="Pobierz"></a>
  <a href="https://github.com/dimouch-design/Leonida-Map-Tracker/releases"><img src="https://img.shields.io/github/downloads/dimouch-design/Leonida-Map-Tracker/total?style=for-the-badge&label=pobrania&color=22c55e" alt="pobrania"></a>
  <a href="CHANGELOG.md"><img src="https://img.shields.io/badge/-Wersje%20%28po%20francusku%29-0ea5e9?style=for-the-badge&logo=bookstack&logoColor=white" alt="Wersje (po francusku)"></a>
</p>

<p align="center">
  <sub>Mod w 9 językach</sub><br>
  <a href="README.md#français"><img src="docs/flags/fr.svg" height="14" alt="" title="Français"> Français</a> · <a href="README.md#english"><img src="docs/flags/gb.svg" height="14" alt="" title="English"> English</a> · <a href="README-DE.md"><img src="docs/flags/de.svg" height="14" alt="" title="Deutsch"> Deutsch</a> · <a href="README-ES.md"><img src="docs/flags/es.svg" height="14" alt="" title="Español"> Español</a> · <a href="README-PT-BR.md"><img src="docs/flags/br.svg" height="14" alt="" title="Português (BR)"> Português (BR)</a> · <a href="README-IT.md"><img src="docs/flags/it.svg" height="14" alt="" title="Italiano"> Italiano</a> · <b><img src="docs/flags/pl.svg" height="14" alt="" title="Polski"> Polski</b> · <a href="README-RU.md"><img src="docs/flags/ru.svg" height="14" alt="" title="Русский"> Русский</a> · <a href="README-ZH.md"><img src="docs/flags/cn.svg" height="14" alt="" title="中文"> 中文</a>
</p>

<p align="center">
  <a href="https://www.codefactor.io/repository/github/dimouch-design/leonida-map-tracker"><img src="https://www.codefactor.io/repository/github/dimouch-design/leonida-map-tracker/badge" alt="CodeFactor"></a>
</p>

<p align="center">
  <sub>Wersja 1.39 · build gry <code>1794606036</code> · VODKA + ViceHook albo VISE · mod autorstwa <b>Dimouch-Mod</b><br>
  Nieoficjalna kontynuacja LeonidaInteractiveMap 1.0.0 (<a href="#licencje-i-podziękowania">podziękowania</a>)</sub>
</p>

---

Plugin `.asi`, który pokazuje znajdźki i ciekawe miejsca **na mapie gry**, zarówno na dużej mapie, jak i na minimapie. Wiele z tego, co znajdziesz, **odhacza sam**.

<p align="center">
  <img src="docs/images/themes.webp" alt="Menu moda w czterech motywach: Neon, Arcade, Naklejki i Żar" width="100%">
  <br><sub>Menu w czterech motywach: Neon, Arcade, Naklejki i Żar, narysowane przez mod poza grą.</sub>
</p>

- 🗺️ **Ponad 4000 znaczników** na mapie pauzy, z kartą szczegółów, obsługa myszą i padem.
- ✅ **Automatyczne odhaczanie:** mod pyta grę, co już znalazłeś. Przy wielu obiektach działa to też dla znalezisk sprzed instalacji.
- 💯 **Zakładka „100%”:** co liczy gra, wiersz po wierszu, i czego ci jeszcze brakuje.
- 🏙️ **Postęp według dzielnicy:** 29 dzielnic, procent ukończenia każdej i objazd po tym, czego w niej brakuje.
- ↩️ **Przywracanie postępu:** jedna kopia na każdy dzień gry, przywracana dwoma kliknięciami w ustawieniach.
- 📍 **Minimapa:** najbliższe brakujące obiekty, z ikonami gry albo moda. Włączasz to w menu.
- 🔎 **Filtry, wyszukiwanie, własne zestawy** i teleport, wszystko w menu w grze.
- 🧭 **Trasa i objazd:** GPS gry do najbliższego obiektu albo objazd po 10 najbliższych, przystanek po przystanku.
- 🎮 **Menu pada w grze** (R3 + ↓): trasa, objazd, teleport, kategorie i wyświetlanie, bez odkładania pada.
- 🙈 **Krąg poszukiwań:** bez spoilerów, każdy brakujący obiekt widać tylko jako krąg o promieniu od 25 do 150 m.
- 🇵🇱 **Polski:** menu i karty znaczników (kategorie, tytuły, opisy) są po polsku, przetłumaczone maszynowo offline. Poprawki mile widziane. Nazwy własne z gry zostają po angielsku.

**Przejdź do:** [Instalacja](#instalacja) · [Jak ustawić polski](#jak-ustawić-polski) · [Klawisze](#klawisze) · [Funkcje](#funkcje) · [Co jest odhaczane automatycznie?](#co-jest-odhaczane-automatycznie) · [Znane problemy](#znane-problemy)

## Instalacja

**Wymagania:** gra działa pod VODKA i masz zainstalowany **ViceHook** (`ViceHook.dll` w folderze `mods`).

**Polecane dla najlepszego efektu: [VISE](https://github.com/letilav0/VISE)** zamiast samego ViceHook. VISE uruchamia mody do ViceHook (ma własny ViceHook), a pod VISE ikony gry pokazują ikony moda, w kolorze, na minimapie i na dużej mapie, bez przesuwania się. Skopiuj wtedy `LeonidaNativeMap.asi` i `LeonidaMap` do `plugins` zamiast `mods`. Sam ViceHook dalej działa: po prostu nie potrafi jeszcze pokazać tych ikon na dużej mapie ([zgłoszone](https://github.com/0x000NULL/vicehook/issues/86)). Przetestowane z VISE 0.9.1 pod VODKA 0.8.1.

**Inne porty** z tym samym buildem gry (`1794606036`) i ViceHook też powinny działać, ale nie było to testowane.

**Brakuje ci `ViceHook.dll`?** To osobny program, nie ma go w archiwum moda:

1. Pobierz `ViceHook-<Version>-windows-x64.zip` z [oficjalnej strony ViceHook](https://github.com/0x000NULL/vicehook/releases/latest) (sekcja *Assets*).
2. Zamknij grę, rozpakuj archiwum i uruchom `install.bat`. Sam znajdzie folder `mods`.

Mod przetestowano z ViceHook 0.10.0 i 0.3.3.

**Instalacja moda:**

1. **Zamknij grę.**
2. **Pobierz** `Leonida-Map-Tracker-<Version>.zip` ze strony [Releases](https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest) (sekcja *Assets*).
3. **Rozpakuj** archiwum.
4. **Otwórz folder `mods` gry.** To folder z `ViceHook.dll`, zwykle `<folder VODKA>\mods`.
5. **Skopiuj** tam oba elementy z folderu `mods` archiwum: `LeonidaNativeMap.asi` i folder `LeonidaMap`.
6. **Uruchom grę**, wczytaj zapis i **otwórz mapę**. Klawiszem `N` otwierasz menu.

<details>
<summary><b>Aktualizacja, sprawdzanie, usuwanie, VISE</b></summary>

- **Z VISE** (polecane): skopiuj te same pliki do folderu `plugins` zamiast `mods`. Dziennik to wtedy `vise.log` obok `vodka.exe`; wiersze moda zaczynają się od `[ViceHook] [LeonidaMap]`. Przetestowane z VISE 0.9.1.
- **Czy działa?** W `mods\ViceHook.log` jest wiersz `Initializing LeonidaNativeMap v1.39`.
- **Aktualizacja:** zamknij grę i podmień `LeonidaNativeMap.asi` oraz foldery `data` i `icons`. Zachowaj `LeonidaNativeMap.ini`, `filters.txt`, `presets.txt`, `progress.json` i `learned_items.txt`. Są w nich twoje ustawienia, filtry, zestawy, postępy i wyuczone dopasowania.
- **Tylko jeden mod mapy naraz:** usuń `LeonidaMap.asi` (oryginalne wydanie) i starsze kopie tego moda pod inną nazwą. Inaczej wczytają się razem z nim.
- **Twoje postępy** są w `LeonidaMap\progress.json`, obok kopia zapasowa (`progress.json.bak`). Żeby zacząć od zera, zamknij grę i usuń oba pliki.
- **Usuwanie:** usuń `LeonidaNativeMap.asi` i folder `LeonidaMap`.

</details>

## Jak ustawić polski

Otwórz mapę i naciśnij `N`. W ustawieniach, w „Język / Language”, wybierz **Polski**. Przy pierwszym uruchomieniu mod wybiera język Windowsa, jeśli jest jednym z jego języków.

| Źródło | Po polsku |
|---|---|
| Menu i komunikaty | w całości (tłumaczenie maszynowe) |
| MapGenie | kategorie, tytuły i opisy (tłumaczenie maszynowe, nazwy własne po angielsku) |
| Gamersky | nieprzetłumaczone na polski |

Znalazłeś błąd w tłumaczeniu? Śmiało otwórz [issue](https://github.com/dimouch-design/Leonida-Map-Tracker/issues) albo pull request. Jak zbudowane są tłumaczenia, opisuje [TRADUIRE.md](TRADUIRE.md#translating-leonida-map-tracker).

## Klawisze

| Klawisz | Działanie |
|---|---|
| `N` | Otwiera lub zamyka menu (filtry, wyszukiwanie, ustawienia) |
| `O` | Pokazuje lub ukrywa ikony moda na mapie |
| `C` | Oznacza punkt pod kursorem jako zebrany |
| `G` | Teleportuje do punktu pod kursorem |
| `U` | Trasa: w grze do najbliższego brakującego obiektu z twoich filtrów, na mapie do punktu pod kursorem (ponownie: usuwa). Po każdym znalezisku prowadzi do następnego |
| `Shift` + `U` | Objazd: 10 najbliższych obiektów (w grze z twoich filtrów, na mapie z kategorii punktu), przystanek po przystanku |
| R3 + ↓ (pad) | W grze: otwiera lub zamyka menu pada |
| `Tab` | Zmienia źródło (MapGenie, Gamersky, oba) |
| `[` / `]` | Przesuwa synchronizację z mapą o 5 ms. |

**Zmiana klawisza:** otwórz w menu ustawienia, w sekcji „Klawisze” kliknij wiersz i naciśnij nowy klawisz. Backspace usuwa przypisanie.

Ikony wyprzedzają mapę albo za nią nie nadążają, gdy ją przesuwasz? Spróbuj w ustawieniach automatycznej synchronizacji.

## Funkcje

- **Własne ikony**, po jednej na każdy rodzaj obiektu, w **czterech motywach**: Neon, Arcade, Naklejki i Żar. Menu, karty szczegółów i licznik znajdziek przyjmują ten sam styl. Zmieniasz go jednym kliknięciem na samej górze ustawień.
- **Ikony niezależne od motywu:** ustawienie „Ikony” daje do wyboru „Motyw”, „Jak w grze” (jak miejsca w grze), „Kropki” (okrągłe, mocne kolory) i „Ciemne”.

<p align="center">
  <img src="docs/images/icon-packs.webp" alt="Trzy zestawy ikon: Jak w grze, Kropki i Ciemne" width="720">
  <br><sub>Od góry: Jak w grze, Kropki, Ciemne.</sub>
</p>

- **Konfiguracja przy pierwszym otwarciu mapy:** język, znaczniki, pierwszy filtr, minimapa, dźwięk. Możesz ją otworzyć ponownie w ustawieniach.
- **Na mapie pauzy:** ponad 4000 znaczników z MapGenie, do tego te z Gamersky. Są na swoim miejscu także w formacie ultrawide. Po najechaniu pojawia się karta szczegółów z tytułem, miejscem, odległością i stanem, **myszą albo kołem wyboru pada**. Na padzie: **przytrzymaj Y/△**, żeby oznaczyć obiekt z karty jako znaleziony, **przytrzymaj X/□**, żeby się tam teleportować (poza ikonami gry X stawia też znacznik gry; krótkie X go usuwa).
- **Filtry i zestawy:** filtry zostają do następnej sesji. Do ośmiu własnych zestawień zapisujesz pod nazwą.
- **Trasa i objazd:** `U` ustawia cel gry wraz z trasą GPS na najbliższy brakujący obiekt z twoich filtrów (na mapie: na punkt pod kursorem). Gdy go znajdziesz, cel przeskakuje do następnego z tej samej kategorii. `Shift` + `U` zaczyna objazd po 10 najbliższych obiektach (od 5 do 20); cel przesuwa się sam, gdy obiekt jest znaleziony albo gdy byłeś blisko i idziesz dalej. Oba działają też przez przyciski karty szczegółów przy otwartym menu. Z VISE 0.9.8 lub nowszym trasa i objazd mają własną trasę, rysowaną jak trasa misji: twój cel pozostaje twój, a obie trasy widać obok siebie (`route_slot=0` w pliku `.ini`: jak dawniej).
- **Menu pada:** R3 + krzyżak w dół otwiera w grze (nie na mapie pauzy) małe menu: twoje postępy, najbliższy obiekt (albo przystanek objazdu) i ile brakuje w promieniu 200 m; trasa, objazd i teleport do najbliższego, dla wszystkich filtrów albo jednej kategorii; długość objazdu; krąg poszukiwań; oznaczenie jako znalezione; do tego sekcja **Wyświetlanie** (ikony na mapie, tryb minimapy aż po „Nic”, pokazywanie lub ukrywanie znalezionych obiektów). Góra i dół wybierają, lewo i prawo zmieniają, A/✕ zatwierdza, B/○ zamyka. Dopóki jest otwarte, zabiera grze jej przyciski; w aucie prowadzenie zostaje w grze. Kombinację zmieniasz w ustawieniach (sekcja Klawisze); `pad_menu=0` w `.ini` je wyłącza.
- **Krąg poszukiwań (bez spoilerów):** ustawienie „Krąg poszukiwań” (sekcja Na mapie albo menu pada): 25, 50, 100 lub 150 m. Każdy jeszcze nieznaleziony obiekt widać tylko jako krąg, w którym leży, zawsze ten sam; obiekt nigdy nie jest w jego środku. Trasa, objazd, teleport i minimapa celują w krąg; karta szczegółów ukrywa tekst poradnika. Utknąłeś? „Pokaż dokładne miejsce”, na karcie szczegółów albo w menu pada.

<p align="center">
  <img src="docs/images/itineraire.webp" alt="Cel gry ustawiony przez mod na wiadrze 83 m dalej" width="70%">
  <br><sub>Objazd uruchomiony z karty szczegółów: cel jest na najbliższym wiadrze (83 m). Z VISE znacznik ma ikonę moda.</sub>
</p>

- **Twoja droga do 100%:** zakładka **100%** pokazuje ogólny wynik gry i jego **35 wierszy** obok liczby odhaczonych znaczników. **Pomarańczowy** oznacza, że gra liczy więcej, niż jest na mapie. Kliknij wiersz, żeby zobaczyć tylko to, co z niego zostało. Drugie kliknięcie przywraca twoje filtry. Niektóre wiersze nie mają znaczników, na przykład pieniądze, zwierzęta czy wyzwania.
- **Licznik znajdziek:** tablica, która dla każdej grupy pokazuje, czego jeszcze brakuje. Przy otwartym menu przeciągasz ją myszą.
- **Synchronizacja z grą:** to, co gra zgłasza jako znalezione, zostaje odhaczone, jeśli chcesz, z krótkim dźwiękiem. Mod nigdy nie zdejmuje odhaczenia.
- **Ikony na minimapie:** gra pokazuje **5, 10 lub 20 najbliższych brakujących obiektów** w promieniu 300 m. Na początku jest to **wyłączone**.
- **Z VISE (polecane):** ikony gry pokazują ikony moda w twoim motywie, na minimapie i na dużej mapie. Gra rysuje je sama, więc się nie przesuwają. Ustaw „Minimapa” na „Gra (ikony moda)”. Do 40 rodzin na sesję; `vise_icons=0` w `.ini` zostawia ikony gry. Karta gry na ikonie moda pokazuje nazwę obiektu (`blip_names=0`: „Pick-up”, tekst gry).

<p align="center">
  <img src="docs/images/mini-carte.webp" alt="Minimapa gry z ikonami moda pod VISE" width="460">
  <br><sub>Najbliższe brakujące obiekty na minimapie, z ikonami moda pod VISE.</sub>
</p>

## Co jest odhaczane automatycznie?

W zależności od rodzaju gra mówi dokładnie, który obiekt znalazłeś, tylko że jakiś znalazłeś, albo nic. W skrócie:

- **Samo, także znaleziska sprzed moda:** karty kolekcjonerskie, flamingi, wymiana książek, dublony, unikalna broń, nielegalne operacje, akrobacje, napady, drony, wyzwania wyścigowe, strzelnice.
- **Samo, ale dopiero od teraz:** magazyny, książki i komiksy, street art, zegarki, meteoryty, skoki base, medytacja, bankomaty do wyrwania, laboratoria, wyjątkowe pojazdy (przy skanowaniu).
- **Ręcznie:** zwykłe bankomaty, kontakty, nietypowe pojazdy i reszta.

Wyjątki są w tabeli.

<details>
<summary><b>Tabela według rodzaju obiektu</b></summary>

| Rodzaj | Znalezione przed modem | Znalezione później |
|---|---|---|
| Karty kolekcjonerskie, flamingi, wymiana książek, złote dublony, 46 ze 100 koszy do koszykówki | ✅ przy wczytaniu zapisu | ✅ automatycznie |
| Wraki i skarby Kentona | ✅ razem, gdy wszystkie skarby wraku są znalezione | ✅ razem |
| Nielegalne operacje (40) i ich sejfy (40) | ✅ dla miejsc, które gra zgłasza jako zaliczone | ✅ automatycznie |
| Unikalne warianty broni (98) | ✅ gdy broń jest w ekwipunku granej postaci | ✅ przy zdobyciu |
| Magazyny, książki i komiksy | ✋ ręcznie | ✅ przez licznik gry, najbliższy w promieniu 60 m |
| Street art Ahola, zegarki, meteoryty, pozostałe kosze, tatuaże i style z magazynów, lokacje WAiNK, odkrycia podwodne, obiekty bez nazwy | ✋ ręcznie. Wyjątki: rodzaj znaleziony w całości (street art, zegarki, tatuaże, style Lucii, cztery serie kart) i obiekty, które mod już raz rozpoznał | ✅ najbliższy w promieniu 60 m |
| Akrobacje: skoki kaskaderskie, pod mostem, przeloty na ostrzu noża (372) | ✅ przy wczytaniu zapisu | ✅ automatycznie |
| Skoki base (25) | ✋ ręcznie, chyba że wszystkie są zaliczone | ✅ najbliższe miejsce skoku na twojej drodze z ostatnich dwóch minut |
| Miejsca medytacji | ✋ ręcznie | ✅ najbliższe w promieniu 60 m |
| Napady: minimarkety, sklepy monopolowe, fast foody, jubilerzy, lombardy, banki, Payday Loans (168 miejsc) | ✅ przy wczytaniu, gdy miejsce zostało raz obrabowane | ✅ automatycznie |
| Drony Top Fun (42 trasy) | ✅ przy wczytaniu, gdy trasa jest zaliczona | ✅ automatycznie |
| Wyzwania wyścigowe (13) | ✅ przy wczytaniu, od brązu | ✅ automatycznie |
| Strzelnice (12) | ✅ przy wczytaniu, gdy każdy tor ma co najmniej brąz | ✅ automatycznie |
| Wyścigi (40) | ✅ cała trasa naraz, gdy wszystkie jej wyścigi są wygrane | ✅ cała trasa naraz |
| Bankomaty do wyrwania (127) | ✋ ręcznie | ✅ ten, który właśnie wyrwałeś |
| Laboratoria (20) | ✋ ręcznie | ✅ to właśnie zaliczone, gdy jesteś na miejscu |
| Wyjątkowe pojazdy (237) | ✋ ręcznie: gra podaje tylko ich liczbę | ✅ ten, który właśnie zeskanowałeś |
| Zwykłe bankomaty, kontakty | ✋ ręcznie | ✋ ręcznie |
| Nietypowe pojazdy, reszta | ✋ ręcznie | ✋ ręcznie |

</details>

Po znalezisku może to potrwać od kilku sekund do minuty. Zostań w tym czasie w pobliżu, bo mod bierze najbliższy znacznik.

## Znane problemy

- **Ekran robi się czarny po otwarciu mapy:** przed grą jest inne okno, na przykład Discord albo powiadomienie. Kliknięcie lub Alt+Tab przywraca grę. To nie wina moda.
- **Jeden klawisz robi dwie rzeczy z [TrueKeys](https://github.com/FiveNine/truekeys):** oba mody używają `N`, `C` i `Tab`. Wybierz w ustawieniach inne klawisze, na przykład `F9`, `K` i `J`.
- **Linux (Proton):** od 1.26 mapa i menu powinny się pojawiać, ale nie jest to jeszcze potwierdzone. Zgłoszenia zbieramy w [issue 8](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/8).
- **Nic się nie pojawia:** poszukaj w `mods\ViceHook.log` wiersza `Initializing LeonidaNativeMap` i sprawdź build gry. Mod działa tylko z `1794606036`.

## Zgodność

| | |
|---|---|
| Gra | tylko build `1794606036` (Xbox Series 1.0.2.1) |
| Środowisko | VODKA z ViceHook 0.10.0 lub 0.3.3 albo **VISE 0.9.1 (polecane)** |
| Sterowanie | klawiatura i mysz; pad (Xbox, DualShock 4, DualSense) do mapy, karty szczegółów i menu w grze |
| Inne mody | używany z Kerosene i Dispatch Life bez konfliktów. Wspólne klawisze z TrueKeys, patrz wyżej |

Przy innym buildzie wyświetlanie na mapie, synchronizacja i ikony na minimapie same się wyłączają.

## Prywatność i bezpieczeństwo

Mod łączy się z internetem **tylko wtedy, gdy pozwolisz na powiadomienia o nowych wersjach** (`update_check`). Wtedy raz na uruchomienie otwiera swoją stronę na GitHubie. Nie wysyła nic o tobie ani o twojej grze, ale GitHub, jak każda strona, widzi twój adres IP. Niczego nie pobiera i niczego nie instaluje.

Mod czyta pamięć gry, nie zmieniając jej. Dodaje i usuwa własne ikony na mapie i zapisuje tylko w swoim folderze `LeonidaMap`.

## Samodzielna kompilacja

Potrzebujesz Visual Studio Build Tools 2022 (MSVC x64).

1. Uruchom `build-fr\compile-local.cmd`. Wynikiem jest `build-fr\LeonidaNativeMap.asi`.
2. Sprawdź go poleceniem `build-fr\leonida_native_verify.exe <zainstalowany folder LeonidaMap>`.
3. Skopiuj `.asi` do `mods`, a zawartość `assets` do `mods\LeonidaMap`.

Jak dodać kolejny język, opisuje [TRADUIRE.md](TRADUIRE.md#translating-leonida-map-tracker) (po angielsku i francusku).

## Społeczność

Porozmawiaj z nami o modzie na **[serwerze Fluxer](https://fluxer.gg/3ryuSGXq)**: ogłoszenia, pomoc, błędy, pomysły, rozwój i tłumaczenia. Błędy możesz dalej zgłaszać w [Issues](https://github.com/dimouch-design/Leonida-Map-Tracker/issues).

## Licencje i podziękowania

Kod jest na [licencji MIT](LICENSE): oryginalny projekt © LeonidaInteractiveMap Contributors, Leonida-Map-Tracker © Dimouch-Mod. `assets/data/game_items.txt` opiera się na [Save Garage](https://github.com/NotHGM/save-garage) i jest na licencji [GPL-3.0](assets/data/game_items.LICENSE.md).

Dane mapy pochodzą z [MapGenie](https://mapgenie.io/grand-theft-auto-6/maps/leonida) i [Gamersky](https://www.gamersky.com/tools/map/gta6/). Polskie teksty to ich tłumaczenia maszynowe (Argos Translate / OPUS-MT, offline). Płaskie zestawy ikon korzystają z motywów z [Material Design Icons](https://pictogrammers.com/library/mdi/) (© Pictogrammers, [Apache-2.0](licenses/Material-Design-Icons-Apache-2.0.txt)). Pełna lista źródeł i współtwórców jest w [README](README.md#licences-and-credits).

Dane mapy, ikony i grafiki należą do ich właścicieli (MapGenie, Gamersky, Rockstar Games). Projekt nie zawiera plików gry. Nie jest powiązany z Rockstar Games, Take-Two Interactive, MapGenie ani Gamersky. Używasz na własne ryzyko.
