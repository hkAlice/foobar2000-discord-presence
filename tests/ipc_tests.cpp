#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "discord_ipc.h"
#include "json.h"
#include <atomic>
#include <cstring>
#include <exception>
#include <iostream>
#include <stdexcept>

namespace dpresence { void log(const char*, ...) {} }
using namespace dpresence;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

class MockDiscord {
public:
    explicit MockDiscord(std::function<void(MockDiscord&)> script) {
        static std::atomic<unsigned> next{0};
        prefix = "\\\\.\\pipe\\dpresence-test-" + std::to_string(GetCurrentProcessId()) + "-" +
                 std::to_string(++next) + "-";
        pipe = CreateNamedPipeA((prefix + "0").c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_NOWAIT, 1, 65536, 65536, 0, nullptr);
        check(pipe != INVALID_HANDLE_VALUE, "Cannot create mock pipe");
        thread = std::thread([this, script] {
            try {
                const auto deadline = GetTickCount64() + 3000;
                for (;;) {
                    if (ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) break;
                    check(!stop && GetTickCount64() < deadline, "Mock accept timed out");
                    Sleep(1);
                }
                script(*this);
            } catch (...) { failure = std::current_exception(); }
            done = true;
        });
    }
    ~MockDiscord() {
        stop = true;
        if (thread.joinable()) thread.join();
        CloseHandle(pipe);
    }
    void finish() {
        const auto deadline = GetTickCount64() + 3000;
        while (!done && GetTickCount64() < deadline) Sleep(1);
        check(done, "Mock script did not finish");
        thread.join();
        if (failure) std::rethrow_exception(failure);
    }
    std::string read(uint32_t expectedOpcode) {
        uint32_t header[2]{};
        exact(header, sizeof(header));
        check(header[0] == expectedOpcode && header[1] <= 1024 * 1024, "Unexpected RPC frame");
        std::string payload(header[1], '\0');
        if (!payload.empty()) exact(payload.data(), header[1]);
        return payload;
    }
    void send(uint32_t opcode, const std::string& payload, bool fragment = false) {
        std::string frame(8, '\0');
        const auto length = static_cast<uint32_t>(payload.size());
        std::memcpy(frame.data(), &opcode, 4);
        std::memcpy(frame.data() + 4, &length, 4);
        frame += payload;
        const auto write = [&](const char* bytes, DWORD count) {
            DWORD written = 0;
            check(WriteFile(pipe, bytes, count, &written, nullptr) && written == count, "Mock write failed");
        };
        if (fragment) {
            write(frame.data(), 3); // Split even the header across separate reads.
            Sleep(15);
            write(frame.data() + 3, static_cast<DWORD>(frame.size() - 3));
        } else write(frame.data(), static_cast<DWORD>(frame.size()));
    }
    void acknowledge(const std::string& command) {
        std::string nonce;
        check(json::find_string(command, "nonce", nonce), "Missing request nonce");
        send(1, "{\"cmd\":\"SET_ACTIVITY\",\"evt\":null,\"nonce\":" + json::quote(nonce.c_str()) + "}", true);
    }
    std::string prefix;
private:
    void exact(void* bytes, DWORD count) {
        DWORD total = 0;
        const auto deadline = GetTickCount64() + 3000;
        while (total < count) {
            check(!stop && GetTickCount64() < deadline, "Mock read timed out");
            DWORD available = 0;
            check(PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) != FALSE, "Mock connection lost");
            if (!available) { Sleep(1); continue; }
            DWORD received = 0;
            const DWORD wanted = available < count - total ? available : count - total;
            check(ReadFile(pipe, static_cast<char*>(bytes) + total, wanted, &received, nullptr) && received,
                  "Mock read failed");
            total += received;
        }
    }
    HANDLE pipe = INVALID_HANDLE_VALUE;
    std::thread thread;
    std::atomic<bool> stop{false}, done{false};
    std::exception_ptr failure;
};

void wait_status(DiscordIpc& ipc, const char* expected) {
    const auto deadline = GetTickCount64() + 2000;
    while (ipc.status() != expected && GetTickCount64() < deadline) {
        check(ipc.poll(), "Unexpected disconnect");
        Sleep(1);
    }
    check(ipc.status() == expected, "Unexpected transport status");
}

void activity_and_clear() {
    MockDiscord server([](MockDiscord& mock) {
        check(mock.read(0).find("123456789012345678") != std::string::npos, "Wrong application ID");
        mock.send(3, "ping");
        check(mock.read(4) == "ping", "Missing PONG");
        mock.send(1, "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\"}", true);
        const auto activity = mock.read(1);
        check(activity.find("\"name\":\"Artist\"") != std::string::npos, "Wrong activity payload");
        mock.acknowledge(activity);
        const auto clear = mock.read(1);
        check(clear.find("\"activity\":null") != std::string::npos, "Presence was not cleared");
        mock.acknowledge(clear);
    });
    DiscordIpc ipc({}, server.prefix);
    check(ipc.connect("123456789012345678"), "Handshake failed");
    check(ipc.status() == "Connected", "Missing READY status");
    check(ipc.set_activity("{\"type\":2,\"name\":\"Artist\"}"), "Update write failed");
    check(ipc.status() == "Waiting for reply", "Missing pending status");
    wait_status(ipc, "Connected");
    check(ipc.set_activity({}), "Clear write failed");
    wait_status(ipc, "Cleared");
    server.finish();
    ipc.close();
    check(ipc.status() == "Not connected", "Close did not reset status");
}

void rejected_handshake() {
    MockDiscord server([](MockDiscord& mock) {
        mock.read(0);
        mock.send(1, "{\"evt\":\"ERROR\",\"data\":{\"message\":\"Bad application\"}}", true);
    });
    DiscordIpc ipc({}, server.prefix);
    check(!ipc.connect("123456789012345678"), "Rejected handshake was accepted");
    check(ipc.status() == "Rejected: Bad application", "Handshake rejection was lost");
    server.finish();
}

void rejected_update() {
    MockDiscord server([](MockDiscord& mock) {
        mock.read(0);
        mock.send(1, "{\"evt\":\"READY\"}");
        mock.read(1);
        mock.send(1, "{\"cmd\":\"SET_ACTIVITY\",\"evt\":\"ERROR\",\"data\":{\"message\":\"Update blocked\"}}", true);
    });
    std::string reported;
    DiscordIpc ipc([&](const std::string& error) { reported = error; }, server.prefix);
    check(ipc.connect("123456789012345678"), "Handshake failed");
    check(ipc.set_activity("{}"), "Update write failed");
    const auto deadline = GetTickCount64() + 2000;
    while (ipc.connected() && GetTickCount64() < deadline) { ipc.poll(); Sleep(1); }
    check(!ipc.connected(), "Rejected connection remained usable");
    check(ipc.status() == "Rejected: Update blocked" && reported == "Update blocked", "RPC rejection was lost");
    server.finish();
}
} // namespace

int main() {
    try {
        activity_and_clear(); std::cout << "PASS RPC handshake, PING/PONG, fragmented replies, update and clear\n";
        rejected_handshake(); std::cout << "PASS rejected handshake diagnostics\n";
        rejected_update(); std::cout << "PASS rejected activity diagnostics\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
