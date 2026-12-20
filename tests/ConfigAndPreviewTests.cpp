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
