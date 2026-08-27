#include "stdafx.h"
#include "discord_ipc.h"
#include "config.h"
#include "json.h"

namespace dpresence {

namespace {

constexpr unsigned k_handshakeTimeoutMs = 2000;
constexpr uint32_t k_maxFrameBytes = 1024 * 1024;

// Discord rejects frames larger than its own buffer; nothing we send comes close,
// but a corrupt length on the read side must not turn into a huge allocation.
bool sane_length(uint32_t length) { return length <= k_maxFrameBytes; }

} // namespace

DiscordIpc::~DiscordIpc() {
    close();
}

bool DiscordIpc::connect(const char* appId) {
    close();

    for (int i = 0; i < 10; ++i) {
        char path[64];
        snprintf(path, sizeof(path), "\\\\.\\pipe\\discord-ipc-%d", i);

        const HANDLE pipe = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                        OPEN_EXISTING, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) continue;

        m_pipe = pipe;

        const std::string handshake =
            "{\"v\":1,\"client_id\":" + json::quote(appId) + "}";
        if (!write_frame(op_handshake, handshake)) {
            close();
            continue;
        }

        uint32_t opcode = 0;
        std::string payload;
        if (!read_frame(opcode, payload, k_handshakeTimeoutMs)) {
            log("handshake on %s got no reply", path);
            close();
            continue;
        }

        if (opcode == op_close) {
            log("handshake rejected: %s", payload.c_str());
            close();
            continue;
        }

        log("connected on %s", path);
        return true;
    }

    return false;
}

void DiscordIpc::close() {
    if (m_pipe != nullptr) {
        CloseHandle(static_cast<HANDLE>(m_pipe));
        m_pipe = nullptr;
    }
}

bool DiscordIpc::set_activity(const std::string& activity) {
    if (!connected()) return false;

    char pid[32];
    snprintf(pid, sizeof(pid), "%lu", GetCurrentProcessId());

    char nonce[32];
    snprintf(nonce, sizeof(nonce), "%llu", static_cast<unsigned long long>(++m_nonce));

    std::string payload = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":";
    payload += pid;
    if (activity.empty()) {
        // A null activity is how the presence is removed.
        payload += ",\"activity\":null}";
    } else {
        payload += ",\"activity\":" + activity + "}";
    }
    payload += ",\"nonce\":\"" + std::string(nonce) + "\"}";

    return write_frame(op_frame, payload);
}

bool DiscordIpc::poll() {
    if (!connected()) return false;

    for (;;) {
        DWORD available = 0;
        if (!PeekNamedPipe(static_cast<HANDLE>(m_pipe), nullptr, 0, nullptr, &available, nullptr)) {
            log("connection lost");
            close();
            return false;
        }
        if (available < 8) return true;

        uint32_t opcode = 0;
        std::string payload;
        if (!read_frame(opcode, payload, 500)) return connected();

        if (opcode == op_ping) {
            write_frame(op_pong, payload);
        } else if (opcode == op_close) {
            log("Discord closed the connection: %s", payload.c_str());
            close();
            return false;
        }
    }
}

bool DiscordIpc::write_frame(uint32_t opcode, const std::string& payload) {
    if (!connected()) return false;

    std::string frame;
    frame.resize(8 + payload.size());

    const uint32_t length = static_cast<uint32_t>(payload.size());
    memcpy(&frame[0], &opcode, 4);
    memcpy(&frame[4], &length, 4);
    memcpy(&frame[8], payload.data(), payload.size());

    size_t written = 0;
    while (written < frame.size()) {
        DWORD chunk = 0;
        if (!WriteFile(static_cast<HANDLE>(m_pipe), frame.data() + written,
                       static_cast<DWORD>(frame.size() - written), &chunk, nullptr) || chunk == 0) {
            log("write failed (error %lu)", GetLastError());
            close();
            return false;
        }
        written += chunk;
    }
    return true;
}

bool DiscordIpc::read_exact(void* buffer, uint32_t bytes, unsigned timeoutMs) {
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    uint32_t got = 0;

    while (got < bytes) {
        DWORD available = 0;
        if (!PeekNamedPipe(static_cast<HANDLE>(m_pipe), nullptr, 0, nullptr, &available, nullptr)) {
            close();
            return false;
        }
        if (available == 0) {
            if (GetTickCount64() >= deadline) return false;
            Sleep(10);
            continue;
        }

        DWORD chunk = 0;
        const DWORD want = static_cast<DWORD>(bytes - got);
        if (!ReadFile(static_cast<HANDLE>(m_pipe), static_cast<char*>(buffer) + got,
                      available < want ? available : want, &chunk, nullptr) || chunk == 0) {
            close();
            return false;
        }
        got += chunk;
    }
    return true;
}

bool DiscordIpc::read_frame(uint32_t& opcode, std::string& payload, unsigned timeoutMs) {
    if (!connected()) return false;

    uint32_t header[2] = { 0, 0 };
    if (!read_exact(header, sizeof(header), timeoutMs)) return false;

    opcode = header[0];
    const uint32_t length = header[1];
    if (!sane_length(length)) {
        log("bogus frame length %u, dropping connection", length);
        close();
        return false;
    }

    payload.assign(length, '\0');
    if (length > 0 && !read_exact(&payload[0], length, timeoutMs)) return false;

    return true;
}

} // namespace dpresence
