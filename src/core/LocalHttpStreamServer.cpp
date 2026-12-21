#include "core/LocalHttpStreamServer.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <sstream>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace fileblast::core {
namespace {

void closeSocket(int fd) noexcept {
    if (fd < 0) return;
#if defined(_WIN32)
    closesocket(fd);
#else
    ::close(fd);
#endif
}

std::string lowerExtension(std::string_view filename) {
    const auto dot = filename.rfind('.');
    if (dot == std::string_view::npos || dot + 1 >= filename.size()) return {};
    std::string ext(filename.substr(dot));
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext;
}

std::string percentEncodeSegment(std::string_view input) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(input.size() * 2);
    for (unsigned char ch : input) {
        if (std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            out.push_back(static_cast<char>(ch));
        } else {
            out.push_back('%');
            out.push_back(kHex[(ch >> 4) & 0x0Fu]);
            out.push_back(kHex[ch & 0x0Fu]);
        }
    }
    return out.empty() ? "file.bin" : out;
}

std::string generateRandomToken() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<std::uint64_t> dist;
    char buf[33] {};
    std::snprintf(
        buf,
        sizeof(buf),
        "%016llx%016llx",
        static_cast<unsigned long long>(dist(gen)),
        static_cast<unsigned long long>(dist(gen))
    );
    return buf;
}

bool sendAll(int fd, const void* data, std::size_t len) noexcept {
    const auto* ptr = static_cast<const char*>(data);
    std::size_t sentTotal = 0;
    while (sentTotal < len) {
#if defined(_WIN32)
        const int n = ::send(fd, ptr + sentTotal, static_cast<int>(len - sentTotal), 0);
#elif defined(MSG_NOSIGNAL)
        const ssize_t n = ::send(fd, ptr + sentTotal, len - sentTotal, MSG_NOSIGNAL);
#else
        const ssize_t n = ::send(fd, ptr + sentTotal, len - sentTotal, 0);
#endif
        if (n < 0) {
#if !defined(_WIN32)
            if (errno == EINTR) continue;
#endif
            return false;
        }
        if (n == 0) return false;
        sentTotal += static_cast<std::size_t>(n);
    }
    return true;
}

bool parseByteRange(
    std::string_view rangeValue,
    std::uint64_t totalSize,
    std::uint64_t& startOut,
    std::uint64_t& endOut
) noexcept {
    if (totalSize == 0) return false;
    while (!rangeValue.empty() && std::isspace(static_cast<unsigned char>(rangeValue.front()))) {
        rangeValue.remove_prefix(1);
    }
    if (rangeValue.rfind("bytes=", 0) != 0) return false;
    rangeValue.remove_prefix(6);

    // Only serve the first range if multiple are listed
    if (const auto comma = rangeValue.find(','); comma != std::string_view::npos) {
        rangeValue = rangeValue.substr(0, comma);
    }
    const auto dash = rangeValue.find('-');
    if (dash == std::string_view::npos) return false;

    const auto left = rangeValue.substr(0, dash);
    const auto right = rangeValue.substr(dash + 1);

    auto parseU64 = [](std::string_view s, std::uint64_t& v) -> bool {
        if (s.empty()) return false;
        std::uint64_t acc = 0;
        for (char c : s) {
            if (c < '0' || c > '9') return false;
            const std::uint64_t d = static_cast<std::uint64_t>(c - '0');
            if (acc > (UINT64_MAX - d) / 10u) return false;
            acc = acc * 10u + d;
        }
        v = acc;
        return true;
    };

    if (left.empty()) {
        // Suffix range: bytes=-N (last N bytes)
        std::uint64_t suffix = 0;
        if (!parseU64(right, suffix) || suffix == 0) return false;
        if (suffix >= totalSize) {
            startOut = 0;
        } else {
            startOut = totalSize - suffix;
        }
        endOut = totalSize - 1;
        return true;
    }

    std::uint64_t s = 0;
    if (!parseU64(left, s) || s >= totalSize) return false;
    std::uint64_t e = totalSize - 1;
    if (!right.empty()) {
        if (!parseU64(right, e)) return false;
        if (e >= totalSize) e = totalSize - 1;
    }
    if (e < s) return false;
    startOut = s;
    endOut = e;
    return true;
}

} // namespace

