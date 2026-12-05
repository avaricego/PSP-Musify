# Musify

A music player for the Sony PSP with a modern streaming-app look: dark theme, green accent, album art everywhere.

## Features

- **Home**: quick tiles (Liked Songs, Shuffle all, recently played albums), album and artist carousels
- **Search**: on-screen keyboard with ABC / abc and a symbols page (#+=); finds artists, albums and songs as you type
- **Your Library**: Playlists, Liked Songs, Albums, Artists, Songs
- **Playlists**: create, rename and delete playlists; add songs from anywhere with SELECT → *Add to playlist*; remove or reorder songs (saved as `.m3u` files, so other players can use them too)
- **Now Playing** tab: big album art, progress bar, shuffle, repeat (all / one), like
- **Lyrics**: press △ in Now Playing to show synced lyrics next to the player (from an `.lrc` file with the same name as the MP3)
- **Mini player** that takes its colour from the current album art
- **Crossfade** (Settings → 1–12 s): the next song fades in while the current one fades out
- **Equalizer** (Settings → Equalizer): presets (Bass Boost, Rock, Pop, Hip-Hop, Electronic, Jazz, Vocal) or your own bass / mid / treble
- **Sleep timer**: 15 min – 1 h 30, or "end of this song"; the music fades out, then pauses
- **Queue**: SELECT → *Play next* / *Add to queue* on any song; see and edit the queue from Now Playing (SELECT → Queue)
- **Settings** (gear on Home): crossfade, equalizer, sleep timer, pause on headphone unplug
- Pauses automatically when you unplug your headphones or earphones
- Remembers your liked songs, recent albums, shuffle/repeat and the last song (resumes where you stopped)
- Fast startup after the first scan (tags are cached)
- Streams MP3s directly, so songs start instantly; VBR files show the right length and seek correctly
- Proper text for ’ “ ” – … é ñ ü and similar characters

## Install

1. Copy the `PSP` folder from the zip to the root of your Memory Stick (merge it with the existing one):
   `ms0:/PSP/GAME/Musify/EBOOT.PBP` (on PSP Go internal storage: `ef0:/PSP/GAME/Musify/EBOOT.PBP`)
2. Put MP3s anywhere under `ms0:/MUSIC` or `ef0:/MUSIC` (subfolders are fine).
3. Optional: a `cover.jpg` / `folder.jpg` in an album folder is used as the album art; otherwise the art embedded in the MP3 is used.
4. Start **Musify** from the Game menu. The first scan reads every file's tags; later starts are quick.

Requires a PSP that runs homebrew (custom firmware).

## Controls

| Button | Everywhere | Now Playing tab |
|---|---|---|
| D-pad / analog | Move | ←/→ seek (tap 10 s, hold to keep seeking); ↑ repeat mode (↑/↓ scroll lyrics) |
| ✕ | Open / play | Play / pause |
| ○ | Back | Hide lyrics / back to the previous tab |
| △ | – | Show / hide lyrics |
| □ | Shuffle play (album, artist, playlist); delete (search) | Shuffle on/off |
| L / R | Switch tabs (Home, Search, Your Library, Now Playing) | Tap: switch tabs · Hold: previous / next song |
| SELECT | Song menu: like, add to playlist, go to album/artist (on a playlist: rename / delete) | Song menu |
| START | Play / pause | Play / pause |

### Lyrics
Put an `.lrc` file next to the song with the same name, e.g. `Sunburn.mp3` + `Sunburn.lrc`.
Timed lyrics (`[01:23.45] line`) scroll and highlight with the music; plain text files are shown as-is
(scroll with ↑/↓). UTF-8 and Windows-1252 files both work.

In **Your Library**, press ↑ to reach the filter chips, then ←/→ to switch. Under **Playlists**, choose *Create playlist*, type a name and press START.

On the **Search** keyboard: the bottom row has **ABC/abc**, **123** (numbers), **space**, **del** and **#+=** (common symbols; press again for **more**). SELECT also switches ABC / abc, □ deletes. Search ignores upper/lower case.

## Files it writes (next to the EBOOT)

- `library.cache` – cached tags (safe to delete; forces a rescan)
- `liked.txt` – your liked songs
- `playlists/*.m3u` – your playlists
- `recent.txt`, `state.txt` – recent albums, last song, shuffle/repeat

## Building

Needs the [PSPDEV toolchain](https://github.com/pspdev/pspdev) (includes SDL2, SDL2_ttf, SDL2_image).

```
psp-cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The same code builds on a desktop with SDL2 for testing (`cmake -B build-desktop && cmake --build build-desktop`,
then `./musify <music folder> <data folder>`; keys: arrows, Z = ✕, X = ○, A = □, S = △, Q/W = L/R, Enter = START, C = SELECT).

`tools/make_icons.py` draws the icons and `tools/embed.py` embeds fonts and icons into `src/assets_gen.h`.

## Credits

- MP3 decoding: [minimp3](https://github.com/lieff/minimp3) (CC0)
- Font: [Figtree](https://github.com/erikdkennedy/figtree) (SIL Open Font License, see `assets/OFL.txt`)
- SDL2, SDL2_ttf, SDL2_image, libjpeg, libpng, FreeType from PSPDEV

Not affiliated with any streaming service.
