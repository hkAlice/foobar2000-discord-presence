# foobar2000 Discord Presence

Share your music on Discord: artist, track, album art, audio quality, and live
progress. Includes folder whitelist/blacklist, title-format filtering, and a
local preview.

Supports **foobar2000 v2 on Windows x86 and x64**

## Install

1. Download the `.fb2k-component` from [Releases](https://github.com/hkAlice/foobar2000-discord-presence/releases).
2. In foobar2000, open **Preferences > Components > Install** and select it.
3. Restart foobar2000, then open **Preferences > Tools > Discord Presence**.

## Settings

- **Display:** activity type, pause behavior, and title-format text fields.
- **Folders:** all folders, blacklist, or whitelist. Use **Add...** or enter
  one absolute path per line. Subfolders count; exclusions win. An empty
  whitelist shares nothing.
- **Advanced:** optional Skip expression and Discord application ID.
- **Preview:** a local preview of how it'd look on Discord.

An optional **Skip** expression can filter by paths, tags, or both:

```text
$if($strstr(%path%,VGM),1,)
```

`1` hides the activity; empty or `0` keeps the folder decision

## Discord display

The activity heading and compact status use the artist's name. The default
text fields show title, artist, and album, with quality appended to the cover
text.

Between tracks, the current card stays visible for up to 3 seconds while
the cover loads. Stopping or playing a filtered track clears status immediately.

The default application ID is **`507982587416018945`**

Optionally, create a new Discord app ID: [Discord Developer Portal](https://discord.com/developers/applications)

## Privacy and artwork

**Online album art is enabled by default and cached.** It checks iTunes and Deezer by artist
and album, then tries the track title. Tagged albums can also fall back to
MusicBrainz and Cover Art Archive.

## Build

Requires Visual Studio 2022/2026 with C++ and ATL, plus 7-zip:

```powershell
.\bootstrap.ps1
.\build.ps1
```

Based on the original component by winkyfaceak. See [LICENSE](LICENSE)
