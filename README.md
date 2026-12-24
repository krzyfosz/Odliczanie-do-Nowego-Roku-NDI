# Odliczanie do Nowego Roku – NDI®

[English below](#new-year-countdown--ndi)

Prosty program dla Windows, który pokazuje, ile zostało do Nowego Roku, i wysyła ten obraz przez NDI®, np. do Resolume, OBS lub vMixa.

![Okno programu](docs/okno-pl.png)

## Co potrafi

- Odlicza dni, godziny, minuty i sekundy. Ostatnie 10 sekund to duże, pulsujące cyfry, a o północy pojawiają się życzenia i konfetti.
- Bierze czas z serwerów NTP. Serwer można wybrać lub wpisać własny. Bez internetu liczy według zegara komputera i ostrzega na czerwono.
- Ma wybór strefy czasowej i roku.
- Wysyła obraz z przezroczystym tłem (kanał alfa) albo na wybranym kolorze, w dowolnej rozdzielczości, także pionowej.
- Pozwala ustawić czcionki, kolory, napisy i własne logo PNG.
- Ma tryb testowy, który odgrywa ostatnie 15 sekund.
- Działa po polsku i angielsku, w trybie jasnym i ciemnym.

## Uruchomienie

Potrzebny jest 64-bitowy Windows 10 lub 11. Niczego nie trzeba instalować.

1. Pobierz [paczkę ZIP (wersja 2.2)](https://github.com/krzyfosz/Odliczanie-do-Nowego-Roku-NDI/raw/main/pobierz/Odliczanie-NDI.zip) i rozpakuj ją. `Odliczanie NDI.exe` i `Processing.NDI.Lib.x64.dll` trzymaj w jednym folderze.
2. Uruchom program. Jest niepodpisany, więc Windows może zapytać o zgodę.
3. W odbiorniku wybierz źródło NDI „NAZWA-KOMPUTERA (Odliczanie)”.

`{rok}` w napisie lub życzeniach zamienia się na wybrany rok.

Ustawienia są w `%LOCALAPPDATA%\OdliczanieNDI`. Jeśli program nagle się zamknie, przy następnym uruchomieniu zapisze obok siebie plik `dziennik awarii.txt`.

## Budowanie

Kod to jeden plik C++ (Win32 i GDI+), budowany w Linuksie kompilatorem MinGW-w64:

```sh
sudo apt install g++-mingw-w64-x86-64
cp /ścieżka/do/Processing.NDI.Lib.x64.dll src/
sh src/build.sh
```

Biblioteki `Processing.NDI.Lib.x64.dll` nie ma w repozytorium. Pochodzi z NDI SDK, które można pobrać z [ndi.video](https://ndi.video/).

## Wsparcie

Program jest darmowy. Jeśli się przydał, możesz [postawić kawę](https://buycoffee.to/programiki).

---

# New Year Countdown – NDI®

A simple Windows program that shows the time left until the New Year and sends the picture over NDI®, for example to Resolume, OBS or vMix.

![Program window](docs/window-en.png)

## Features

- Counts days, hours, minutes and seconds. The last 10 seconds are large pulsing digits, and midnight brings a greeting and confetti.
- Takes the time from NTP servers. Pick one or type your own. Without internet it uses the computer clock and shows a red warning.
- Lets you choose the time zone and the year.
- Sends a transparent background (alpha channel) or a solid colour, at any resolution, portrait included.
- Fonts, colours, texts and your own PNG logo can be set.
- Has a test mode that plays the last 15 seconds.
- Works in Polish and English, in light and dark mode.

## Running

Requires 64-bit Windows 10 or 11. Nothing needs to be installed.

1. Download the [ZIP package (version 2.2)](https://github.com/krzyfosz/Odliczanie-do-Nowego-Roku-NDI/raw/main/pobierz/Odliczanie-NDI.zip) and unpack it. Keep `Odliczanie NDI.exe` and `Processing.NDI.Lib.x64.dll` in the same folder.
2. Run the program. It is not signed, so Windows may ask for confirmation.
3. In your receiver, pick the NDI source "COMPUTER-NAME (Countdown)".

`{rok}` in the text or greeting is replaced with the selected year.

Settings are stored in `%LOCALAPPDATA%\OdliczanieNDI`. If the program closes unexpectedly, the next start writes `dziennik awarii.txt` (a crash log) next to it.

## Building

The code is a single C++ file (Win32 and GDI+), built on Linux with MinGW-w64:

```sh
sudo apt install g++-mingw-w64-x86-64
cp /path/to/Processing.NDI.Lib.x64.dll src/
sh src/build.sh
```

`Processing.NDI.Lib.x64.dll` is not in this repository. It comes from the NDI SDK, available at [ndi.video](https://ndi.video/).

## Support

The program is free. If it helped you, you can [buy me a coffee](https://buycoffee.to/programiki).

---

NDI® is a registered trademark of Vizrt NDI AB. [ndi.video](https://ndi.video/)

Program nie jest produktem Vizrt NDI AB ani nie jest przez tę firmę polecany. / This program is not a product of Vizrt NDI AB and is not endorsed by that company.
