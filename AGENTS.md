# ISO GrowingPlayer — stan projektu i instrukcje dla kolejnego modelu

Stan na 2026‑12‑05, wersja **0.5** (0.4 pominięte na życzenie właściciela; 0.3 była pierwszą publiczną). Właściciel pisze po polsku i tak należy mu odpowiadać.

## Co to jest

Odtwarzacz powtórek dla nagrań z ISO Recordera (`D:\opencode\iso recorder`, tylko wzorzec — domyślnie tylko do czytania).
C++20, Qt 6 Widgets; dekodowanie libavcodec + dav1d (z pakietu GStreamera), wyjście NDI i odsłuch przez GStreamer.
(Zakaz zmian w ISO Recorderze dotyczył zadania 0.1; zmiany tam rób tylko na wyraźną prośbę właściciela.)
Wygląd i konwencje jak w ISO Recorderze.

## Zasady (ustalone z właścicielem)

- Wersje: start 0.1, przyrost co 0.1; każda wersja to commit, tag `vx.y`, push i Release (instalator + przenośny ZIP)
  w **publicznym** repo `studiokrause/iso-growingplayer`. Publiczna historia zaczyna się od 0.3 (2026‑11‑30); wcześniejsza
  jest w prywatnym `studiokrause/iso-growingplayer-private` — niczego z niej nie wypychaj do publicznego repo.
- Opisy PR i wydań na GitHubie po angielsku; przy każdej publikacji co najmniej jeden zrzut ekranu.
- Commity jako `studiokrause <15332134+studiokrause@users.noreply.github.com>`, bez polskich znaków w wiadomościach.
  Prywatny adres e‑mail właściciela nie może trafić do repo, programu ani notatek wydania — przed pushem przejrzyj diff.
  PR scalaj z `--author-email 15332134+studiokrause@users.noreply.github.com` i sprawdź `git log --format="%ae %ce"`.
- Autorzy: „Studio Krause + Claude”, bez adresu. Licencja: MIT (`LICENSE`).
- Interfejs w jednym języku naraz (EN domyślnie, PL, DE, ES, IT, FR): każdy nowy napis przez `T("…")` + wiersz w
  `src/core/Lang.cpp` z pięcioma tłumaczeniami. README i CHANGELOG po angielsku.
- Program startuje zmaksymalizowany (z `--script` / `--screenshot` ma stałe 1600×900).
- Ekran powitalny (od 0.2): `app/Splash.*` — okno Win32 w osobnym wątku, 2,5 s. **Splashe programów z serii ISO mają
  być spójne** (wymaganie właściciela). Wzorzec układu to splash ISO Recordera: ciemna lewa strona; tytuł 45 px od x=42
  (linia bazowa 186); kreska i numer wersji; na dole po lewej „MIT LICENSED” i cztery szare wiersze; po prawej hasło
  rozstrzelonymi literami; ikona 42 px w prawym górnym rogu; bez pomarańczowych elementów. W playerze dodatkowo:
  czerwony znak „REPLAY” po lewej u góry, podtytuł pod tytułem, kreska zielona (kolor PLAY), wiersz o tym, że to
  program towarzyszący ISO Recordera. Motyw: kobieta w słuchawce z mikrofonem przy klawiaturze, na monitorze zrzut
  programu, za oknem to samo wydarzenie sportowe co na zrzucie. **Nowy splash pokaż właścicielowi przed wydaniem.**
  `res/splash.png` składa `scripts\make_splash.py` z `art/splash_art.jpg`, `docs/screenshot.png` (wstawiany w ekran
  monitora; rogi w stałej `SCREEN`) i numeru wersji — **po zmianie wersji uruchom skrypt**.
- `docs/screenshot.png`: pozorowana relacja — zmyślony mecz (obrazy z Magnific, Nano Banana 2.1, bez prawdziwych
  znaków), nagrania udawane przez ffmpeg (fragmentowany MP4 + pliki opisu), wszystkie stany listy naraz. Generowanie
  obrazów kosztuje (65 kredytów za obraz) — tylko na prośbę właściciela.
