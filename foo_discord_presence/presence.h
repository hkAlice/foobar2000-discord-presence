#pragma once

namespace dpresence {

// Re-reads the configuration and pushes the current playback state to Discord.
// Called from the main thread; the network work happens on the worker thread.
void refresh_presence();

} // namespace dpresence
