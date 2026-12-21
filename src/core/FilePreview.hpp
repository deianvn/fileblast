#pragma once

#include <kitfs/Encoding.hpp>
#include <kitfs/Resource.hpp>
#include <kitfs/Types.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace fileblast::core {

struct FilePreviewData {
    std::string displayName;
    std::string displayPath;
    std::string copyablePath;
    std::string uriString;
    kitfs::Protocol protocol { kitfs::Protocol::Local };
    std::string category; // e.g. "Text", "Video", "Audio", "Image", "Archive", "Document", "File"
    std::uint64_t sizeBytes { 0 };
    std::string formattedSize;
    std::string modifiedText;
    bool isTextPreview { false };
    bool isArchivePreview { false };
    std::size_t archiveEntryCount { 0 };
    std::string archiveSmartFolderHint;
    bool truncated { false };
    std::vector<std::string> textLines;
    std::string previewError;
};

bool isTextPreviewExtension(std::string_view filename) noexcept;
bool isVideoFilename(std::string_view filename) noexcept;
std::string classifyFileCategory(std::string_view filename) noexcept;
std::string formatHumanFileSize(std::uint64_t bytes);

// Protocol-agnostic file inspector & text preview loader using KitFS::Resource.
// Reads up to maxPreviewBytes for text files, decoding UTF-8 or fallbackEncoding cleanly.
// Pass cachedEntry (when already available from a directory listing) to avoid redundant remote stat().
FilePreviewData loadFilePreview(
    const kitfs::Resource& resource,
    kitfs::TextEncoding fallbackEncoding = kitfs::TextEncoding::Auto,
    std::size_t maxPreviewBytes = 128u * 1024u,
    const kitfs::Entry* cachedEntry = nullptr
);

} // namespace fileblast::core
