#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <utility>
#include "discord_ipc.h"
#include "json.h"

namespace dpresence {

// The host supplies console logging; the transport itself needs only Win32.
void log(const char* fmt, ...);

DiscordIpc::DiscordIpc(std::function<void(const std::string&)> reportError, std::string pipePrefix)
    : m_pipePrefix(std::move(pipePrefix)), m_reportError(std::move(reportError)) {}

void DiscordIpc::fail(const std::string& message) {
    close();
    m_status = message;
}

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
    m_status = "Discord not found";

    for (int i = 0; i < 10; ++i) {
        const std::string path = m_pipePrefix + std::to_string(i);

        const HANDLE pipe = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                        OPEN_EXISTING, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            const DWORD error = GetLastError();
            if (error == ERROR_ACCESS_DENIED) m_status = "Access denied";
            else if (error == ERROR_PIPE_BUSY) m_status = "Discord pipe busy";
            continue;
        }

        m_pipe = pipe;
        m_status = "Connecting";

        const std::string handshake =
            "{\"v\":1,\"client_id\":" + json::quote(appId) + "}";
        if (!write_frame(op_handshake, handshake)) {
            continue;
        }

        const ULONGLONG deadline = GetTickCount64() + k_handshakeTimeoutMs;
        while (connected()) {
            const ULONGLONG now = GetTickCount64();
            if (now >= deadline) break;
            uint32_t opcode = 0;
            std::string payload, event;
            if (!read_frame(opcode, payload, static_cast<unsigned>(deadline - now))) break;
            if (opcode == op_ping) {
                if (!write_frame(op_pong, payload)) break;
                continue;
            }
            json::find_string(payload, "evt", event);
            if (opcode == op_frame && event == "READY") {
                m_status = "Connected";
                log("connected on %s", path.c_str());
                return true;
            }
            if (opcode == op_close || event == "ERROR") {
                log("handshake rejected: %s", payload.c_str());
                std::string message;
                json::find_string(payload, "message", message);
                fail(message.empty() ? "Handshake rejected" : "Rejected: " + message);
                break;
            }
        }
        if (connected()) fail("Handshake timed out");
    }

    return false;
}

void DiscordIpc::close() {
    if (m_pipe != nullptr) {
        CloseHandle(static_cast<HANDLE>(m_pipe));
        m_pipe = nullptr;
    }
    m_received.clear();
    m_pendingNonce.clear();
    m_status = "Not connected";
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

    if (!write_frame(op_frame, payload)) return false;
    m_pendingNonce = nonce;
    m_pendingClear = activity.empty();
    m_status = "Waiting for reply";
    return true;
}

bool DiscordIpc::poll() {
    if (!connected()) return false;

    for (;;) {
        uint32_t opcode = 0;
        std::string payload;
        if (!read_frame(opcode, payload, 0)) return connected();

        if (opcode == op_ping) {
            if (!write_frame(op_pong, payload)) return false;
        } else if (opcode == op_close) {
            log("Discord closed the connection: %s", payload.c_str());
            fail("Discord closed connection");
            return false;
        } else if (opcode == op_frame) {
            std::string event, command, nonce;
            json::find_string(payload, "evt", event);
            json::find_string(payload, "cmd", command);
            json::find_string(payload, "nonce", nonce);
            if (event == "ERROR") {
                std::string message;
                json::find_string(payload, "message", message);
                if (m_reportError) m_reportError(message.empty() ? "Update rejected" : message);
                log("RPC error: %s", payload.c_str());
                fail(message.empty() ? "Update rejected" : "Rejected: " + message);
                return false;
            }
            if (command == "SET_ACTIVITY" && nonce == m_pendingNonce) {
                m_status = m_pendingClear ? "Cleared" : "Connected";
                log("accepted update %s", nonce.c_str());
            }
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
            const DWORD error = GetLastError();
            log("write failed (error %lu)", error);
            fail("Write failed: " + std::to_string(error));
            return false;
        }
        written += chunk;
    }
    return true;
}

bool DiscordIpc::read_frame(uint32_t& opcode, std::string& payload, unsigned timeoutMs) {
    if (!connected()) return false;
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    for (;;) {
        if (m_received.size() >= 8) {
            uint32_t length = 0;
            memcpy(&opcode, m_received.data(), 4);
            memcpy(&length, m_received.data() + 4, 4);
            if (!sane_length(length)) {
                log("bogus frame length %u", length);
                fail("Invalid Discord frame");
                return false;
            }
            if (m_received.size() >= 8u + length) {
                payload.assign(m_received.data() + 8, length);
                m_received.erase(0, 8u + length);
                return true;
            }
        }
        DWORD available = 0;
        if (!PeekNamedPipe(static_cast<HANDLE>(m_pipe), nullptr, 0, nullptr, &available, nullptr)) {
            fail("Connection lost: " + std::to_string(GetLastError()));
            return false;
        }
        if (available == 0) {
            if (GetTickCount64() >= deadline) return false;
            Sleep(10);
            continue;
        }

        char buffer[4096];
        DWORD chunk = 0;
        const DWORD want = available < sizeof(buffer) ? available : static_cast<DWORD>(sizeof(buffer));
        if (!ReadFile(static_cast<HANDLE>(m_pipe), buffer, want, &chunk, nullptr) || chunk == 0) {
            fail("Read failed: " + std::to_string(GetLastError()));
            return false;
        }
        m_received.append(buffer, chunk);
    }
}

} // namespace dpresence
