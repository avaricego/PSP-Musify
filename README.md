# musify.

**A modern music experience for a legendary handheld.**

Musify is a Spotify-inspired offline music player for the Sony PlayStation Portable (PSP), featuring a modern dark interface, green accents, dynamic album artwork, and advanced playback functionality designed for legacy hardware.

**Current Version:** v1.9.3 — First Public Release

This release marks the completion of the private beta development phase and the first public release of Musify.

## Features

### Interface and Music Library

- **Home** — Quick access to Liked Songs, Shuffle All, recently played albums, album carousels, and artist carousels.
- **Search** — Built-in on-screen keyboard with uppercase, lowercase, numeric, and special character layouts. Search for songs, albums, and artists as you type.
- **Your Library** — Browse playlists, liked songs, albums, artists, and individual tracks.
- **Dynamic Mini Player** — Automatically adapts its background color to the current album artwork.
- **Album Artwork** — Supports embedded MP3 artwork and external album cover images.

### Music Playback

- **Now Playing** — Dedicated playback screen with large album artwork, progress bar, shuffle, repeat, and like controls.
- **Crossfade** — Adjustable transitions from 1 to 12 seconds between tracks.
- **Equalizer** — Bass Boost, Rock, Pop, Hip-Hop, Electronic, Jazz, and Vocal presets, with customizable bass, mid, and treble settings.
- **Sleep Timer** — Automatically fades out and pauses playback after 15 minutes to 1 hour and 30 minutes, or at the end of the current song.
- **Playback Queue** — Add songs to the queue, play songs next, and manage upcoming tracks.
- **Synced Lyrics** — Display synchronized lyrics using local `.lrc` files.
- **Headphone Detection** — Automatically pauses playback when headphones or earphones are disconnected.
- **Resume Playback** — Remembers the last played track and playback position.
- **Shuffle and Repeat** — Supports shuffle, repeat all, and repeat one.

### Playlists and Personalization

- Create, rename, and delete custom playlists.
- Add songs to playlists from the song context menu.
- Remove and reorder tracks within playlists.
- Automatically generated playlist artwork.
- Persistent Liked Songs and recently played albums.
- Playlists are saved in the standard `.m3u` format for compatibility with other music players.

### Performance and Optimization

- Cached music metadata for faster startup after the initial library scan.
- Direct MP3 decoding without loading entire tracks into memory.
- Support for variable bitrate (VBR) MP3 files with accurate duration and seeking.
- Persistent playback preferences and user settings.
- Fully offline operation with no account or internet connection required.

## Installation

### Requirements

- Sony PlayStation Portable (PSP), including PSP Go.
- Custom firmware capable of running homebrew applications.
- MP3 music files.

### Installation Steps

1. Download the latest release from the **Releases** section.
2. Extract the ZIP archive.
3. Copy the `PSP` folder to the root of your Memory Stick or PSP Go internal storage. Merge it with the existing folder if prompted.
4. Make sure the application is located at:

   **Memory Stick:**  
   `ms0:/PSP/GAME/Musify/EBOOT.PBP`

   **PSP Go internal storage:**  
   `ef0:/PSP/GAME/Musify/EBOOT.PBP`

5. Place your MP3 files inside `ms0:/MUSIC` or `ef0:/MUSIC`. Subfolders are supported.
6. Launch **Musify** from the PSP Game menu.

The first launch scans your music library and reads the metadata of each MP3 file. Subsequent launches are faster thanks to the local library cache.

### Album Artwork

Musify supports external album artwork named `cover.jpg` or `folder.jpg` inside an album folder. If neither file is available, embedded MP3 artwork is used.

## Controls

| Button | General Navigation | Now Playing |
|---|---|---|
| D-pad / Analog Stick | Navigate | Left/Right: seek; Up: repeat mode; Up/Down: scroll lyrics |
| ✕ | Select / Play | Play / Pause |
| ○ | Back | Hide lyrics / Return to previous tab |
| △ | — | Show / Hide lyrics |
| □ | Shuffle play / Delete in search | Toggle shuffle |
| L / R | Switch tabs | Tap: switch tabs; Hold: previous / next track |
| SELECT | Open context menu | Open song menu |
| START | Play / Pause | Play / Pause |

