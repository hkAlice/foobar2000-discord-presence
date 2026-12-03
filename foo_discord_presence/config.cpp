#include "stdafx.h"
#include "config.h"

#include <helpers/advconfig_impl.h>

#include <cstdarg>

namespace dpresence {

// The application supplies the fallback image. Activity names use the artist.
const char default_appId[] = "507982587416018945";

const char default_fmtDetails[] = "%title%";
const char default_fmtState[] = "[%artist%]";
const char default_fmtLargeText[] = "[%album%]";
const char default_fmtQuality[] =
    "[%codec%][ %__bitspersample%-bit][ | %bitrate% kbps][ | $div(%samplerate%,1000) kHz][ | %channels%]";

static constexpr GUID guid_cfg_enabled = { 0xb1be3832,0xd82e,0x4837,{0xb9,0xf6,0x14,0x31,0x35,0x4e,0x19,0xcd} };
static constexpr GUID guid_cfg_showArt = { 0x84eae621,0x90ec,0x4e85,{0x8e,0x57,0x4c,0x2d,0xb6,0x0f,0x50,0x62} };
static constexpr GUID guid_cfg_appId = { 0x36fdc153,0x6814,0x4a42,{0xb5,0x92,0xfd,0x88,0x85,0x1c,0xe8,0xf6} };
static constexpr GUID guid_cfg_fmtDetails = { 0x1b3173a8,0x1c75,0x41f5,{0xb1,0x38,0xff,0xf8,0xcf,0x3f,0xd7,0x40} };
static constexpr GUID guid_cfg_fmtState = { 0x2f75b659,0x0194,0x4d1c,{0xb5,0x10,0x4b,0x6b,0xb9,0x0d,0x9b,0x77} };
static constexpr GUID guid_cfg_fmtLargeText = { 0x614930de,0x3957,0x4378,{0x9f,0x7b,0x7f,0x9d,0xf3,0xcc,0x00,0x6d} };
static constexpr GUID guid_cfg_fmtQuality = { 0xb3adf593,0x57e7,0x4c65,{0xa2,0xb9,0x42,0xc5,0x65,0xfb,0xf7,0x20} };
static constexpr GUID guid_cfg_activityType = { 0x8009c585,0x3b99,0x4a5c,{0xab,0xca,0x3d,0x8f,0x0a,0xb9,0xde,0x5e} };
static constexpr GUID guid_cfg_pauseMode = { 0x152d570d,0xbd2a,0x4c4a,{0xb5,0x61,0x68,0xec,0x91,0x2a,0xfb,0x24} };
static constexpr GUID guid_cfg_folderMode = { 0x362e5282,0x5f70,0x4cc3,{0xaf,0xdf,0xcf,0x01,0x4a,0xeb,0x76,0x90} };
static constexpr GUID guid_cfg_included = { 0xb663a404,0xb6c4,0x4aac,{0xb5,0x03,0xe0,0x51,0x04,0x1f,0x2a,0x3c} };
static constexpr GUID guid_cfg_excluded = { 0x5d01f8fe,0x30dd,0x4c93,{0x8f,0x38,0xc2,0x32,0x12,0xc4,0x7a,0x07} };
static constexpr GUID guid_cfg_skip = { 0x61dbe267,0xc250,0x42b6,{0xbd,0x15,0x0e,0x4f,0xac,0x70,0x60,0xe4} };

static constexpr GUID guid_advconfig_branch = { 0x02cc92eb,0xccfa,0x495e,{0xb8,0x2d,0x58,0x36,0x10,0x40,0x53,0x2a} };
static constexpr GUID guid_cfg_debugLog = { 0xb9fb4bd8,0x8ba7,0x43dd,{0x93,0xa9,0xe9,0xb3,0x70,0x66,0xd8,0x15} };
static constexpr GUID guid_cfg_imageFallback = { 0x504cee38,0x5f77,0x4cd9,{0x99,0xc0,0x00,0xd9,0x51,0x40,0xf0,0x4e} };

cfg_bool cfg_enabled(guid_cfg_enabled, default_enabled);
cfg_bool cfg_showArt(guid_cfg_showArt, default_showArt);
cfg_string cfg_appId(guid_cfg_appId, default_appId);
cfg_string cfg_fmtDetails(guid_cfg_fmtDetails, default_fmtDetails);
cfg_string cfg_fmtState(guid_cfg_fmtState, default_fmtState);
cfg_string cfg_fmtLargeText(guid_cfg_fmtLargeText, default_fmtLargeText);
cfg_string cfg_fmtQuality(guid_cfg_fmtQuality, default_fmtQuality);
cfg_uint cfg_activityType(guid_cfg_activityType, default_activityType);
cfg_uint cfg_pauseMode(guid_cfg_pauseMode, default_pauseMode);
cfg_uint cfg_folderMode(guid_cfg_folderMode, default_folderMode);
cfg_string cfg_includedFolders(guid_cfg_included, "");
cfg_string cfg_excludedFolders(guid_cfg_excluded, "");
cfg_string cfg_skipExpression(guid_cfg_skip, "");

enum { order_debugLog, order_imageFallback };

static advconfig_branch_factory g_branch(
    "Discord Presence", guid_advconfig_branch, advconfig_branch::guid_branch_tools, 0);

advconfig_checkbox_factory cfg_debugLog(
    "Log presence updates to console", "foo_discord_presence.debugLog",
    guid_cfg_debugLog, guid_advconfig_branch, order_debugLog, false);

advconfig_string_factory cfg_imageFallback(
    "Asset key: fallback cover", "foo_discord_presence.image.fallback",
    guid_cfg_imageFallback, guid_advconfig_branch, order_imageFallback, "foobar2000");

PresenceSettings read_settings() {
    PresenceSettings settings;
    settings.enabled = cfg_enabled.get();
    settings.showArt = cfg_showArt.get();
    settings.activityType = static_cast<unsigned>(cfg_activityType.get());
    settings.pauseMode = static_cast<unsigned>(cfg_pauseMode.get());
    settings.folderMode = static_cast<unsigned>(cfg_folderMode.get());
    settings.appId = cfg_appId.get().c_str();
    settings.fmtDetails = cfg_fmtDetails.get().c_str();
    settings.fmtState = cfg_fmtState.get().c_str();
    settings.fmtLargeText = cfg_fmtLargeText.get().c_str();
    settings.fmtQuality = cfg_fmtQuality.get().c_str();
    settings.includedFolders = cfg_includedFolders.get().c_str();
    settings.excludedFolders = cfg_excludedFolders.get().c_str();
    settings.skipExpression = cfg_skipExpression.get().c_str();
    pfc::string8 fallback;
    cfg_imageFallback.get(fallback);
    settings.fallbackImage = fallback.c_str();
    return settings;
}

void log(const char* fmt, ...) {
    if (!cfg_debugLog.get()) return;

    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    const int written = vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    if (written < 0) return;

    console::printf("Discord Presence: %s", buffer);
}

} // namespace dpresence
