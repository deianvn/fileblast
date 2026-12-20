#pragma once

#include <kitfs/Encoding.hpp>
#include <kitfs/FileSystem.hpp>
#include <kitfs/Types.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fileblast::core {

enum class LayoutPreference : std::uint8_t {
    Auto = 0,
    Tv,
    Phone,
};

std::string_view layoutPreferenceKey(LayoutPreference pref) noexcept;
std::string_view layoutPreferenceDisplayName(LayoutPreference pref) noexcept;
LayoutPreference layoutPreferenceFromKey(std::string_view key) noexcept;

// Persists user-registered KitFS sources (Local, SMB/SMBS, WebDAV/WebDAVS, FTP/FTPS),
// default fallback filename encoding, hidden files toggle, and TV/Phone layout preference.
class FileBlastConfig {
public:
    explicit FileBlastConfig(std::filesystem::path dataDir);

    const std::filesystem::path& dataDir() const noexcept { return dataDir_; }
    std::filesystem::path credentialsVaultPath() const { return dataDir_ / "credentials.vault"; }
    std::filesystem::path favouritesPath() const { return dataDir_ / "favourites.cfg"; }

    bool upsertMount(kitfs::MountConfig mount, std::string* errorOut = nullptr);
    bool removeMount(std::string_view id);
    const std::vector<kitfs::MountConfig>& customMounts() const noexcept { return customMounts_; }
    void applyMountsTo(kitfs::FileSystem& fs) const;

    void setDefaultFilenameEncoding(std::string encodingKey);
    const std::string& defaultFilenameEncoding() const noexcept { return defaultFilenameEncoding_; }

    void setShowHiddenFiles(bool show) noexcept { showHiddenFiles_ = show; }
    bool showHiddenFiles() const noexcept { return showHiddenFiles_; }

    void setLayoutPreference(LayoutPreference pref) noexcept { layoutPref_ = pref; }
    LayoutPreference layoutPreference() const noexcept { return layoutPref_; }

    bool save(std::string* errorOut = nullptr) const;
    bool load(std::string* errorOut = nullptr);

private:
    std::filesystem::path dataDir_;
    std::vector<kitfs::MountConfig> customMounts_;
    std::string defaultFilenameEncoding_ { "auto" };
    bool showHiddenFiles_ { false };
    LayoutPreference layoutPref_ { LayoutPreference::Auto };
};

} // namespace fileblast::core
