#include "core/FileBlastConfig.hpp"

#include <kitfs/Uri.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace fileblast::core {
namespace {

std::string escapeField(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (unsigned char ch : input) {
        if (ch == '%' || ch == '|' || ch == '\n' || ch == '\r') {
            static constexpr char kHex[] = "0123456789ABCDEF";
            out.push_back('%');
            out.push_back(kHex[(ch >> 4) & 0xFu]);
            out.push_back(kHex[ch & 0xFu]);
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}

int hexVal(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

std::string unescapeField(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
            const int hi = hexVal(input[i + 1]);
            const int lo = hexVal(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

std::vector<std::string> splitBy(std::string_view s, char delim) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= s.size()) {
        const auto pos = s.find(delim, start);
        if (pos == std::string_view::npos) {
            parts.emplace_back(s.substr(start));
            break;
        }
        parts.emplace_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

} // namespace

std::string_view layoutPreferenceKey(LayoutPreference pref) noexcept {
    switch (pref) {
    case LayoutPreference::Tv: return "tv";
    case LayoutPreference::Phone: return "phone";
    default: return "auto";
    }
}

std::string_view layoutPreferenceDisplayName(LayoutPreference pref) noexcept {
    switch (pref) {
    case LayoutPreference::Tv: return "TV (10-Foot + Actions Rail)";
    case LayoutPreference::Phone: return "Phone (Tap + Hold Actions)";
    default: return "Auto (TV / Phone)";
    }
}

LayoutPreference layoutPreferenceFromKey(std::string_view key) noexcept {
    std::string lower(key);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (lower == "tv") return LayoutPreference::Tv;
    if (lower == "phone" || lower == "mobile") return LayoutPreference::Phone;
    return LayoutPreference::Auto;
}

FileBlastConfig::FileBlastConfig(std::filesystem::path dataDir)
    : dataDir_(std::move(dataDir)) {}

bool FileBlastConfig::upsertMount(kitfs::MountConfig mount, std::string* errorOut) {
    if (mount.id.empty()) {
        if (errorOut) *errorOut = "Mount ID cannot be empty.";
        return false;
    }
    auto parsed = kitfs::Uri::parse(mount.rootUri);
    if (!parsed) {
        if (errorOut) *errorOut = parsed.error().message;
        return false;
    }
    mount.rootUri = parsed->withoutCredentials().toString(false);
    if (mount.label.empty()) {
        mount.label = mount.id;
    }
    mount.defaultCredentials.reset();

    for (auto& existing : customMounts_) {
        if (existing.id == mount.id) {
            existing = std::move(mount);
            return true;
        }
    }
    customMounts_.push_back(std::move(mount));
    return true;
}

bool FileBlastConfig::removeMount(std::string_view id) {
    const auto before = customMounts_.size();
    customMounts_.erase(
        std::remove_if(
            customMounts_.begin(),
            customMounts_.end(),
            [id](const kitfs::MountConfig& m) { return m.id == id; }
        ),
        customMounts_.end()
    );
    return customMounts_.size() != before;
}

void FileBlastConfig::applyMountsTo(kitfs::FileSystem& fs) const {
    for (const auto& mount : customMounts_) {
        (void)fs.addMount(mount);
    }
}

void FileBlastConfig::setDefaultFilenameEncoding(std::string encodingKey) {
    defaultFilenameEncoding_ = encodingKey.empty()
        ? "auto"
        : std::string(kitfs::textEncodingKey(kitfs::textEncodingFromKey(encodingKey)));
}

bool FileBlastConfig::save(std::string* errorOut) const {
    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);
    if (ec) {
        if (errorOut) *errorOut = ec.message();
        return false;
    }

    std::ostringstream out;
    out << "FILEBLAST_CFG_V1\n";
    out << "FSENC|" << escapeField(defaultFilenameEncoding_) << '\n';
    out << "HIDDEN|" << (showHiddenFiles_ ? "1" : "0") << '\n';
    out << "LAYOUT|" << escapeField(layoutPreferenceKey(layoutPref_)) << '\n';

    for (const auto& m : customMounts_) {
        out << "MOUNT|"
            << escapeField(m.id) << '|'
            << escapeField(m.label) << '|'
            << escapeField(m.rootUri) << '|'
            << (m.requiresCredentials ? "1" : "0") << '|'
            << (m.readOnly ? "1" : "0") << '|'
            << (m.filenameEncoding.has_value()
                    ? escapeField(kitfs::textEncodingKey(*m.filenameEncoding))
                    : "")
            << '\n';
    }

    const auto target = dataDir_ / "fileblast.cfg";
    const auto tmp = dataDir_ / "fileblast.cfg.tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            if (errorOut) *errorOut = "Could not open temp config file for writing.";
            return false;
        }
        const std::string data = out.str();
        ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
        ofs.flush();
        if (!ofs) {
            if (errorOut) *errorOut = "Failed writing temp config file.";
            return false;
        }
    }
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        if (errorOut) *errorOut = ec.message();
        return false;
    }
    return true;
}

bool FileBlastConfig::load(std::string* errorOut) {
    const auto target = dataDir_ / "fileblast.cfg";
    std::error_code ec;
    if (!std::filesystem::exists(target, ec)) {
        customMounts_.clear();
        defaultFilenameEncoding_ = "auto";
        showHiddenFiles_ = false;
        layoutPref_ = LayoutPreference::Auto;
        return true;
    }

    std::ifstream ifs(target, std::ios::binary);
    if (!ifs) {
        if (errorOut) *errorOut = "Failed to open config file.";
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::istringstream in(ss.str());
    std::string line;
    if (!std::getline(in, line) || line != "FILEBLAST_CFG_V1") {
        if (errorOut) *errorOut = "Unsupported FileBlast config version.";
        return false;
    }

    customMounts_.clear();
    defaultFilenameEncoding_ = "auto";
    showHiddenFiles_ = false;
    layoutPref_ = LayoutPreference::Auto;

    while (std::getline(in, line)) {
        if (line.empty()) continue;
        const auto cols = splitBy(line, '|');
        if (cols.empty()) continue;
        if (cols[0] == "FSENC" && cols.size() >= 2) {
            setDefaultFilenameEncoding(unescapeField(cols[1]));
        } else if (cols[0] == "HIDDEN" && cols.size() >= 2) {
            showHiddenFiles_ = (cols[1] == "1");
        } else if (cols[0] == "LAYOUT" && cols.size() >= 2) {
            layoutPref_ = layoutPreferenceFromKey(unescapeField(cols[1]));
        } else if (cols[0] == "MOUNT" && cols.size() >= 6) {
            kitfs::MountConfig m;
            m.id = unescapeField(cols[1]);
            m.label = unescapeField(cols[2]);
            m.rootUri = unescapeField(cols[3]);
            m.requiresCredentials = (cols[4] == "1");
            m.readOnly = (cols[5] == "1");
            if (cols.size() >= 7 && !cols[6].empty()) {
                m.filenameEncoding = kitfs::textEncodingFromKey(unescapeField(cols[6]));
            }
            (void)upsertMount(std::move(m));
        }
    }
    return true;
}

} // namespace fileblast::core