std::string mimeTypeForFilename(std::string_view filename) noexcept {
    const std::string ext = lowerExtension(filename);
    // Video
    if (ext == ".mp4" || ext == ".m4v") return "video/mp4";
    if (ext == ".mkv") return "video/x-matroska";
    if (ext == ".webm") return "video/webm";
    if (ext == ".avi") return "video/x-msvideo";
    if (ext == ".mov") return "video/quicktime";
    if (ext == ".ts" || ext == ".m2ts") return "video/mp2t";
    if (ext == ".wmv") return "video/x-ms-wmv";
    if (ext == ".flv") return "video/x-flv";
    if (ext == ".3gp") return "video/3gpp";
    if (ext == ".mpg" || ext == ".mpeg") return "video/mpeg";
    // Audio
    if (ext == ".mp3") return "audio/mpeg";
    if (ext == ".flac") return "audio/flac";
    if (ext == ".wav") return "audio/wav";
    if (ext == ".ogg") return "audio/ogg";
    if (ext == ".aac") return "audio/aac";
    if (ext == ".m4a") return "audio/mp4";
    // Image
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".png") return "image/png";
    if (ext == ".webp") return "image/webp";
    if (ext == ".gif") return "image/gif";
    if (ext == ".bmp") return "image/bmp";
    // Documents / Archives / Text
    if (ext == ".pdf") return "application/pdf";
    if (ext == ".zip") return "application/zip";
    if (ext == ".rar") return "application/vnd.rar";
    if (ext == ".apk") return "application/vnd.android.package-archive";
    if (ext == ".txt" || ext == ".md" || ext == ".log" || ext == ".srt" || ext == ".sub" ||
        ext == ".vtt" || ext == ".json" || ext == ".xml" || ext == ".csv") {
        return "text/plain";
    }
    if (ext == ".html" || ext == ".htm") return "text/html";
    return "application/octet-stream";
}

LocalHttpStreamServer::~LocalHttpStreamServer() {
    stop();
}

bool LocalHttpStreamServer::start() {
    if (running_.load(std::memory_order_acquire)) {
        return true;
    }

#if !defined(_WIN32)
    ::signal(SIGPIPE, SIG_IGN);
#endif

    const int fd = static_cast<int>(::socket(AF_INET, SOCK_STREAM, 0));
    if (fd < 0) {
        return false;
    }

    int opt = 1;
    (void)::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(0); // Ephemeral free port

    if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        closeSocket(fd);
        return false;
    }
    if (::listen(fd, 16) != 0) {
        closeSocket(fd);
        return false;
    }

    sockaddr_in bound {};
    socklen_t boundLen = sizeof(bound);
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&bound), &boundLen) != 0) {
        closeSocket(fd);
        return false;
    }

    port_.store(ntohs(bound.sin_port), std::memory_order_release);
    listenFd_.store(fd, std::memory_order_release);
    running_.store(true, std::memory_order_release);

    acceptThread_ = std::thread([this]() { acceptLoop(); });
    return true;
}

void LocalHttpStreamServer::stop() {
    const bool wasRunning = running_.exchange(false, std::memory_order_acq_rel);
    const int fd = listenFd_.exchange(-1, std::memory_order_acq_rel);
    if (fd >= 0) {
#if !defined(_WIN32)
        ::shutdown(fd, SHUT_RDWR);
#endif
        closeSocket(fd);
    }
    if (acceptThread_.joinable()) {
        acceptThread_.join();
    }
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        for (int cfd : activeClientFds_) {
#if !defined(_WIN32)
            ::shutdown(cfd, SHUT_RDWR);
#else
            ::shutdown(cfd, SD_BOTH);
#endif
        }
    }
    for (int i = 0; i < 200 && activeClients_.load(std::memory_order_acquire) > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (wasRunning) {
        port_.store(0, std::memory_order_release);
        std::lock_guard<std::mutex> lock(entriesMutex_);
        entries_.clear();
    }
}

