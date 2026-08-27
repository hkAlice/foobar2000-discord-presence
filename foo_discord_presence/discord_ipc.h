#pragma once

#include <string>

namespace dpresence {

// Minimal client for Discord's local RPC socket.
//
// The desktop client listens on the named pipes \.\pipe\discord-ipc-0 through
// discord-ipc-9. Frames are a 4-byte little-endian opcode, a 4-byte little-endian
// payload length, then UTF-8 JSON. Only the handshake and SET_ACTIVITY are needed
// to publish a rich presence, so no Discord library is required.
class DiscordIpc {
public:
    DiscordIpc() = default;
    ~DiscordIpc();

    DiscordIpc(const DiscordIpc&) = delete;
    DiscordIpc& operator=(const DiscordIpc&) = delete;

    // Opens the first available pipe and completes the handshake.
    bool connect(const char* appId);
    void close();
    bool connected() const { return m_pipe != nullptr; }

    // activity is the JSON object body, or an empty string to clear the presence.
    bool set_activity(const std::string& activity);

    // Drains anything Discord sent us and answers PINGs. Returns false if the
    // connection has dropped, which is how a closed client is noticed.
    bool poll();

private:
    enum Opcode : uint32_t {
        op_handshake = 0,
        op_frame = 1,
        op_close = 2,
        op_ping = 3,
        op_pong = 4,
    };

    bool write_frame(uint32_t opcode, const std::string& payload);
    bool read_frame(uint32_t& opcode, std::string& payload, unsigned timeoutMs);
    bool read_exact(void* buffer, uint32_t bytes, unsigned timeoutMs);

    void* m_pipe = nullptr;  // HANDLE
    uint64_t m_nonce = 0;
};

} // namespace dpresence
