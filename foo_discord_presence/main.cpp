#include "stdafx.h"
#include "version.h"

DECLARE_COMPONENT_VERSION(
    "Discord Rich Presence (now playing)",
    DPRESENCE_VERSION,
    "Shows the currently playing foobar2000 track on your Discord profile:\n"
    "title, artist, progress and album art, with folder and title-format filters.\n"
    "\n"
    "Configure under Preferences > Tools > Discord Presence.\n"
);

VALIDATE_COMPONENT_FILENAME("foo_discord_presence.dll");

FOOBAR2000_IMPLEMENT_CFG_VAR_DOWNGRADE;
