# WavePlayer (C++ / Qt6)

C++/Qt6 port WavePlayer-a. Koristi isti `~/.config/WavePlayer/config.json` i `resume.json`
kao Python verzija, pa se podešavanja i pozicije gledanja prenose.

## Build (Arch)

```
sudo pacman -S --needed qt6-base mpv libtorrent-rasterbar cmake
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build        # self-check za Config i ResumeStore
./build/waveplayer film.mkv
```

Paket: `cd packaging && makepkg -si`

## Faza 1 (urađeno)

mpv embed, kontrole, playlist + M3U, OSD (volume/seek/info/naslov), teme (19),
podešavanja, resume, single-instance, drag & drop, kontekst meni (titlovi, audio,
video, brzina, screenshot), YouTube/HTTP linkovi preko mpv-a (yt-dlp).

## Faza 2 (urađeno)

Torrent streaming (libtorrent 2.x C++ API): magnet i .torrent, samo najveći video
fajl, sequential + prioriteti/deadline-ovi prate poziciju, MP4 moov detekcija,
buffer u seek baru, status overlay, seeding politika, obaveštenje pre prvog torrenta.

## Faza 3 (urađeno)

Pretraga titlova (OpenSubtitles.com/.org, Podnapisi, Subdl, Titlovi.com) sa hash
pretragom i gzip/zip raspakivanjem, TMDb metapodaci (poster, backdrop, ocena,
glumci). Ključevi i provajderi: Podešavanja → Dodaci. Ctrl+Shift+S = titlovi,
meni → Dodaci → Metapodaci filma.

## Faza 4 (urađeno)

MPRIS 2.2 (medijski tasteri, panel widgeti, `playerctl -p waveplayer play-pause`),
gamepad direktno preko evdev-a (bez SDL-a i bez niti, hotplug, mapiranje dugmadi u
meni → Dodaci → Gamepad, auto-repeat za seek/volume), registar imenovanih akcija.
Ako kontroler nije pronađen: `sudo usermod -aG input $USER`.

## Faza 5 (urađeno)

- **YouTube** (Ctrl+Y ili meni → Dodaci): pretraga, URL, playliste, izbor kvaliteta
  (Audio Only … Best). Treba `yt-dlp`; mpv pušta preko njega.
- **Medijska biblioteka** (meni → Dodaci): isti `plugins/media_library.json` kao Python
  verzija; beleži puštanja i poziciju, kategorije Nedavno/Filmovi/Serije/Muzika/Omiljeno,
  dodavanje foldera i ponovno skeniranje.
- **`.so` plugini**: javni API `include/waveplugin.h` (instalira se u
  `/usr/include/waveplayer/`). Plejer učitava `~/.config/WavePlayer/plugins/*.so`
  i `/usr/lib/waveplayer/plugins/*.so`. Uključi/isključi: meni → Dodaci → Plugini
  (`plugins.active.<ime>`, važi posle restarta). Primer: `examples/hello-plugin`
  (gradi se i instalira uz plejer; isključi sa `-DWAVE_BUILD_EXAMPLE_PLUGIN=OFF`).

Python plugini (`.py`) se ne učitavaju — C++ verzija zna samo za `.so`.

## Struktura

| Python | C++ |
|---|---|
| app.py | src/main.cpp |
| core/mpv_engine.py + interfaces.py + ui/engine_bridge.py | src/mpvengine.* |
| core/config.py | src/config.* |
| core/resume_store.py | src/resumestore.* |
| ui/themes.py + styles.py | resources/themes.json, resources/style.qss, src/themes.* |
| core/torrent_engine.py | src/torrentengine.* (bez monitor niti — QTimer u GUI niti) |
| plugins/subtitle_search.py | src/subtitlesearch.* + src/mediautil.* (testirano) |
| plugins/tmdb_metadata.py | src/tmdb.* |
| plugins/mpris_control.py | src/mpris.* |
| plugins/gamepad_control.py | src/gamepad.* + src/gamepaddecoder.* (testirano) |
| plugins/youtube_stream.py + ui/youtube_dialog.py | src/youtube.* (testirano) + src/youtubedialog.* |
| plugins/media_library.py | src/medialibrary.* (testirano) + src/librarydialog.* |
| core/plugin_api.py + plugin_manager.py | include/waveplugin.h + src/pluginmanager.* |
| ui/* | src/*.cpp istog imena |
