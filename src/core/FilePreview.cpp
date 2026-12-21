#include "core/FilePreview.hpp"

#include <kitfs/Archive.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <ctime>

namespace fileblast::core {
namespace {

std::string lowerExtension(std::string_view filename) {
    const auto dot = filename.rfind('.');
    if (dot == std::string_view::npos || dot + 1 >= filename.size()) {
        return {};
    }
    std::string ext(filename.substr(dot));
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext;
}

std::string formatUnixTime(std::int64_t unixSec) {
    if (unixSec <= 0) return "Unknown";
    const std::time_t tt = static_cast<std::time_t>(unixSec);
    std::tm tmBuf {};
#if defined(_WIN32)
    localtime_s(&tmBuf, &tt);
#else
    localtime_r(&tt, &tmBuf);
#endif
    char buf[32] {};
    std::snprintf(
        buf,
        sizeof(buf),
        "%04d-%02d-%02d %02d:%02d",
        tmBuf.tm_year + 1900,
        tmBuf.tm_mon + 1,
        tmBuf.tm_mday,
        tmBuf.tm_hour,
        tmBuf.tm_min
    );
    return buf;
}

bool containsBinaryNuls(std::string_view raw) noexcept {
    const std::size_t probe = std::min<std::size_t>(raw.size(), 4096u);
    for (std::size_t i = 0; i < probe; ++i) {
        if (raw[i] == '\0') return true;
    }
    return false;
}

std::vector<std::string> splitPreviewLines(std::string_view utf8Text, std::size_t maxLines = 400) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= utf8Text.size() && lines.size() < maxLines) {
        const auto nl = utf8Text.find('\n', start);
        std::string_view seg = (nl == std::string_view::npos)
            ? utf8Text.substr(start)
            : utf8Text.substr(start, nl - start);
        if (!seg.empty() && seg.back() == '\r') {
            seg.remove_suffix(1);
        }
        std::string cleaned;
        cleaned.reserve(seg.size());
        for (char ch : seg) {
            if (ch == '\t') {
                cleaned += "    ";
            } else if (static_cast<unsigned char>(ch) >= 32 || static_cast<unsigned char>(ch) >= 128) {
                cleaned.push_back(ch);
            }
        }
        lines.push_back(std::move(cleaned));
        if (nl == std::string_view::npos) break;
        start = nl + 1;
    }
    return lines;
}

} // namespace

bool isTextPreviewExtension(std::string_view filename) noexcept {
    static constexpr std::array<std::string_view, 28> kTextExts {
        ".txt", ".md", ".log", ".json", ".xml", ".yaml", ".yml", ".toml",
        ".ini", ".cfg", ".conf", ".csv", ".tsv", ".srt", ".sub", ".vtt",
        ".ass", ".c", ".cc", ".cpp", ".h", ".hh", ".hpp", ".py",
        ".sh", ".cmake", ".html", ".css"
    };
    const std::string ext = lowerExtension(filename);
    for (const auto candidate : kTextExts) {
        if (ext == candidate) return true;
    }
    return false;
}

bool isVideoFilename(std::string_view filename) noexcept {
    static constexpr std::array<std::string_view, 13> kVideoExts {
        ".mkv", ".mp4", ".avi", ".mov", ".webm", ".m4v", ".ts",
        ".m2ts", ".wmv", ".flv", ".3gp", ".mpg", ".mpeg"
    };
    const std::string ext = lowerExtension(filename);
    for (const auto candidate : kVideoExts) {
        if (ext == candidate) return true;
    }
    return false;
}

std::string classifyFileCategory(std::string_view filename) noexcept {
    const std::string ext = lowerExtension(filename);
    if (isTextPreviewExtension(filename)) return "Text Document";
    if (isVideoFilename(filename)) return "Video";
    if (ext == ".mp3" || ext == ".flac" || ext == ".wav" || ext == ".ogg" ||
        ext == ".aac" || ext == ".m4a") return "Audio";
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp" ||
        ext == ".gif" || ext == ".bmp") return "Image";
    if (ext == ".zip" || ext == ".tar" || ext == ".gz" || ext == ".7z" ||
        ext == ".rar" || ext == ".xz") return "Archive";
    if (ext == ".pdf" || ext == ".doc" || ext == ".docx" || ext == ".epub") return "Document";
    if (ext == ".nes" || ext == ".sfc" || ext == ".smc" || ext == ".gba" ||
        ext == ".gb" || ext == ".z64" || ext == ".iso" || ext == ".chd") return "Game ROM";
    return "File";
}