- Dokumentacja `docs/Remote-Control.md` idzie do paczki i jako plik do Release.
- Ikona: `res/icon_source.png` (od właściciela) → `scripts\make_icon.ps1`.
- Biblioteki w paczce: `THIRD-PARTY-NOTICES.md` + folder `licenses\` (składa `scripts\package.ps1`). Po zmianie wersji
  Qt / GStreamera popraw numery i linki w notatkach i README; żadnych wtyczek GPL w paczce.
- Zabijaj tylko procesy, które sam uruchomiłeś; testy używają `ISOGP_PROFILE` / `ISOREC_PROFILE`.

## Dokumentacja

`README.md` (splash, zrzut, spis i odnośniki — układ jak w ISO Recorderze), `docs/User-Guide.md` (obsługa),
`docs/Remote-Control.md` (OSC, MIDI, Stream Deck). Opis działania funkcji dopisuj do instrukcji, nie do README.
`docs/splash.png` to kopia `res/splash.png` (robi ją `make_splash.py`), `docs/icon.png` — kopia `res/icon.png`.

## Układ kodu

```
src/media/FileReader   odczyt z pełnym współdzieleniem (nie blokuje nagrywarki)
src/media/*Demux       własne czytniki MP4/MOV, MKV, TS dla rosnących plików
src/media/MediaFile    indeks próbek jednego pliku (wątkowo bezpieczny)
src/media/Decoder      FrameSource (dowolna klatka) i AudioSource (dowolna prędkość)
src/media/Outputs      NDI i odsłuch (GStreamer)
src/core/Library       folder, pliki opisu, wątek indeksujący
src/core/Player        silnik odtwarzacza: wątek, zegar, bufor, cięcie na następny klip (dwie instancje)
src/core/Playlist      markery i sterowanie playlistą
src/core/AppCore       wszystko poza oknem (okno można zbudować od nowa przy zmianie języka)
src/core/Thumbnailer   miniatury listy w tle;  media/Thumbnail  klatka ze środka pliku
companion/isogrowingplayer   moduł Bitfocus Companion (Node; test/module.test.js, test/e2e.mjs)
src/app/Shortcuts      mapa i edytor skrótów (kopia z ISO Recordera - poprawki przenoś w obie strony)
src/core/Verify        narzędzia testowe --verify / --follow
src/app/RemoteControl  OSC (QUdpSocket) i MIDI (winmm): polecenia, informacja zwrotna, MIDI learn;  core/Osc  kodek
src/app/*              okno, lista plików, widżety, okna dialogowe
```

## Pułapki, które już kosztowały czas

1. **mp4mux (growing) nie wpisuje czasem rozmiaru ostatniej próbki fragmentu** — rozmiar wynika z położenia następnych
   danych / `moof` (`Mp4Demux::parseMoof`). Bez tego indeks gubi klatkę i wszystko dalej jest przesunięte.
2. **mp4mux (growing) oznacza zwykłe klatki jako kluczowe** (brak flag = domyślne z `trex`) — klatki kluczowe ustala się
   ze strumienia (`bitstreamKey`). Bez tego skoki pokazują zły obraz i dekoder ciągle zaczyna od nowa (zacięcia).
3. Układ rosnącego MP4: `ftyp, free, mdat, moov, [free, mdat, moof]…`; po zamknięciu pierwszy `mdat` obejmuje całość i na
   końcu jest pełny `moov` (położenia próbek się nie zmieniają). Pozycję czytania przesuwaj tylko za poprawny moov/moof.
4. **`ndisinkcombiner` ignoruje zmianę formatu obrazu** — `NdiOutput` tworzy źródło od nowa.
5. FFmpeg z pakietu GStreamera nie ma sprzętowego dekodowania ani programowego dekodera AV1 (stąd dav1d).
6. Przy rosnącym pliku dekodera nie wolno opróżniać w trakcie odtwarzania: zapas przy końcu musi być większy niż liczba
   klatek trzymanych w dekoderze (`Player::tick`, `margin` i `kDecoderReserve`).
7. Rozmiar pliku w trakcie zapisu bierz z uchwytu (`GetFileSizeEx`), nie z katalogu.
8. PowerShell: `[Math]::Max(0, x)` wybiera przeciążenie całkowitoliczbowe — pisz `0.0`.
9. Bash w tym środowisku skraca `\\` w heredoc — większe zmiany rób skryptem Pythona zapisanym narzędziem do plików.

## Skróty klawiszowe

Tabela działań: `kKeyActions` w `MainWindow.cpp` (identyfikator, grupa, nazwa, polecenie `command()`, domyślne klawisze).
Nowe działanie = wiersz w tabeli + tłumaczenia; klawiatura woła te same polecenia co przyciski i zdalne sterowanie.
Zapis: rejestr `…\shortcuts\<id>`, tylko różnice względem domyślnych. Test: `tests\ui_test.ps1` (polecenie `bind`).

## Źródła, prędkość playlisty, objaśnienia

- Źródła = folder + `Settings::files` (pliki dodane pojedynczo, `Library::setExtraFiles`; pliki opisu czytane z ich folderów).
- Prędkość playlisty ustawiaj tylko przez `PlaylistRunner::setSpeed` (zapamiętuje wybór; `Cue::keepSpeed` przy cięciu).
- **Auto play after double click** (`Settings::autoPlayFiles` / `autoPlayList`, pola pod listami) dotyczy tylko dwukliku
  myszą; polecenia zdalne i menu kontekstowe go nie czytają. Test: polecenie `dblclick files|clips N`.
- Objaśnienia przycisków: `MainWindow::updateTooltips` (tabela przycisk → działanie) — nowy przycisk dopisz tam.
  Lista plików: `tipAt` w `FileList.cpp`, geometria wspólna z rysowaniem (`areas`).

## Moduł Companion

Nowe polecenie OSC dopisz też w module (`src/main.js`, `presets.js`) i w testach. Wersja modułu (package.json,
manifest.json, package-lock.json) = wersja programu + `.0`; `scripts\package.ps1` buduje paczkę i kładzie ją w `dist\`
oraz w folderze programu. Wydanie ma cztery pliki: instalator, ZIP, moduł `.tgz`, `Remote-Control.md`.

## Zdalne sterowanie

Wymaganie właściciela: „koniecznie: sterowanie MIDI i OSC”. Port OSC 8100 (ISO Recorder ma 8000), domyślnie wyłączone.
Wszystko idzie przez `RemoteControl::runCommand` → te same działania co przyciski (`MainWindow::command`). Nowe polecenie:
dopisz w `runCommand`, w tabeli `commands()` (tylko na końcu grupy przycisków przesunie domyślne nuty — dopisuj przed
suwakami i popraw tabelę w `docs/Remote-Control.md`), tłumaczenia w `Lang.cpp`, informacja zwrotna w `snapshot()`.
Na komputerze właściciela jest nanoKONTROL2 — testy mogą otworzyć wejście, nie wysyłaj do niego niczego bez zgody.
Zdalne sterowanie jest sekcją Ustawień (`RemoteEditor` w `Dialogs.cpp`) — właściciel nie znalazł go, gdy było tylko
osobnym oknem.

## Testy

Patrz tabela w `README.md`. Przed wydaniem uruchom wszystkie, na paczce z `-Exe dist\IsoGrowingPlayer\IsoGrowingPlayer.exe`.
`ffmpeg` jest w `D:\VideoTools\ffmpeg` (dodaj do `PATH`).

## Propozycje dla ISO Recordera (nie wdrożone — wymagają zgody właściciela)

- zapisywać plik opisu także przy pauzie i wznowieniu (teraz przerwy trafiają tam dopiero przy nowej części / stopie);
- poprawić oba błędy z pułapek 1–2 (dotyczą też innych programów czytających rosnący MP4/MOV).

## Możliwe następne etapy

Odtwarzanie wstecz, przełączanie kamer po czasie zegarowym, markery przez granicę części,
eksport klipów, dekodowanie sprzętowe.

## 0.5

- Markery ISO Recordera: `Sidecar::markers` → `ClipInfo::markers`; polecenie `recmarker prev|next|add` (`MainWindow::recorderMarker`).
  Marker przez granicę części = dwie pozycje playlisty (`addSpan`), bez zmian w silniku.
- Paczka: biblioteki Visual C++ obok EXE (jak ISO Recorder 3.7).
- Znany błąd testu: `remote_test.ps1` „seek 2.0 (float)” daje 1.96 (jedna klatka); występuje też w 0.3.