std::string LocalHttpStreamServer::serveResource(
    const kitfs::Resource& resource,
    std::optional<std::uint64_t> knownSizeBytes
) {
    if (!resource.valid()) return {};
    if (!start()) return {};

    const std::string token = generateRandomToken();
    std::string filename = resource.displayName();
    if (filename.empty()) filename = "stream.bin";

    Entry entry;
    entry.resource = resource;
    entry.filename = filename;
    entry.mimeType = mimeTypeForFilename(filename);
    entry.knownSize = knownSizeBytes;

    {
        std::lock_guard<std::mutex> lock(entriesMutex_);
        if (entries_.size() > 32) {
            entries_.clear();
        }
        entries_.emplace(token, std::move(entry));
    }

    return "http://127.0.0.1:" + std::to_string(port_.load(std::memory_order_acquire)) +
        "/" + token + "/" + percentEncodeSegment(filename);
}

void LocalHttpStreamServer::acceptLoop() {
    while (running_.load(std::memory_order_acquire)) {
        const int lfd = listenFd_.load(std::memory_order_acquire);
        if (lfd < 0) break;

        sockaddr_in peer {};
        socklen_t peerLen = sizeof(peer);
        const int cfd = static_cast<int>(::accept(lfd, reinterpret_cast<sockaddr*>(&peer), &peerLen));
        if (cfd < 0) {
            if (!running_.load(std::memory_order_acquire)) break;
#if !defined(_WIN32)
            if (errno == EINTR) continue;
#endif
            continue;
        }

#if defined(SO_NOSIGPIPE)
        int nosig = 1;
        (void)::setsockopt(cfd, SOL_SOCKET, SO_NOSIGPIPE, &nosig, sizeof(nosig));
#endif
#if !defined(_WIN32)
        timeval tv {};
        tv.tv_sec = 30;
        tv.tv_usec = 0;
        (void)::setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        (void)::setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif

        // Handle each client on its own worker thread so players can open multiple
        // concurrent byte-range probes (header + moov/cues + playback stream).
        activeClients_.fetch_add(1, std::memory_order_acq_rel);
        {
            std::lock_guard<std::mutex> lock(clientsMutex_);
            activeClientFds_.insert(cfd);
        }
        std::thread([this, cfd]() {
            handleClient(cfd);
            {
                std::lock_guard<std::mutex> lock(clientsMutex_);
                activeClientFds_.erase(cfd);
            }
            closeSocket(cfd);
            activeClients_.fetch_sub(1, std::memory_order_acq_rel);
        }).detach();
    }
}

