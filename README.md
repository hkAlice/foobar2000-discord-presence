# foo_discord_presence

A foobar2000 component that publishes what you are playing to your Discord
profile: track title, artist, a live progress bar, the audio quality, and the
album cover.

![A Discord activity card reading "Listening to foobar2000", showing the album
cover for Facelift, the track Man in the Box by Alice in Chains, a quality line
reading FLAC 24-bit, 3022 kbps, 96 kHz, stereo, and a progress bar at 00:06 of
04:46](docs/presence.png)

Built against the foobar2000 SDK (2025-03-07) for foobar2000 v2 x64.

## Install

1. `dist\foo_discord_presence.fb2k-component`
2. In foobar2000: **File → Preferences → Components → Install…**, pick that file.
3. Restart foobar2000 when prompted.

Only run one Discord presence component at a time. If `foo_discord_rich` is
installed, disable it first, otherwise the two overwrite each other's presence.

## What gets sent

| Discord field | Default content |
| --- | --- |
| Line 1 (`details`) | `%title%` |
| Line 2 (`state`) | `%artist%` |
| Progress bar | Real elapsed / total time, driven by activity timestamps |
| Line 3 | `%album%` plus the quality string. Shown inline under the `Listening to` activity type, on the cover tooltip otherwise |
| Badge tooltip | Codec, bit depth, bitrate, sample rate, channels |
| Big image | Album cover (see below) |
| Small badge | Playing / paused icon |

Every text field is a foobar2000 title formatting pattern, editable in
**Preferences → Tools → Discord Presence**.

### The progress bar

Discord animates the bar itself from the `start` and `end` timestamps the
component sends, so it stays accurate without constant updates. Pausing removes
the timestamps, which freezes the bar; resuming or seeking sends corrected ones.

### Album art

**Discord only accepts artwork as a URL.** It cannot display a cover embedded in
your local files, so the component looks the release up by artist and album in
the iTunes Search API, falling back to Deezer, and sends the resulting image
link. Results are cached per session, including misses.

This means:

- Well-known releases resolve; bootlegs, rarities and untagged files often do not.
- When no cover is found, Discord shows the fallback asset from the application
  instead (`foobar2000` by default).
- Artist and album names are sent to those two public APIs. Turn off **Show
  album art** in preferences if you would rather not.

### Activity type

`Listening to` (default) renders as a Spotify-style listening entry. `Playing`
is the classic game-style presence. Which one shows the progress bar most
prominently depends on your Discord client version, so switch if it looks wrong.

## Preferences

**Preferences → Tools → Discord Presence**

- Enable/disable the presence
- Show album art
- Activity type, and what to do while paused
- The four title formatting fields
- Discord application ID. The name and default icons on your profile come from
  this application. It defaults to `507982587416018945`, the public foobar2000
  application, so the presence reads "foobar2000" out of the box. To use your
  own name and icons, create an application at
  <https://discord.com/developers/applications>, upload art assets, and paste
  its ID here.

**Preferences → Advanced → Tools → Discord Presence**

- `Log presence updates to console`: every payload sent, plus connection
  diagnostics, in the foobar2000 console
- Asset key overrides for the playing / paused badges and the fallback cover

## Building

Requires Visual Studio 2022 Build Tools (or full VS 2022) with the **Desktop
development with C++** workload.

```
powershell -ExecutionPolicy Bypass -File bootstrap.ps1
```

That downloads the two dependencies the repo does not carry: the foobar2000 SDK
(2025-03-07) and the WTL 10.0.10320 headers. Then:

```
msbuild foo_discord_presence.sln /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v143 /p:ForceImportBeforeCppTargets="%CD%\build.props"
```

`build.props` puts WTL on the include path for every project in the solution;
the foobar2000 SDK needs it and it is not part of Visual Studio.

The DLL lands in `build\x64-Release\`. To repackage the component, zip it as
`x64\foo_discord_presence.dll` and rename the archive to `.fb2k-component`.

Layout:

- `foo_discord_presence/`: component source
- `dist/`: the packaged `.fb2k-component`
- `sdk/`, `wtl/`: fetched by `bootstrap.ps1`, not tracked

## How it talks to Discord

The Discord desktop client listens on the named pipes `\\.\pipe\discord-ipc-0`
through `-9`. A frame is a 4-byte little-endian opcode, a 4-byte little-endian
length, then UTF-8 JSON. The component opens the first pipe that answers, sends
a handshake with the application ID, and then `SET_ACTIVITY` frames. No Discord
library is involved (`discord_ipc.cpp`).

Presence updates happen on a worker thread and are coalesced to at most one
every 2.5 seconds, well inside Discord's rate limit. Reconnection is attempted
every 15 seconds, so starting Discord after foobar2000 works fine.
