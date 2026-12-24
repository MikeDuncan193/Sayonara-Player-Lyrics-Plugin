[简体中文](README.md) | **English**

# Sayonara Live Lyrics · Real-time Lyrics

A real-time lyrics plugin for [Sayonara Player](https://sayonara-player.com/): it follows playback to highlight the current line, scrolls smoothly, and fetches synchronized lyrics from local `.lrc` files or [LRCLIB](https://lrclib.net/).

![Dark theme preview](docs/preview.png)

The light theme automatically uses Sayonara's palette:

![Light theme preview](docs/preview-light.png)

## Features

- **Real-time sync**: player position updates are interpolated with a local monotonic clock and refreshed every 40 ms; the current line is centered and highlighted, with a progress bar for that line.
- **Lyrics sources**: first looks for a sidecar `.lrc` next to the audio file: an exact audio-filename match (including `<audio filename>.lrc`), then metadata-based `artist-title.lrc` or `title-artist.lrc` names (case-insensitive, ignoring whitespace and common hyphen/dash differences); then a 30-day cache, and finally LRCLIB.
- **LRCLIB matching**: calls the exact-match `/api/get` endpoint first, falls back to `/api/search` on 404, and scores candidates by title, artist, album, duration, and whether synchronized timestamps are available. Honors `Retry-After`, and serializes and throttles requests.
- **Uses the host proxy**: `QNetworkAccessManager` uses Sayonara's `QNetworkProxy::applicationProxy()` setting, so proxies do not need to be configured again in the plugin.
- **Timestamps**: supports `[mm:ss.xx]`, `[mm:ss.xxx]`, `[mm:ss:xx]`, `[hh:mm:ss.xxx]`, multiple timestamps on one line, `[offset:]`, `[ti:]`, `[ar:]`, and other tags; Enhanced LRC `<mm:ss.xx>` word tags are stripped (sync is line-based, not per-word karaoke).
- **Interaction**: click a synced lyric line to seek; use the mouse wheel to browse lyrics and automatically return to the current line after about 3.5 seconds; plain lyrics can be scrolled with the wheel.
- **Narrow-window support**: long lyric lines wrap to the available width; a wrapped line stays highlighted as one block and following lyrics shift down instead of overlapping.
- **Calibration**: use `−0.5s` / `+0.5s` to fine-tune the offset, which is **remembered per song**; click the offset value in the middle to reset it. Range: ±60 seconds.
- **Manual selection**: `重新匹配` (Re-match) ignores the cache and queries LRCLIB again; `本地文件` (Local file) lets you choose any `.lrc` / `.txt` file.
- **Theme-aware**: all painting uses the host `QPalette`, matching Sayonara's light/dark skins; includes a loading animation and empty/error states.
- **Uncluttered panel**: the song title, artist, and album already shown at the top of the player are not repeated in the lyrics pane.
- **Non-blocking UI**: network access is asynchronous and cancelable; changing songs aborts the old request, so stale responses cannot overwrite the new song.
- **Works offline**: local `.lrc` files and cached results still display without a network connection.

## Why is a host patch needed?

Sayonara 1.12.0-stable1's `PlayerPlugin` is an **in-process plugin** system (volume, equalizer, bookmarks, etc.) with no upstream entry point for loading third-party `.so` files. This project therefore has two parts:

1. `src/` + `sdk/`: the actual Qt plugin `libsayonara-live-lyrics.so`, which depends only on a tiny `PlaybackBridge` interface.
2. `patches/sayonara-external-player-plugins.patch`: adds about 500 lines to Sayonara for an external-plugin discovery mechanism and wrapper, so any lyrics plugin implementing this SDK interface can appear in the **Plugins** menu. Sayonara's own `PlayManager`, playlist, and UI logic do not need to change.

The patch targets Sayonara Player **1.12.0-stable1** (commit `f9cd12c227af2709801776781b60f4e603edd4d5`, December 2026). If it no longer applies after a host upgrade, first check the upstream `Application::initPlugins` and the plugin base class.

## Build and installation

### Requirements

- Linux (the same platforms as Sayonara 1.12; Wayland/X11 both work; uses Qt Widgets only for the UI)
- A working Sayonara Player 1.12.0-stable1 source tree and its dependencies
- CMake ≥ 3.16 and a C++17 compiler
- Qt **matching the host version** (Sayonara 1.12 uses Qt 5; verified with Qt 5.15.18 and Qt 6.12.1)
- The plugin itself needs QtCore / QtWidgets / QtNetwork; tests additionally need QtTest

### Step 1: Apply the plugin-loader patch to the host

```bash
git clone https://gitlab.com/luciocarreras/sayonara-player.git
cd sayonara-player
git checkout f9cd12c227af2709801776781b60f4e603edd4d5

/path/to/sayonara-live-lyrics/scripts/integrate-host.sh "$PWD"
# Equivalent to: git apply /path/to/sayonara-live-lyrics/patches/sayonara-external-player-plugins.patch
```

Then configure, build, and install Sayonara normally according to its [INSTALL.md](https://gitlab.com/luciocarreras/sayonara-player/-/blob/master/INSTALL.md). The files added by the patch are picked up automatically by the upstream `GLOB_RECURSE` in `src/Gui/CMakeLists.txt`, so no CMake changes are needed.

`integrate-host.sh` is idempotent; if the working tree has conflicts or the patch is already applied, it reports that clearly instead of modifying files twice.

### Step 2: Build and install the plugin

In the `sayonara-live-lyrics` directory:

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DSAYONARA_LYRICS_QT_MAJOR=5 \
  -DBUILD_TESTING=OFF

cmake --build build

# Installs to ~/.local/lib/sayonara/plugins (discovered automatically by the loader)
cmake --install build --prefix "$HOME/.local"
```

Notes:

- `SAYONARA_LYRICS_QT_MAJOR=5` or `6` must match the Qt major version used by Sayonara. `AUTO` (the default) prefers Qt5; **do not** load a Qt6-built plugin into a Qt5 Sayonara—Qt plugin ABIs are incompatible.
- If Qt is not in CMake's default search path, add `-DCMAKE_PREFIX_PATH=/path/to/Qt/5.15.x/gcc_64`.
- For a system-wide install, use `sudo cmake --install build --prefix /usr/local` (installs into `/usr/local/lib/sayonara/plugins`).
- For development, you can skip installation and run directly:

  ```bash
  SAYONARA_PLAYER_PLUGIN_PATH="$PWD/build" sayonara
  ```

After starting Sayonara, select **实时歌词** (Live Lyrics) from the **Plugins** menu. The selected plugin is remembered on the next launch.

### Loader search paths

Scanned in order (for a duplicate `pluginId`, only the first occurrence is loaded):

1. `SAYONARA_PLAYER_PLUGIN_PATH` (`:`-separated)
2. `$XDG_DATA_HOME/sayonara-player/plugins` (default: `~/.local/share/sayonara-player/plugins`)
3. `$XDG_DATA_HOME/../lib/sayonara/plugins` and `../lib64/sayonara/plugins` (so `--prefix ~/.local` works)
4. `sayonara-player/plugins` under each `XDG_DATA_DIRS` entry
5. `<Sayonara executable directory>/../lib{,64}/sayonara/plugins`
6. Qt's `LibrariesPath/sayonara/plugins` (Debian/Ubuntu multiarch paths), plus `/usr/local/lib{,64}/sayonara/plugins` and `/usr/lib{,64}/sayonara/plugins`

Only shared libraries whose metadata `IID` is `com.sayonara-player.plugins.LiveLyrics/1.0` are instantiated. Loading failures are written to `qWarning` logs.

## Usage

The plugin's UI strings are in Chinese; the quoted labels below are the original button texts, with English explanations.

1. Play a song. The plugin immediately looks for sidecar `.lrc` files next to the audio: first an exact-name file (for example, `夜曲.flac` → `夜曲.lrc` or `夜曲.flac.lrc`), then metadata-based `artist-title.lrc` / `title-artist.lrc` names (for example, `周杰伦 - 夜曲.lrc` or `夜曲 – 周杰伦.lrc`); if none exists, it displays “正在寻找歌词…” (Looking for lyrics…).
2. If neither local files nor the cache contain lyrics, the plugin queries LRCLIB in the background. When a match is found, lyrics appear; on failure, the reason and a retry entry point are shown.
3. Synced lyrics highlight and center as playback advances:
   - **Click a line**: `PlayManager::seekAbsoluteMs` seeks to that line (taking the user's offset into account).
   - **`−0.5s` / `+0.5s`**: makes lyrics earlier/later by 0.5 seconds, respectively; the offset is saved per song in `live-lyrics.ini` in the config directory.
   - **`重新匹配` (Re-match)**: ignores the local cache and queries LRCLIB again; existing lyrics are not cleared if the refresh fails.
   - **`本地文件` (Local file)**: manually choose an `.lrc` or plain-text file; oversized files are rejected.
4. Plain-text lyrics (without timestamps) are centered and scrollable with the mouse wheel, but cannot auto-follow or be clicked to seek.

The lyrics source and “Synced / Plain text” status appear in the badge at the top right; hover over it to see the full source.

## Lyrics matching details

- `[offset:N]` follows the LRC convention: **a positive value makes lyrics appear earlier** (internally using `timestamp - N`). The manual offset in the UI works the other way: `+0.5s` makes lyrics appear later. The two do not conflict.
- Duration comes from `PlayManager::currentTrack().durationMs()` and is used for exact matching and the last line's progress.
- The online cache lives at `QStandardPaths::CacheLocation/sayonara-live-lyrics/<sha1>.json` and is valid for 30 days; each cache file is keyed by a fingerprint of title/artist/album/duration (seconds).
- LRCLIB's `User-Agent` defaults to `SayonaraLiveLyrics/1.1.0 (Sayonara Player plugin)`. Packagers can override it with `SAYONARA_LYRICS_USER_AGENT` using an identifier that includes a project homepage or contact information ([LRCLIB's client identification requirements](https://lrclib.net/docs)).
- Requests are strictly sequential; at least 250 ms between requests; 15-second timeout; on `429`, `Retry-After` (seconds or HTTP date) is parsed and no requests are sent during the cooldown.
- If the exact match fails, the plugin automatically tries the `track_name` + `artist_name` search endpoint and prefers records with `syncedLyrics`, matching title/artist, and a duration difference of ≤ 2 seconds.

## Development and testing

```bash
# Build tests and the standalone preview with Qt 6
# (Qt 5 also works; omit CMAKE_PREFIX_PATH in that case)
cmake -S . -B build-dev -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DSAYONARA_LYRICS_QT_MAJOR=6 \
  -DBUILD_TESTING=ON -DBUILD_PREVIEW=ON
cmake --build build-dev

QT_QPA_PLATFORM=offscreen ./build-dev/sayonara_live_lyrics_tests
QT_QPA_PLATFORM=offscreen ./build-dev/sayonara_live_lyrics_view_tests
./build-dev/sayonara_live_lyrics_preview            # interactive demo
QT_QPA_PLATFORM=offscreen ./build-dev/sayonara_live_lyrics_preview \
  --width 420 --height 350 --screenshot docs/preview.png
```

- Test coverage: LRC multiple timestamps/ordering, positive and negative `[offset:]` semantics, hour and millisecond formats, Enhanced LRC stripping, empty lines, plain text/BOM/CRLF, line lookup boundaries, URL encoding, duration/artist filtering, search scoring, case-insensitive exact `.lrc` lookup and `artist-title` / `title-artist` metadata-based lookup, synchronous delivery of local lyrics, and a lyrics-view regression test for wrapped rendering of long lines in a narrow window.
- `preview/Main.cpp` is a standalone mock host that does not depend on Sayonara's internal classes, for taking screenshots and debugging the lyrics widget. It loads `assets/demo-song.lrc` by default (the demo text is original placeholder lyrics).
- On machines without system CJK fonts, pass `--font /path/to/CJK-font.ttf` or set `SAYONARA_PREVIEW_FONT` when running the preview; the real Sayonara uses the system/desktop fonts.

### Project layout

| Path | Purpose |
| --- | --- |
| `sdk/` | Minimal host/plugin boundary: `PlaybackBridge` + `PluginInterface` |
| `src/LrcParser.*`, `src/LrcDocument.*` | Pure C++/Qt parsing and time lookup for LRC, Enhanced LRC, and plain text |
| `src/LyricsTypes.*` | Track metadata, result/error types, stable track fingerprinting |
| `src/LyricsRepository.*` | Local file / cache / LRCLIB async lookup, scoring, rate limiting, and caching |
| `src/LyricsView.*` | Custom-painted lyrics canvas: current line, smooth scrolling, wheel, click, theme, loading/error states |
| `src/LyricsWidget.*` | Source badge, buttons, offset persistence, playback position interpolation, signal connections |
| `src/LiveLyricsPlugin.*` | Qt plugin entry point (`Q_PLUGIN_METADATA` + `Q_INTERFACES`) |
| `patches/sayonara-external-player-plugins.patch` | Loader / bridge / application-registration patch for Sayonara 1.12 |
| `preview/`, `assets/` | Standalone demo program and demo LRC |
| `test/` | Core logic unit tests and lyrics-view regression tests |
| `scripts/integrate-host.sh` | Safe, idempotent application of the host patch |

## Verification notes

- Both Qt 6.12.1 and Qt 5.15.18 builds compile successfully, and all 19 core unit tests plus the lyrics-view regression test pass.
- The patch was applied to and built with the full Sayonara Player 1.12.0-stable1 source. Launched in an isolated headless XDG environment, the loader automatically discovered the `.so` from `$XDG_DATA_HOME/../lib/sayonara/plugins`; the logs showed `Loaded external Sayonara plugin "LiveLyrics"` and `Initialized external Sayonara plugin "LiveLyrics"` (the widget was created and shown).
- Live LRCLIB integration was tested: the exact-match endpoint returned a synchronized timeline; after deliberately supplying a mismatched duration, the 404 from `/api/get` automatically fell back to `/api/search` and returned synchronized lyrics.

## Known limitations

- Line-level sync only; no per-word karaoke highlighting (Enhanced LRC word tags are stripped).
- Embedded lyrics tags in audio files are not read; local sources are limited to sidecar `.lrc`, `<audio filename>.lrc`, metadata-based `artist-title.lrc` / `title-artist.lrc`, manual selection, and the cache.
- There is no manual search UI by song title/artist; matching is automatic from the current track's metadata.
- Network features require access to `https://lrclib.net`; LRCLIB's lyrics coverage and content are determined by that service.
- The patch is tied to the Sayonara 1.12.0-stable1 source layout; if upstream changes the `PlayerPlugin` or `PlayManager` interfaces, the patch may need to be regenerated or adapted.
- The host loader provides no sandbox: installing a `.so` means trusting the plugin to run with your user privileges.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE). The demo lyrics in this project are original placeholder content; lyrics in LRCLIB belong to their respective rights holders.