void LocalHttpStreamServer::handleClient(int clientFd) {
    std::string req;
    req.reserve(1024);
    std::array<char, 2048> rbuf {};
    while (req.find("\r\n\r\n") == std::string::npos && req.size() < 16384u) {
        const auto n = ::recv(clientFd, rbuf.data(), rbuf.size(), 0);
        if (n <= 0) return;
        req.append(rbuf.data(), static_cast<std::size_t>(n));
    }

    const auto lineEnd = req.find("\r\n");
    if (lineEnd == std::string::npos) return;
    const std::string requestLine = req.substr(0, lineEnd);

    std::istringstream iss(requestLine);
    std::string method;
    std::string rawTarget;
    iss >> method >> rawTarget;

    auto sendSimple = [&](const char* status, const char* body) {
        std::ostringstream oss;
        oss << "HTTP/1.1 " << status << "\r\n"
            << "Content-Type: text/plain\r\n"
            << "Content-Length: " << std::strlen(body) << "\r\n"
            << "Connection: close\r\n\r\n"
            << body;
        const std::string s = oss.str();
        (void)sendAll(clientFd, s.data(), s.size());
    };

    if (method != "GET" && method != "HEAD") {
        sendSimple("405 Method Not Allowed", "Method Not Allowed");
        return;
    }

    // Parse token from "/<token>/..."
    std::string path = rawTarget;
    if (const auto q = path.find('?'); q != std::string::npos) {
        path.erase(q);
    }
    if (path.empty() || path.front() != '/') {
        sendSimple("404 Not Found", "Not Found");
        return;
    }
    const auto secondSlash = path.find('/', 1);
    const std::string token = (secondSlash == std::string::npos)
        ? path.substr(1)
        : path.substr(1, secondSlash - 1);

    Entry entry;
    {
        std::lock_guard<std::mutex> lock(entriesMutex_);
        const auto it = entries_.find(token);
        if (it == entries_.end()) {
            sendSimple("404 Not Found", "Stream token expired or invalid");
            return;
        }
        entry = it->second;
    }

    // Parse optional Range header (case-insensitive)
    std::string rangeHeader;
    {
        std::size_t pos = lineEnd + 2;
        while (pos < req.size()) {
            const auto nextEnd = req.find("\r\n", pos);
            if (nextEnd == std::string::npos || nextEnd == pos) break;
            const std::string_view hdr(req.data() + pos, nextEnd - pos);
            const auto colon = hdr.find(':');
            if (colon != std::string_view::npos) {
                std::string key(hdr.substr(0, colon));
                std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });
                if (key == "range") {
                    rangeHeader = std::string(hdr.substr(colon + 1));
                    break;
                }
            }
            pos = nextEnd + 2;
        }
    }

    auto streamRes = entry.resource.openRead();
    if (!streamRes) {
        sendSimple("502 Bad Gateway", "Failed to open remote stream");
        return;
    }
    auto& stream = *streamRes;

    std::uint64_t totalSize = 0;
    if (auto sz = stream->size(); sz.has_value()) {
        totalSize = *sz;
    } else if (entry.knownSize.has_value()) {
        totalSize = *entry.knownSize;
    } else if (auto st = entry.resource.stat(); st.ok()) {
        totalSize = st->size;
    }

    std::uint64_t startPos = 0;
    std::uint64_t endPos = (totalSize > 0) ? (totalSize - 1) : 0;
    bool isPartial = false;

    if (!rangeHeader.empty() && totalSize > 0 && stream->canSeek()) {
        if (!parseByteRange(rangeHeader, totalSize, startPos, endPos)) {
            std::ostringstream oss;
            oss << "HTTP/1.1 416 Range Not Satisfiable\r\n"
                << "Content-Range: bytes */" << totalSize << "\r\n"
                << "Content-Length: 0\r\n"
                << "Connection: close\r\n\r\n";
            const std::string s = oss.str();
            (void)sendAll(clientFd, s.data(), s.size());
            return;
        }
        isPartial = true;
    }

    const std::uint64_t contentLen = (totalSize > 0) ? (endPos - startPos + 1) : 0;

    std::ostringstream resp;
    if (isPartial) {
        resp << "HTTP/1.1 206 Partial Content\r\n";
    } else {
        resp << "HTTP/1.1 200 OK\r\n";
    }
    resp << "Content-Type: " << entry.mimeType << "\r\n";
    if (stream->canSeek() && totalSize > 0) {
        resp << "Accept-Ranges: bytes\r\n";
    } else {
        resp << "Accept-Ranges: none\r\n";
    }
    if (isPartial) {
        resp << "Content-Range: bytes " << startPos << "-" << endPos << "/" << totalSize << "\r\n";
    }
    if (totalSize > 0) {
        resp << "Content-Length: " << contentLen << "\r\n";
    }
    resp << "Connection: close\r\n\r\n";

    const std::string headerStr = resp.str();
    if (!sendAll(clientFd, headerStr.data(), headerStr.size())) {
        return;
    }
    if (method == "HEAD") {
        return;
    }

    if (startPos > 0) {
        if (!stream->seek(startPos)) {
            return;
        }
    }

    std::vector<std::uint8_t> chunk(128u * 1024u);
    std::uint64_t remaining = (totalSize > 0) ? contentLen : UINT64_MAX;
    while (running_.load(std::memory_order_acquire) && remaining > 0) {
        const std::size_t want = static_cast<std::size_t>(
            std::min<std::uint64_t>(remaining, chunk.size())
        );
        auto got = stream->read(chunk.data(), want);
        if (!got || *got == 0) break;
        if (!sendAll(clientFd, chunk.data(), *got)) break;
        if (totalSize > 0) {
            remaining -= *got;
        }
    }
}

} // namespace fileblast::core
