#pragma once

#include <kitfs/Resource.hpp>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace fileblast::core {

std::string mimeTypeForFilename(std::string_view filename) noexcept;

// Lightweight loopback-only (127.0.0.1) HTTP/1.1 streaming server with full
// byte-range (HTTP 206 Partial Content) support backed by KitFS::Resource.
// Allows external video/audio/document apps (e.g. VLC, Mi Video, MX Player)
// to play and scrub multi-GB SMB/WebDAV/FTP files immediately without
// downloading the file first or blocking the UI thread.
class LocalHttpStreamServer {
public:
    LocalHttpStreamServer() = default;
    ~LocalHttpStreamServer();

    LocalHttpStreamServer(const LocalHttpStreamServer&) = delete;
    LocalHttpStreamServer& operator=(const LocalHttpStreamServer&) = delete;

    bool start();
    void stop();
    bool isRunning() const noexcept { return running_.load(std::memory_order_acquire); }
    std::uint16_t port() const noexcept { return port_.load(std::memory_order_acquire); }

    // Registers a KitFS resource and returns a localhost streaming URL
    // (http://127.0.0.1:<port>/<token>/<encoded-name>). Starts the server lazily.
    std::string serveResource(
        const kitfs::Resource& resource,
        std::optional<std::uint64_t> knownSizeBytes = std::nullopt
    );

private:
    struct Entry {
        kitfs::Resource resource;
        std::string filename;
        std::string mimeType;
        std::optional<std::uint64_t> knownSize;
    };

    void acceptLoop();
    void handleClient(int clientFd);

    std::atomic<bool> running_ { false };
    std::atomic<std::uint16_t> port_ { 0 };
    std::atomic<int> listenFd_ { -1 };
    std::thread acceptThread_;

    mutable std::mutex entriesMutex_;
    std::unordered_map<std::string, Entry> entries_;

    std::mutex clientsMutex_;
    std::unordered_set<int> activeClientFds_;
    std::atomic<int> activeClients_ { 0 };
};

} // namespace fileblast::core
