#include "TestHarness.hpp"

#include "core/FileBlastConfig.hpp"
#include "core/FilePreview.hpp"

#include <kitfs/kitfs.hpp>

#include <filesystem>
#include <vector>

namespace {

using namespace fileblast::core;

void testConfigPersistenceRoundTrip() {
    const auto root = std::filesystem::temp_directory_path() / "fileblast_cfg_test";
    std::filesystem::remove_all(root);

    FileBlastConfig cfg(root);
    cfg.setDefaultFilenameEncoding("cp1251");
    cfg.setShowHiddenFiles(true);
    cfg.setLayoutPreference(LayoutPreference::Phone);
    FB_REQUIRE(
        cfg.upsertMount({
            "smb_home", "Home NAS", "smb://alice:secret@192.168.1.50/Files",
            false, std::nullopt, false, kitfs::TextEncoding::Cp1251
        }),
        "Upsert SMB mount"
    );
    FB_REQUIRE(
        cfg.upsertMount({
            "dav_cloud", "Cloud DAV", "webdavs://cloud.example.com/dav",
            false, std::nullopt, false, std::nullopt
        }),
        "Upsert WebDAVS mount"
    );
    FB_REQUIRE(cfg.save(), "Save FileBlastConfig");

    FileBlastConfig reloaded(root);
    FB_REQUIRE(reloaded.load(), "Reload FileBlastConfig");
    FB_REQUIRE(reloaded.defaultFilenameEncoding() == "cp1251", "Default filename encoding persisted");
    FB_REQUIRE(reloaded.showHiddenFiles() == true, "Show hidden files persisted");
    FB_REQUIRE(reloaded.layoutPreference() == LayoutPreference::Phone, "Phone layout preference persisted");
    FB_REQUIRE(reloaded.customMounts().size() == 2, "2 custom mounts persisted");
    FB_REQUIRE(
        reloaded.customMounts()[0].rootUri == "smb://192.168.1.50/Files",
        "Credentials stripped from persisted URI"
    );
    FB_REQUIRE(
        reloaded.customMounts()[0].filenameEncoding == kitfs::TextEncoding::Cp1251,
        "Per-mount CP1251 filename encoding persisted"
    );
    FB_REQUIRE(
        !reloaded.customMounts()[1].filenameEncoding.has_value(),
        "Second mount inherits app default encoding"
    );

    std::filesystem::remove_all(root);
}

void testFilePreviewTextCp1251AndBinaryMetadata() {
    const auto root = std::filesystem::temp_directory_path() / "fileblast_preview_test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);

    kitfs::FileSystem fs(kitfs::TextEncoding::Cp1251);

    // 1. UTF-8 markdown text file
    auto mdRes = fs.localResource(root / "notes.md");
    FB_REQUIRE(mdRes.writeText("# Hello\nLine two\nМатрица").ok(), "Write notes.md");
    const auto mdPrev = loadFilePreview(mdRes, kitfs::TextEncoding::Auto);
    FB_REQUIRE(mdPrev.isTextPreview, "Markdown file opens as text preview");
    FB_REQUIRE(mdPrev.textLines.size() == 3, "3 lines parsed");
    FB_REQUIRE(mdPrev.textLines[2] == "Матрица", "UTF-8 Cyrillic preserved cleanly");

    // 2. Legacy CP1251 Cyrillic text file ("Привет мир!")
    auto cpRes = fs.localResource(root / "legacy.txt");
    const std::string cp1251Text = "\xCF\xF0\xE8\xE2\xE5\xF2 \xEC\xE8\xF0!";
    FB_REQUIRE(cpRes.writeText(cp1251Text).ok(), "Write CP1251 legacy.txt");
    const auto cpPrev = loadFilePreview(cpRes, kitfs::TextEncoding::Cp1251);
    FB_REQUIRE(cpPrev.isTextPreview, "Legacy text file opens as text preview");
    FB_REQUIRE(!cpPrev.textLines.empty() && cpPrev.textLines[0] == "Привет мир!", "CP1251 decoded to UTF-8 Cyrillic");

    // 3. Non-text video file -> metadata card (not text preview)
    auto vidRes = fs.localResource(root / "movie.mkv");
    const std::vector<std::uint8_t> binBytes { 0x1A, 0x45, 0xDF, 0xA3, 0x00, 0x01, 0x02 };
    FB_REQUIRE(vidRes.writeAll(binBytes).ok(), "Write movie.mkv");
    const auto vidPrev = loadFilePreview(vidRes, kitfs::TextEncoding::Auto);
    FB_REQUIRE(!vidPrev.isTextPreview, "MKV does not open as text preview");
    FB_REQUIRE(vidPrev.category == "Video", "MKV classified as Video");
    FB_REQUIRE(vidPrev.sizeBytes == binBytes.size(), "Exact byte size reported");

    // 4. ZIP archive preview -> lists entries & shows smart Auto Subfolder hint!
    auto makeStoredZip = [](const std::vector<std::pair<std::string, std::string>>& files) {
        auto crc32Fn = [](const std::uint8_t* data, std::size_t len) {
            std::uint32_t crc = 0xFFFFFFFFu;
            for (std::size_t i = 0; i < len; ++i) {
                crc ^= data[i];
                for (int b = 0; b < 8; ++b) crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
            }
            return ~crc;
        };
        std::vector<std::uint8_t> buf;
        auto p16 = [&](std::uint16_t v) { buf.push_back(v & 0xFFu); buf.push_back((v >> 8) & 0xFFu); };
        auto p32 = [&](std::uint32_t v) {
            buf.push_back(v & 0xFFu); buf.push_back((v >> 8) & 0xFFu);
            buf.push_back((v >> 16) & 0xFFu); buf.push_back((v >> 24) & 0xFFu);
        };
        std::vector<std::uint32_t> offs, crcs;
        for (const auto& [name, body] : files) {
            offs.push_back(static_cast<std::uint32_t>(buf.size()));
            const std::uint32_t c = crc32Fn(reinterpret_cast<const std::uint8_t*>(body.data()), body.size());
            crcs.push_back(c);
            p32(0x04034B50u); p16(20); p16(0x0800); p16(0); p16(0); p16(0);
            p32(c); p32(static_cast<std::uint32_t>(body.size())); p32(static_cast<std::uint32_t>(body.size()));
            p16(static_cast<std::uint16_t>(name.size())); p16(0);
            buf.insert(buf.end(), name.begin(), name.end());
            buf.insert(buf.end(), body.begin(), body.end());
        }
        const std::uint32_t cdStart = static_cast<std::uint32_t>(buf.size());
        for (std::size_t i = 0; i < files.size(); ++i) {
            const auto& [name, body] = files[i];
            p32(0x02014B50u); p16(20); p16(20); p16(0x0800); p16(0); p16(0); p16(0);
            p32(crcs[i]); p32(static_cast<std::uint32_t>(body.size())); p32(static_cast<std::uint32_t>(body.size()));
            p16(static_cast<std::uint16_t>(name.size())); p16(0); p16(0); p16(0); p16(0); p32(0);
            p32(offs[i]);
            buf.insert(buf.end(), name.begin(), name.end());
        }
        const std::uint32_t cdSize = static_cast<std::uint32_t>(buf.size()) - cdStart;
        p32(0x06054B50u); p16(0); p16(0);
        p16(static_cast<std::uint16_t>(files.size())); p16(static_cast<std::uint16_t>(files.size()));
        p32(cdSize); p32(cdStart); p16(0);
        return buf;
    };
    auto zipRes = fs.localResource(root / "bundle.zip");
    FB_REQUIRE(zipRes.writeAll(makeStoredZip({
        { "a.txt", "AAA" },
        { "sub/b.txt", "BBBB" }
    })).ok(), "Write bundle.zip");
    const auto zipPrev = loadFilePreview(zipRes, kitfs::TextEncoding::Auto);
    FB_REQUIRE(zipPrev.isArchivePreview, "ZIP flagged as archive preview");
    FB_REQUIRE(zipPrev.isTextPreview, "ZIP renders entry listing in preview box");
    FB_REQUIRE(zipPrev.category == "ZIP Archive", "ZIP category set");
    FB_REQUIRE(zipPrev.archiveEntryCount == 2, "2 entries listed");
    FB_REQUIRE(zipPrev.archiveSmartFolderHint.find("bundle/") != std::string::npos, "Smart subfolder hint shown");

    std::filesystem::remove_all(root);
}

void runAll() {
    testConfigPersistenceRoundTrip();
    testFilePreviewTextCp1251AndBinaryMetadata();
}

} // namespace

int main() {
    return fileblast::test::runTestSuite("ConfigAndPreviewTests", &runAll);
}
