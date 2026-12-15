# Changes on top of Sonix Player

Base: **Sonix Player v1.3.4** by Tartarus6 ([upstream](https://github.com/Tartarus6/sonix-player)),
HiBy R3 Pro II only. Everything below is added on top of it.

## 1.3.4-r3proii.2

- **Cover Flow:** the long-press menu opens under the track. When there isn't room, the track
  card glides up just far enough and settles back when the menu closes. The menu never covers
  the status bar or the A–Z slider.
- **Player:** the back arrow sits on a soft dark halo over album art, so it stays visible on
  white covers.
- **E-ink:** the lock screen follows the look: the cover on paper, and the title, artist and
  clock in ink on a plain paper strip.
- **Subsonic servers:** the Subsonic tile opens your saved servers, each with its logo and a ⋮
  menu (Server settings, Remove server); tap one to browse it. **Add new server** asks which
  product first: Navidrome, Jellyfin, Emby, Plex, Nextcloud Music or another Subsonic server,
  with a hint for each (Jellyfin and Emby need a Subsonic plugin, Plex the Plexsonic bridge).
  Each server has its own audio quality and a switch for sending plays to it.
- **Subsonic downloads, for listening offline:** Download in the menu of a song, an album or a
  playlist saves the server's original file (with its lyrics) to the card, apart from your own
  music. The download button on the server list opens them, with no network needed: All tracks,
  Albums and Playlists, Delete on each, and a select mode to delete many.
- **Subsonic song menu:** Add to queue, Add to playlist (your server playlists, or a new one),
  Rate, Show album, Details and Download, as for local music; and **All tracks** on each server.
- **Subsonic quality:** Auto (the original, and a smaller stream only while the network can't keep
  up) or Original.
- **Ratings for Subsonic tracks:** the stars on the player work for server tracks too, in whole
  stars (the Subsonic standard has no halves), saved on your server.
- **Lyrics for Subsonic tracks:** taken from the server when it has them (Navidrome sends timed
  lyrics), otherwise the usual LRCLIB download.
- **Home screen editing:** + and Done sit at the top left (the status bar steps aside while
  editing), clear of the dock; an icon removed with − disappears at once.
- **Lyrics:** a song you pick opens on its cover; the lyrics stay up for the songs that follow
  while you're watching.
- **Boot logo:** white in e-ink, your theme's otherwise, the same on every boot and while
  charging.
- **Cover Flow:** a lifted track card passes behind the status bar instead of over it.
- **Icons:** the Recently played and server icons are centred properly.
- **Search:** the "Tracks" filter on the Qobuz, Tidal and Subsonic search pages showed its
  internal name ("tracks_2").
- **Subsonic playback, every format:** Opus, M4A and other formats play in full (they looped
  over their first seconds and then stopped); a tapped track starts at once, with a spinner on
  its row until the music plays, and a second tap no longer restarts it.
- **Subsonic lists:** back to a list returns to it instantly, where you left it. Albums and
  Artists have the A–Z strip, which reaches every letter however large the library.
- **Subsonic ratings:** track rows show their rating (★ 4), and a per-server **Ratings** switch
  turns the stars, badges and Rate on or off. **Always show the A-Z strip** is per server too.
- **Subsonic details:** file size and bitrate as the server states them; the source names the
  server. **Download** is in the player's menu as well.
- **Tiles:** captions fit the tile on the player (Smart playlists' "Recently added" and
  "Recently played" were cut off).
- **HiBy player layout** (Settings > Music > Now Playing > HiBy Enhanced), modelled on HiBy's own
  R6 Pro II player:
  - the status bar over a dark page, a thin ⌄ to close and the title over the artist;
  - the cover edge to edge, its foot fading to black;
  - favourite, play mode and queue over the cover;
  - the format as figures ("96 KHz | 24bits | 2116 Kbps");
  - a thin yellow seek bar with a round white knob, and thin previous, play and next.

  A row of badges over the cover shows what the sound goes through: DSD, Hi-Res (a gold HR
  mark), DSP (any effect switched on), USB (a DAC on the USB-C port), the Bluetooth codec and
  SONIX Link. The USB DAC's name shows under the title. Without HiBy's own icons and font,
  drawn stand-ins and the main font are used. The page stays dark in the light theme too.
- **HiBy Enhanced** (the HiBy layout's new name) goes further than HiBy's own screen:
  - the title (bold) and the artist under the cover, scrolling when long, with the track's
    five stars at the end of the artist's line;
  - ⌄, a lyrics search button and ⋮ always at the top; the status bar comes in, over a light
    darkening, with a tap on the cover or a swipe down, and goes with another tap;
  - lyrics in the Apple Music style over HiBy's blurred cover, with the status bar up;
  - the two page dots only on a song that has lyrics;
  - HiBy's own icons, at their weight, and Hi-Res meaning 24-bit lossless (as Qobuz, Tidal and
    Amazon count it).
- **Mini player:** ⌄ on HiBy Enhanced shrinks the player into a bar at the foot of the screen
  that stays while you browse anything (library, settings, Subsonic, podcasts, books, radio):
  cover, title, artist, play/pause and next; tap it to grow the player back. It keeps away from
  the home screen, Cover Flow, the keyboard and any page with its own button at its foot, and
  lists get room at their end so nothing hides under it.
- **Status bar:** the R6 Pro II's icons (speaker, Wi-Fi, Bluetooth, headphones, upright battery)
  and its narrow Roboto, at the size Sonix's bar has always had.
- **Font:** Settings > Appearance > Font: Standard or Roboto (the R6 Pro II's system font) for
  the whole interface, applied at once.
- **Cover Flow** is dark in the light theme too, status bar included, and is the first tile on
  the Music page again.
- **Keyboard:**
  - a server address field keeps the letters (domain names as well as IP addresses) and has
    `: / - .` on the bottom row, with https://, http://, .com, .net, .org and .local above the
    keys; user name fields have `@` and `.`;
  - hold the space bar to switch between QWERTY and T9;
  - fewer missed letters: no dead gaps between keys, and a finger that rolls as it lifts no
    longer turns the tap into a scroll; slightly wider keys.
- **Large text:** the badge pills, an album page's heading (its name, length and first track
  now have room) and the mini player fit at the large size.
- **Developer options:** the log file's path stays on one line, shortened from the front, instead
  of running into its label.
- **The other layouts** stay exactly as they were after switching away from HiBy Enhanced (the
  times and stars had moved under the buttons, and Alternative's panel had lost its blur).

Under the hood: the PC simulator renders text with the device's own FreeType build, can show the
screen at the player's real size (`SONIX_SIM_ZOOM`), and has a check for text cut short
(`SONIX_TEXT_AUDIT`).

## 1.3.4-r3proii.1

### Home screen
- **Springboard home** (Appearance > Home screen > Springboard; Grid and List stay):
  - pages of icons, one page per swipe;
  - a now-playing widget for any source, which moves like an icon;
  - a dock and a Connections folder;
  - press and hold to edit: rearrange, hide, add back, move between pages;
  - Dusk / Ocean / Forest / Graphite / album-art wallpapers.
- **Round icons in the Pixel launcher style** everywhere: the home screen, every menu tile, the
  DAC / SonixLink / Bluetooth receiver pictures, and the Qobuz / Tidal / Podcast badges.
- **Swipe up from the bottom edge to go home** from any page, the player or Cover Flow,
  Android-style. It doesn't get in the way of taps or scrolls. On the home screen it closes a
  folder or returns to page 1.
- The widget's long artist names **scroll** instead of running over the buttons.
- **Home screen as a list** instead of tiles, for the classic home (Appearance > Home screen).

### Music library
- **Horizontal Cover Flow**, inspired by Compás Player, replacing the vertical one:
  - a big centre cover with a reflection, five turned covers on each side, fling to scroll;
  - an always-visible A–Z slider;
  - tap the centre cover to flip it over to the album's tracks, with track and album lengths.
- **Cover Flow tile** under Music.
- **Long press a track in Cover Flow** for: favourite, add to queue, add to playlist, rate,
  details.
- **Album length** ("12 tracks · 48 min") on the album page and in Cover Flow.
- **Browse:** an A–Z strip in big folders, and it reopens where you left it.
- **Smart playlists:** Recently added, Recently played, Top rated, Never played.
- **Album grid view:** covers only, four across, toggled from the corner.

### Ratings and favourites
- **Half-star ratings (0–5)** for local tracks. They're stored on the microSD card, so they
  survive rescans and firmware updates.
- **Stars on the player** under the seek bar: tap or slide.
- **Ratings shown** (★ 4.5) on rated tracks in every song list and in Cover Flow's track list.
- The **rating card** stays open, with Clear and Done buttons.
- **Favourite is a heart** (outline when off, filled red when on) on the player and in the
  control centre. The star is for ratings.

### Player and lyrics
- **Apple Music-style lyrics:** big bold lines on the left, the current line bright, smooth
  scrolling. Tap a line to jump there.
- **Hindi lyrics** display properly (Devanagari font, with the short-i sign in the right
  place). Korean and Japanese also show with the player set to English.

### Streaming
- **Navidrome / Subsonic:**
  - albums, artists, playlists, favourites, search;
  - Original / MP3 320 / MP3 192 quality;
  - scrobbling and starring, including the player's favourite button;
  - its own tile icon.

### Appearance
- **E-ink display** (Off / Greyscale / Colour): the whole screen drawn like a Kindle (greys on
  paper) or a colour Kobo (muted colour), with paper grain and dithered pictures, at the normal
  frame rate. E-reader icons in Greyscale, a paper-white player, and the charging screen follows.
- **Red accent colour**, with a red boot logo.

### Sound
- **USB-C headphones keep the sound** when Bluetooth hands it back. Stock Sonix sent it to the
  3.5 mm jack, so USB-C headphones went silent until replugged. Jack users aren't affected.

### Under the hood
- `r3proii-mods/build.sh` packs the player into Sonix's own release image and checks the result:
  the kernel is byte-identical, every file is compared, the size must fit the partition, and the
  boot-logo script is only replaced if the release's copy is the one it was edited from.
- Simulator test hooks (PC build only): scripted touches, and a host mouse that works with the
  home gesture.
