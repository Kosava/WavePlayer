# WavePlayer

WavePlayer is a Linux media player built with C++20, Qt 6 and libmpv. Play local files, network streams and playlists, search for subtitles, and pick up where you left off. The player runs natively on Wayland.

![WavePlayer fullscreen controls in the Rose Gold theme](docs/fullscreen-rose-gold.png)

Move the pointer in fullscreen to reveal the controls. Hover over the timeline to preview a timestamp, drag to seek, or use the ten-second skip buttons. The controls and information panel follow the selected theme.

## Install on Arch Linux

Download the x86-64 package from [Releases](https://github.com/Kosava/WavePlayer/releases). From the download directory, run:

```bash
sudo pacman -U ./waveplayer-2.0.0-17-x86_64.pkg.tar.zst
```

To build and install the package from source instead, install the Arch build tools and run `makepkg` as your regular user:

```bash
sudo pacman -S --needed base-devel git
git clone https://github.com/Kosava/WavePlayer.git
cd WavePlayer/packaging
makepkg -si
```

The PKGBUILD uses the source files in the parent directory. Keep the full checkout when building.

## Start watching

```bash
waveplayer
waveplayer "Movie.mkv"
waveplayer --new-instance "Another movie.mp4"
```

Drop files onto the window or open an M3U playlist. WavePlayer remembers your playback position and subtitle selection for each video. When you resume, it replays the previous three seconds for context. [See the resume overlay](docs/nastavak.png).

| Key | Action |
| --- | --- |
| Space | Play or pause |
| F or F11 / Esc | Toggle fullscreen / leave fullscreen |
| Left / Right | Seek backward / forward |
| Up / Down / M | Raise volume / lower volume / mute |
| I or O | Toggle playback information |
| L | Show or hide the playlist |
| P / N | Previous / next item |
| A / S | Cycle audio / subtitle tracks |
| Ctrl+Shift+S | Search for subtitles |
| Ctrl+Y | Open YouTube search |
| R / Home | Restart from the beginning / stop |

### Playback information

![Playback information with sample data](docs/info-rose-gold.png)

Automatic hardware decoding uses mpv's `auto-safe` mode. Press **I** and check **Dekodiranje** to see the active decoder. CPU indicates software decoding. A dash means the information is unavailable.

### Subtitles

![Subtitles with a separate translucent background for each line](docs/tv-titlovi.png)

Drop a subtitle onto the video or press **Ctrl+Shift+S**. WavePlayer checks nearby files such as `Movie.sr.srt` alongside `Movie.mkv`. It also supports Podnapisi, OpenSubtitles.com, Subdl and Titlovi.com. The legacy OpenSubtitles.org provider is disabled by default.

Configure providers and credentials under **Settings → Add-ons** (`Podešavanja → Dodaci`). OpenSubtitles.com requires your own API key. For ZIP downloads, WavePlayer checks episode numbers and language hints and prompts you when several candidates tie.

#### Croatian to Serbian subtitles

The bundled Jezičar plugin translates Croatian text subtitles to Serbian offline, in Latin or Cyrillic script. It is off by default. Enable it under **Dodaci → Plugini** and restart the player. Croatian `.srt`, `.vtt`, `.ass`, `.ssa` and text `.sub` files are then translated when they load. The original file is never changed and stays in the subtitle list, so **S** switches between the two. Subtitles embedded in the video are not translated.

### Library and integrations

- Scan folders in the background, browse recent items and favorites, and look up movie details with a TMDb API key.
- Install `yt-dlp` for YouTube search, playlists and quality selection.
- Use desktop media keys, an evdev gamepad or MPRIS commands such as `playerctl -p waveplayer play-pause`.
- Open magnet links and torrent files with libtorrent. WavePlayer prioritizes the largest video and buffers around playback. Stop cancels the transfer. If delete-on-close is enabled, cleanup happens when the application exits.

## Build and test

For a local development build on Arch Linux:

```bash
sudo pacman -S --needed base-devel cmake boost rust qt6-base qt6-wayland qt6-svg mpv libtorrent-rasterbar zlib libsecret
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/waveplayer
```

## Interface language

The interface is available in Serbian, English, German, Russian, Italian and Spanish. It follows the system language by default; choose another one under **Settings → Interface → Language** and restart the player. System languages without a translation use English, while Croatian and Bosnian use Serbian. The Jezičar plugin has a Serbian interface.

Translations are in [`resources/i18n.json`](resources/i18n.json), keyed by the Serbian source text. `test_i18n` checks that every interface text has a complete translation.

## Settings and privacy

WavePlayer stores settings, playback progress and the media library under `$XDG_CONFIG_HOME/WavePlayer` (normally `~/.config/WavePlayer`). The profile directory uses mode 0700 and private JSON files use 0600. Network addresses are excluded from recent files. Stream progress uses a hash of the URL, and MPRIS identifies remote media as “Stream”.

Passwords and API keys use `secret-tool` from `libsecret` and an unlocked Secret Service provider. Existing credentials are migrated after a successful read-back. If the service is unavailable, existing plaintext credentials remain in the private profile and new credentials are available only for the current session.

## Native plugins

The Jezičar plugin lives in `plugins/jezicar` and needs Rust to build. Pass `-DWAVE_BUILD_JEZICAR_PLUGIN=OFF` to skip it. Its core and dictionaries come from [Jezičar](https://github.com/Kosava/Jezicar) and are licensed under GPL-3.0-or-later. Update them with `plugins/jezicar/sync.sh /path/to/jezicar`.

See [the public API](include/waveplugin.h) and [the Hello example](examples/hello-plugin). WavePlayer loads native Qt plugins from `~/.config/WavePlayer/plugins/` and `/usr/lib/waveplayer/plugins/`. Only install plugins you trust.

Declare `Q_PLUGIN_METADATA(IID WavePlugin_iid FILE "metadata.json")` and set the metadata name to match `name()`, for example `{"name":"Hello"}`. Rebuild older plugins without this metadata. Plugin activation changes take effect on restart. Pass `-DWAVE_BUILD_EXAMPLE_PLUGIN=OFF` to CMake to omit the example.

## License

[MIT](LICENSE). The Jezičar plugin in `plugins/jezicar` is licensed separately under [GPL-3.0-or-later](plugins/jezicar/LICENSE).
