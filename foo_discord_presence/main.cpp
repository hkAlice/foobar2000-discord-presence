#include "stdafx.h"

DECLARE_COMPONENT_VERSION(
    "Discord Rich Presence (now playing)",
    "1.0.1",
    "Shows the currently playing foobar2000 track on your Discord profile:\n"
    "title, artist, a live progress bar, audio quality and album art.\n"
    "\n"
    "Configure under Preferences > Tools > Discord Presence.\n"
);

VALIDATE_COMPONENT_FILENAME("foo_discord_presence.dll");

FOOBAR2000_IMPLEMENT_CFG_VAR_DOWNGRADE;