std::string formatHumanFileSize(std::uint64_t bytes) {
    char buf[40] {};
    if (bytes < 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else if (bytes < 1024ULL * 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

FilePreviewData loadFilePreview(
    const kitfs::Resource& resource,
    kitfs::TextEncoding fallbackEncoding,
    std::size_t maxPreviewBytes,
    const kitfs::Entry* cachedEntry
) {
    FilePreviewData out;
    if (!resource.valid()) {
        out.previewError = "Invalid resource";
        return out;
    }

    out.displayName = resource.displayName();
    out.displayPath = resource.displayPath();
    out.uriString = resource.uriString();
    if (auto local = resource.uri().toLocalPath(); local.has_value()) {
        out.copyablePath = local->string();
    } else {
        out.copyablePath = out.uriString;
    }
    out.protocol = resource.uri().protocol();
    out.category = classifyFileCategory(out.displayName);

    if (cachedEntry != nullptr) {
        out.sizeBytes = cachedEntry->size;
        out.formattedSize = formatHumanFileSize(cachedEntry->size);
        out.modifiedText = formatUnixTime(cachedEntry->modifiedTimeUnix.value_or(0));
    } else if (auto st = resource.stat(); st.ok()) {
        out.sizeBytes = st->size;
        out.formattedSize = formatHumanFileSize(st->size);
        out.modifiedText = formatUnixTime(st->modifiedTimeUnix.value_or(0));
    } else {
        out.formattedSize = "Unknown";
        out.modifiedText = "Unknown";
    }

    if (resource.isArchive()) {
        out.isArchivePreview = true;
        const auto fmt = kitfs::detectArchiveFormat(out.displayName);
        out.category = (fmt == kitfs::ArchiveFormat::Rar) ? "RAR Archive" : "ZIP Archive";
        auto entriesRes = resource.listArchiveEntries(fallbackEncoding);
        if (!entriesRes) {
            out.previewError = entriesRes.error().message;
            return out;
        }
        out.archiveEntryCount = entriesRes->size();
        const auto singleTop = kitfs::detectSingleTopLevelFolder(*entriesRes);
        if (singleTop.has_value()) {
            out.archiveSmartFolderHint = "Auto subfolder: uses '" + *singleTop + "/'";
        } else {
            out.archiveSmartFolderHint =
                "Auto subfolder: creates '" + kitfs::archiveStemName(out.displayName) + "/'";
        }

        out.textLines.push_back(
            std::to_string(out.archiveEntryCount) + " item(s)  |  " + out.archiveSmartFolderHint
        );
        out.textLines.push_back("------------------------------------------------");
        constexpr std::size_t kMaxListedEntries = 380;
        const std::size_t limit = std::min(entriesRes->size(), kMaxListedEntries);
        for (std::size_t i = 0; i < limit; ++i) {
            const auto& e = (*entriesRes)[i];
            if (e.isDirectory) {
                out.textLines.push_back("[DIR]  " + e.path + "/");
            } else {
                std::string line = e.path + "  (" + formatHumanFileSize(e.uncompressedSize) + ")";
                if (e.isEncrypted) line += " [LOCKED]";
                out.textLines.push_back(std::move(line));
            }
        }
        if (entriesRes->size() > kMaxListedEntries) {
            out.truncated = true;
            out.textLines.push_back(
                "... +" + std::to_string(entriesRes->size() - kMaxListedEntries) + " more item(s)"
            );
        }
        out.isTextPreview = true;
        return out;
    }

    if (!isTextPreviewExtension(out.displayName)) {
        return out;
    }

    auto streamRes = resource.openRead();
    if (!streamRes) {
        out.previewError = streamRes.error().message;
        return out;
    }

    std::string raw;
    raw.reserve(std::min<std::size_t>(maxPreviewBytes, 32768u));
    std::array<char, 8192> buf {};
    while (raw.size() < maxPreviewBytes) {
        const std::size_t want = std::min<std::size_t>(buf.size(), maxPreviewBytes - raw.size());
        auto got = (*streamRes)->read(buf.data(), want);
        if (!got) {
            out.previewError = got.error().message;
            return out;
        }
        if (*got == 0) break;
        raw.append(buf.data(), *got);
    }

    if (out.sizeBytes == 0 && !raw.empty()) {
        out.sizeBytes = raw.size();
        out.formattedSize = formatHumanFileSize(out.sizeBytes);
    }
    if (out.sizeBytes > raw.size()) {
        out.truncated = true;
    }

    // Strip UTF-8 BOM if present
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }

    if (containsBinaryNuls(raw)) {
        out.category = "Binary File";
        out.isTextPreview = false;
        return out;
    }

    const std::string decoded = kitfs::decodeFilenameToUtf8(raw, fallbackEncoding);
    out.textLines = splitPreviewLines(decoded, 400);
    out.isTextPreview = true;
    return out;
}

} // namespace fileblast::core