## Search Keyboard

The built-in search keyboard includes the following layouts and controls:

- **ABC / abc** — Switch between uppercase and lowercase letters.
- **123** — Numeric keyboard.
- **#+=** — Common special characters. Select again to access additional symbols.
- **Space** — Insert a space.
- **Del** — Delete the previous character.

Press SELECT to switch between uppercase and lowercase letters, or press □ to delete a character.

Search is case-insensitive and supports songs, albums, and artists.

## Lyrics

To display lyrics, place an `.lrc` file alongside its corresponding MP3 file using the same filename.

Example:

- `Sunburn.mp3`
- `Sunburn.lrc`

Timed lyrics using the `[01:23.45]` timestamp format automatically scroll and highlight during playback.

Untimed lyrics can be scrolled manually using the directional buttons.

UTF-8 and Windows-1252 lyric files are supported.

Press △ on the Now Playing screen to show or hide lyrics.

## Playlist Management

Navigate to **Your Library** and press Up to access the category filters. Use Left and Right to switch between categories.

To create a playlist:

1. Open the Playlists category.
2. Select **Create playlist**.
3. Enter a playlist name.
4. Press START to confirm.

Press SELECT on a song to access playlist options, queue management, and Liked Songs.

Existing playlists can be renamed, deleted, or reordered using the context menu.

## Settings

Access Settings using the gear icon on the Home screen.

Available settings include:

- Crossfade duration
- Equalizer presets and custom adjustments
- Sleep timer
- Automatic pause on headphone disconnect

## Application Data

Musify stores its application data locally alongside `EBOOT.PBP`.

| File | Description |
|---|---|
| `library.cache` | Cached music metadata for faster library loading |
| `liked.txt` | Saved liked songs |
| `playlists/*.m3u` | User-created playlists |
| `recent.txt` | Recently played albums |
| `state.txt` | Last played track and playback state |

Deleting `library.cache` is safe and will force Musify to rebuild its music library during the next launch.

## Building from Source

### PSP Build

The project requires the [PSPDEV toolchain](https://github.com/pspdev/pspdev), including SDL2, SDL2_ttf, and SDL2_image.

```bash
psp-cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Desktop Build

Musify can also be built on a desktop environment using SDL2 for development and testing.

```bash
cmake -B build-desktop
cmake --build build-desktop
```

Run the desktop application:

```bash
./musify <music_folder> <data_folder>
```

### Desktop Controls

| Keyboard | PSP Button |
|---|---|
| Arrow keys | D-pad |
| Z | ✕ |
| X | ○ |
| A | □ |
| S | △ |
| Q | L |
| W | R |
| Enter | START |
| C | SELECT |

### Development Tools

- `tools/make_icons.py` — Generates application icons.
- `tools/embed.py` — Embeds fonts and icons into `src/assets_gen.h`.

## Version History

### v1.9.3 — First Public Release

- Completion of the private beta development phase.
- Initial public source code release.
- First publicly available PSP homebrew build.

Previous beta versions were used exclusively for private development and testing and are not included in this repository.

## Credits

- **MP3 Decoding:** [minimp3](https://github.com/lieff/minimp3) — CC0.
- **Font:** [Figtree](https://github.com/erikdkennedy/figtree) — SIL Open Font License. See `assets/OFL.txt`.
- **Libraries:** SDL2, SDL2_ttf, SDL2_image, libjpeg, libpng, and FreeType, provided through PSPDEV.
- Developed with AI-assisted programming and tested on real PSP hardware.

## Disclaimer

Musify is an independent, unofficial PSP homebrew application. It is not affiliated with, endorsed by, or sponsored by Spotify, Sony Interactive Entertainment, or any other streaming service.

Musify plays locally stored music files and does not connect to Spotify servers or provide online music streaming.

All trademarks belong to their respective owners.

---

**Musify — Bringing a modern music experience to the PSP.**
