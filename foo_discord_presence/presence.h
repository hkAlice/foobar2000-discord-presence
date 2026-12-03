#pragma once

#include "presence_model.h"

namespace dpresence {

// Re-reads the configuration and pushes the current playback state to Discord.
// Called from the main thread; the network work happens on the worker thread.
void refresh_presence();

struct PresencePreview {
    Snapshot track;
    ActivityView view;
    Visibility visibility = Visibility::stopped;
    bool sample = false;
    bool unapplied = false;
    // Local diagnostics only. Paths are never added to the publication snapshot.
    std::string sourcePath, nativePath, pathProblem, discordStatus;
};

bool validate_settings(const PresenceSettings& settings, std::string& error);
PresencePreview preview_presence(const PresenceSettings& settings);

} // namespace dpresence
