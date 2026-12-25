#include "TestHarness.hpp"

#include "ui/FileBlastApp.hpp"

#include <kitfs/kitfs.hpp>
#include <kit2d/testing/Runtime.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <tuple>
#include <unordered_set>
#include <vector>

namespace {

using namespace fileblast::core;
using namespace fileblast::platform;
using namespace fileblast::ui;

class MockSmbFileBackend final : public kitfs::VfsBackend {
public:
    MockSmbFileBackend() {
        // "Заметки.txt" in CP1251: C7 E0 EC E5 F2 EA E8
        rawNoteName_ = "\xC7\xE0\xEC\xE5\xF2\xEA\xE8.txt";
        // "Привет из FileBlast!" in CP1251
        const std::string body = "\xCF\xF0\xE8\xE2\xE5\xF2 \xE8\xE7 FileBlast!\nSecond line";
        files_["/Files/" + rawNoteName_] = std::vector<std::uint8_t>(body.begin(), body.end());
        files_["/Files/Video.mkv"] = { 'M', 'K', 'V', '1', '2', '3' };
    }

    std::string name() const override { return "smb"; }
    kitfs::BackendCapabilities capabilities() const noexcept override {
        kitfs::BackendCapabilities caps;
        caps.requiresConnection = true;
        return caps;
    }
    bool buffersWritesUntilClose() const noexcept override { return false; }

    kitfs::Result<void> connect(
        const kitfs::Uri& endpoint,
        const std::optional<kitfs::Credentials>& creds
    ) override {
        if (!creds.has_value() || creds->username != "user" || creds->password != "pass") {
            return kitfs::Error::make(kitfs::ErrorCode::AuthRequired, "SMB login required");
        }
        connected_.insert(endpoint.endpointKey());
        return kitfs::Result<void>::success();
    }
    void disconnect(const std::string& key) override { connected_.erase(key); }
    bool isConnected(const std::string& key) const override { return connected_.count(key) > 0; }

    kitfs::Result<std::vector<kitfs::Entry>> list(
        const kitfs::Uri& directory,
        const std::optional<kitfs::Credentials>& creds
    ) override {
        if (!creds.has_value() || creds->username != "user" || creds->password != "pass") {
            return kitfs::Error::make(kitfs::ErrorCode::AuthRequired, "SMB login required");
        }
        std::vector<kitfs::Entry> out;
        if (directory.path() == "/" || directory.smbShare().empty()) {
            kitfs::Entry share;
            share.name = "Files";
            share.uri = directory.withoutCredentials().withPath("/Files").toString(false);
            share.type = kitfs::EntryType::Directory;
            out.push_back(std::move(share));
            return out;
        }
        if (directory.path() == "/Files") {
            for (const auto& [p, bytes] : files_) {
                kitfs::Entry e;
                e.name = p.substr(std::string("/Files/").size());
                e.uri = directory.withoutCredentials().child(e.name).toString(false);
                e.type = kitfs::EntryType::File;
                e.size = bytes.size();
                out.push_back(std::move(e));
            }
        }
        return out;
    }

    kitfs::Result<kitfs::Entry> stat(
        const kitfs::Uri& target,
        const std::optional<kitfs::Credentials>& creds
    ) override {
        if (!creds.has_value() || creds->username != "user" || creds->password != "pass") {
            return kitfs::Error::make(kitfs::ErrorCode::AuthRequired, "SMB login required");
        }
        if (target.path() == "/" || target.path() == "/Files") {
            kitfs::Entry e;
            e.name = target.smbShare().empty() ? target.host() : "Files";
            e.uri = target.withoutCredentials().toString(false);
            e.type = kitfs::EntryType::Directory;
            return e;
        }
        const std::string key = "/Files/" + target.filename();
        if (const auto it = files_.find(key); it != files_.end()) {
            kitfs::Entry e;
            e.name = target.filename();
            e.uri = target.withoutCredentials().toString(false);
            e.type = kitfs::EntryType::File;
            e.size = it->second.size();
            return e;
        }
        return kitfs::Error::make(kitfs::ErrorCode::NotFound, "Not found");
    }

    kitfs::Result<std::unique_ptr<kitfs::InputStream>> openRead(
        const kitfs::Uri& target,
        const std::optional<kitfs::Credentials>& creds
    ) override {
        if (!creds.has_value() || creds->username != "user" || creds->password != "pass") {
            return kitfs::Error::make(kitfs::ErrorCode::AuthRequired, "SMB login required");
        }
        const std::string key = "/Files/" + target.filename();
        const auto it = files_.find(key);
        if (it == files_.end()) return kitfs::Error::make(kitfs::ErrorCode::NotFound, "Not found");
        return std::unique_ptr<kitfs::InputStream>(new kitfs::MemoryInputStream(it->second));
    }

    kitfs::Result<std::unique_ptr<kitfs::OutputStream>> openWrite(
        const kitfs::Uri&, kitfs::WriteMode, const std::optional<kitfs::Credentials>&
    ) override {
        return kitfs::Error::make(kitfs::ErrorCode::UnsupportedOperation, "Read-only");
    }
    kitfs::Result<void> mkdir(const kitfs::Uri&, const std::optional<kitfs::Credentials>&) override {
        return kitfs::Result<void>::success();
    }
    kitfs::Result<void> remove(const kitfs::Uri&, bool, const std::optional<kitfs::Credentials>&) override {
        return kitfs::Result<void>::success();
    }
    kitfs::Result<void> rename(
        const kitfs::Uri&, const kitfs::Uri&, const std::optional<kitfs::Credentials>&
    ) override {
        return kitfs::Result<void>::success();
    }

private:
    std::string rawNoteName_;
    std::unordered_set<std::string> connected_;
    std::map<std::string, std::vector<std::uint8_t>> files_;
};

void testTvLayoutSmbRegisterCp1251PreviewAndSettings() {
    const auto dataDir = std::filesystem::temp_directory_path() / "fileblast_tv_integration_test";
    std::filesystem::remove_all(dataDir);

    auto mockSmb = std::make_shared<MockSmbFileBackend>();

    {
        LaunchOptions opts;
        opts.dataDirOverride = dataDir;
        opts.layoutOverride = LayoutPreference::Tv;
        opts.hidden = true;

        FileBlastApp app;
        std::string err;
        FB_REQUIRE(app.initialize(opts, &err), "Init FileBlast TV mode: " + err);
        FB_REQUIRE(!app.isPhoneLayout(), "TV mode uses KitFS TV layout (Actions Rail)");

        app.fileSystem().registerBackend("smb", mockSmb);
        app.setFilenameEncoding(kitfs::TextEncoding::Cp1251);
        app.renderSingleFrame();

        // Open Add Source modal from Page 1
        int addIdx = -1;
        for (int i = 0; i < static_cast<int>(app.browserController()->rows().size()); ++i) {
            if (app.browserController()->rows()[static_cast<std::size_t>(i)].kind ==
                kitfs::ui::BrowserRow::Kind::AddSourceAction) {
                addIdx = i;
                break;
            }
        }
        FB_REQUIRE(addIdx >= 0, "Add Source row visible on Page 1");
        app.browserController()->activateFileRow(addIdx);
        FB_REQUIRE(app.activeModal() == ActiveModal::AddSource, "Add Source modal opened");
        app.renderSingleFrame();

        // Register SMB share with user/pass -> Save Login ON -> Add & Open
        for (char c : std::string("\\\\192.168.1.50\\Files")) app.dispatchTextChar(c);
        app.dispatchCommand(UiCommand::Down); // User
        for (char c : std::string("user")) app.dispatchTextChar(c);
        app.dispatchCommand(UiCommand::Down); // Pass
        for (char c : std::string("pass")) app.dispatchTextChar(c);
        app.dispatchCommand(UiCommand::Down); // Add & Open
        app.dispatchCommand(UiCommand::Confirm);

        FB_REQUIRE(app.activeModal() == ActiveModal::None, "Add Source modal closed");
        FB_REQUIRE(
            app.browserController()->currentDirectory().toString(false) == "smb://192.168.1.50/Files",
            "Opened registered SMB share"
        );
        FB_REQUIRE(app.fileSystem().credentials().hasSavedCredentialsForUri(
            app.browserController()->currentDirectory()), "Save credentials is checked by default");

        // Verify CP1251 Cyrillic filename decoded cleanly & opens in Unicode Text Preview!
        int noteIdx = -1;
        for (int i = 0; i < static_cast<int>(app.browserController()->rows().size()); ++i) {
            if (app.browserController()->rows()[static_cast<std::size_t>(i)].label == "Заметки.txt") {
                noteIdx = i;
                break;
            }
        }
        FB_REQUIRE(noteIdx >= 0, "CP1251 Cyrillic 'Заметки.txt' visible in KitFS browser");

        // TV D-pad Right enters Actions Rail!
        app.browserController()->focusFileRow(noteIdx);
        app.dispatchCommand(UiCommand::Right);
        FB_REQUIRE(
            app.browserController()->focusPane() == kitfs::ui::FocusPane::ActionsRail,
            "TV D-pad Right entered KitFS Actions Rail"
        );
        app.dispatchCommand(UiCommand::Left);
        FB_REQUIRE(
            app.browserController()->focusPane() == kitfs::ui::FocusPane::FileList,
            "TV D-pad Left returned to File List"
        );

        // Confirm on Заметки.txt opens the file DIRECTLY (no popup dialog) via the system opener...
        std::vector<std::string> directOpens;
        app.setExternalOpenersForTest(
            [&](const std::filesystem::path& p, const std::string&, const std::string&, bool forceChooser) {
                directOpens.push_back(p.string() + (forceChooser ? "|chooser" : "|direct"));
                return true;
            },
            [&](const std::string& url, const std::string&, const std::string&, bool forceChooser) {
                directOpens.push_back(url + (forceChooser ? "|chooser" : "|direct"));
                return true;
            }
        );
        app.dispatchCommand(UiCommand::Confirm);
        FB_REQUIRE(app.activeModal() == ActiveModal::None, "Tap/Confirm on a file shows no dialog");
        FB_REQUIRE(
            directOpens.size() == 1 && directOpens[0].rfind("http://127.0.0.1:", 0) == 0 &&
                directOpens[0].find("|direct") != std::string::npos,
            "Remote text file opened directly via localhost stream (no chooser, no credentials)"
        );

        // ...while the built-in Unicode text preview stays available programmatically.
        {
            const std::string noteUri = app.browserController()->rows()[static_cast<std::size_t>(noteIdx)].uri;
            auto noteRes = app.fileSystem().resolve(noteUri);
            FB_REQUIRE(noteRes.ok(), "Resolve note resource");
            app.openFilePreview(*noteRes);
        }
        FB_REQUIRE(app.activeModal() == ActiveModal::FilePreview, "Opened File Preview modal");
        FB_REQUIRE(
            app.activePreview().has_value() && app.activePreview()->isTextPreview &&
                !app.activePreview()->textLines.empty() &&
                app.activePreview()->textLines[0] == "Привет из FileBlast!",
            "CP1251 text preview decoded cleanly"
        );
        app.renderSingleFrame();
        app.dispatchCommand(UiCommand::Back);
        FB_REQUIRE(app.activeModal() == ActiveModal::None, "Closed preview modal");

        // Open shared Settings with M and toggle Hidden Files (the first row).
        app.dispatchCommand(UiCommand::Settings);
        FB_REQUIRE(app.browserController()->focusPane() == kitfs::ui::FocusPane::SettingsRail, "Opened KitFS Settings sidebar");
        app.renderSingleFrame();
        app.dispatchCommand(UiCommand::Confirm);
        FB_REQUIRE(app.showHiddenFiles(), "Toggled hidden files ON");
        app.dispatchCommand(UiCommand::Back);

        app.shutdown();
    }

    // Restart and verify persisted CP1251 encoding, hidden files, and SMB mount!
    {
        LaunchOptions opts;
        opts.dataDirOverride = dataDir;
        opts.layoutOverride = LayoutPreference::Tv;
        opts.hidden = true;

        FileBlastApp restarted;
        std::string err;
        FB_REQUIRE(restarted.initialize(opts, &err), "Restart FileBlast: " + err);
        FB_REQUIRE(restarted.filenameEncoding() == kitfs::TextEncoding::Cp1251, "CP1251 persisted");
        FB_REQUIRE(restarted.showHiddenFiles(), "Hidden files preference persisted");
        FB_REQUIRE(restarted.config().customMounts().size() == 1, "SMB mount persisted");
        restarted.shutdown();
    }

    std::filesystem::remove_all(dataDir);
}

void testDesktopMouseActions() {
    struct TempDir {
        std::filesystem::path root = std::filesystem::temp_directory_path() /
            ("fileblast_mouse_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        ~TempDir() {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
            if (ec) kit2d::logWarning(ec.message().c_str());
        }
    } tmp;
    const auto files = tmp.root / "files";
    std::filesystem::create_directories(files / "folder");
    kitfs::FileSystem seed;
    FB_REQUIRE(seed.localResource(files / "note.txt").writeText("hello").ok(), "Write note.txt");

    LaunchOptions opts;
    opts.dataDirOverride = tmp.root / "data";
    opts.initialPathOrUri = files.string();
    opts.layoutOverride = LayoutPreference::Phone;
    opts.hidden = true;
    opts.headlessFrames = 1;
    FileBlastApp app;
    std::string err;
    FB_REQUIRE(app.initialize(opts, &err), "Init desktop mouse test: " + err);
    auto& ctrl = *app.browserController();
    std::vector<std::string> opens;
    app.setExternalOpenersForTest(
        [&](const std::filesystem::path& path, const std::string&, const std::string&, bool chooser) {
            opens.push_back(path.filename().string() + (chooser ? "|chooser" : "|direct"));
            return true;
        }, {});

    app.renderSingleFrame();
    app.dispatchTouch(TouchEventPhase::Down, 100.0f, 272.0f, /*fromMouse=*/true);
    app.tickFrame(0.75f);
    FB_REQUIRE(!ctrl.contextMenu() && opens.empty(), "Holding the mouse did not trigger touch actions");
    app.dispatchTouch(TouchEventPhase::Up, 100.0f, 272.0f, /*fromMouse=*/true);
    FB_REQUIRE(opens.size() == 1 && opens.back() == "note.txt|direct", "Left click opened the file once");

    app.setLayoutPreference(LayoutPreference::Tv);
    app.renderSingleFrame();
    app.dispatchPointer({ 100.0f, 208.0f, false, true });
    FB_REQUIRE(ctrl.hasContextPopup() && ctrl.contextMenu()->title == "folder",
               "Right-click targeted the folder instead of entering it or focusing the rail");
    app.renderSingleFrame();
    app.dispatchPointer({ 700.0f, 256.0f, true });
    FB_REQUIRE(!ctrl.contextMenu() && opens.size() == 1, "Outside click dismissed without opening the file underneath");

    app.dispatchPointer({ 100.0f, 256.0f, false, true });
    FB_REQUIRE(ctrl.contextMenu() && ctrl.contextMenu()->title == "note.txt", "Right-click targeted the file");
    app.dispatchPointer({ 120.0f, 310.0f, true });
    FB_REQUIRE(!ctrl.contextMenu() && ctrl.clipboard().items.size() == 1 &&
                   ctrl.clipboard().items.front().filename() == "note.txt",
               "Clicking Copy in the popup copied the right-clicked file");

    ctrl.activateAction(kitfs::ui::ActionKind::DeletePermanently);
    FB_REQUIRE(ctrl.deleteConfirmation(), "Permanent deletion requires a confirmation");
    app.dispatchCommand(UiCommand::Settings);
    FB_REQUIRE(app.activeModal() == ActiveModal::None, "Settings cannot cover the deletion confirmation");
    app.renderSingleFrame();
    if (const auto* capture = std::getenv("FILEBLAST_CAPTURE_DELETE_DIALOG")) {
        kit2d::Graphics graphics;
        const auto size = graphics.getPhysicalOutputSize();
        kit2d::testing::resizeWindow(1280, 720);
        app.renderSingleFrame();
        kit2d::testing::saveFrame(capture);
        kit2d::testing::resizeWindow(size.x, size.y);
    }
    app.dispatchCommand(UiCommand::Confirm);
    FB_REQUIRE(!ctrl.deleteConfirmation() && std::filesystem::exists(files / "note.txt"),
               "The host forwards Confirm to the default Cancel choice without deleting the file");

    app.setLayoutPreference(LayoutPreference::Phone);
    app.renderSingleFrame();
    kit2d::testing::click(kit2d::MouseButton::Secondary, 100.0f, 272.0f);
    kit2d::testing::click(kit2d::MouseButton::Primary, 120.0f, 292.0f);
    FB_REQUIRE(app.run() == 0, "Process desktop mouse clicks in a narrow window");
    FB_REQUIRE(opens.size() == 2 && opens.back() == "note.txt|chooser", "Right-click then Open With used the chooser");
}

void testPhoneLayoutTapNavigateDragScrollAndLongPressActions() {
    const auto root = std::filesystem::temp_directory_path() / "fileblast_phone_integration_test";
    std::filesystem::remove_all(root);
    const auto dataDir = root / "data";
    const auto filesDir = root / "files";
    const auto destDir = filesDir / "copied";
    std::filesystem::create_directories(destDir);

    {
        kitfs::FileSystem seedFs;
        FB_REQUIRE(seedFs.localResource(filesDir / "readme.txt").writeText("Hello from Phone!").ok(), "Write readme.txt");
        FB_REQUIRE(seedFs.localResource(filesDir / ".secret").writeText("hidden").ok(), "Write .secret");
        for (int i = 0; i < 16; ++i) {
            FB_REQUIRE(
                seedFs.localResource(filesDir / ("item_" + std::to_string(i + 10) + ".txt")).writeText("X").ok(),
                "Write scroll item"
            );
        }
    }

    LaunchOptions opts;
    opts.dataDirOverride = dataDir;
    opts.layoutOverride = LayoutPreference::Phone;
    opts.initialPathOrUri = filesDir.string();
    opts.hidden = true;

    FileBlastApp app;
    std::string err;
    FB_REQUIRE(app.initialize(opts, &err), "Init FileBlast Phone mode: " + err);
    FB_REQUIRE(app.isPhoneLayout(), "Phone mode uses KitFS Phone layout");
    app.renderSingleFrame();

    // Hidden file ".secret" must be hidden by default
    for (const auto& r : app.browserController()->rows()) {
        FB_REQUIRE(r.label != ".secret", "Hidden files hidden by default in FileBlast");
    }

    // Phone layout (480x860): pad=12, headerH=84 -> listInnerY=132, rowH=56
    auto rowCenterY = [](int visibleSlot) -> float {
        return 132.0f + (static_cast<float>(visibleSlot) + 0.5f) * 56.0f;
    };

    // Rows in filesDir: [0]="..", [1]="copied", [2]="item_10.txt", ...
    int readmeSlot = -1;
    for (int i = 0; i < static_cast<int>(app.browserController()->rows().size()); ++i) {
        if (app.browserController()->rows()[static_cast<std::size_t>(i)].label == "readme.txt") {
            readmeSlot = i;
            break;
        }
    }
    FB_REQUIRE(app.browserController()->rows()[1].label == "copied", "Folder 'copied' at slot 1");

    // 1. Tap folder "copied" -> navigates inside, then tap "< BACK" header button -> goes back up!
    app.dispatchTouch(TouchEventPhase::Down, 200.0f, rowCenterY(1));
    app.tickFrame(0.05f);
    app.dispatchTouch(TouchEventPhase::Up, 200.0f, rowCenterY(1));
    FB_REQUIRE(app.browserController()->currentDirectory().filename() == "copied", "Tap opened 'copied' folder");
    app.renderSingleFrame();

    app.dispatchTouch(TouchEventPhase::Down, 50.0f, 25.0f);
    app.dispatchTouch(TouchEventPhase::Up, 50.0f, 25.0f);
    FB_REQUIRE(app.browserController()->currentDirectory().filename() == "files", "Tap '< BACK' returned to files");
    app.renderSingleFrame();

    // 2. Tap item_10.txt (slot 2) -> opens the file DIRECTLY (no dialog)!
    std::vector<std::string> phoneDirectOpens;
    app.setExternalOpenersForTest(
        [&](const std::filesystem::path& p, const std::string&, const std::string&, bool forceChooser) {
            phoneDirectOpens.push_back(p.filename().string() + (forceChooser ? "|chooser" : "|direct"));
            return true;
        },
        [&](const std::string&, const std::string&, const std::string&, bool) { return true; }
    );
    app.dispatchTouch(TouchEventPhase::Down, 200.0f, rowCenterY(2));
    app.tickFrame(0.04f);
    app.dispatchTouch(TouchEventPhase::Up, 200.0f, rowCenterY(2));
    FB_REQUIRE(app.activeModal() == ActiveModal::None, "Tap file shows no dialog on phone");
    FB_REQUIRE(
        phoneDirectOpens.size() == 1 && phoneDirectOpens[0] == "item_10.txt|direct",
        "Tap opened item_10.txt directly"
    );
    app.renderSingleFrame();

    // 3. Vertical drag scrolls list smoothly without opening Actions menu or file!
    FB_REQUIRE(app.browserController()->scrollOffset() == 0, "Starts at scroll 0");
    app.dispatchTouch(TouchEventPhase::Down, 200.0f, 520.0f);
    app.dispatchTouch(TouchEventPhase::Move, 200.0f, 440.0f);
    app.dispatchTouch(TouchEventPhase::Move, 200.0f, 360.0f);
    app.tickFrame(0.60f); // Hold after drag must NOT open ContextMenu
    FB_REQUIRE(app.browserController()->focusPane() == kitfs::ui::FocusPane::FileList, "Drag cancelled long-press");
    app.dispatchTouch(TouchEventPhase::Up, 200.0f, 360.0f);
    FB_REQUIRE(app.activeModal() == ActiveModal::None, "Drag release did not trigger tap");
    FB_REQUIRE(app.browserController()->scrollOffset() >= 2, "Vertical finger drag scrolled list");

    // Reset scroll back to top
    app.browserController()->scrollByRows(-app.browserController()->scrollOffset());
    app.renderSingleFrame();

    app.dispatchTouch(TouchEventPhase::Down, 200.0f, 520.0f);
    app.tickFrame(0.016f);
    app.dispatchTouch(TouchEventPhase::Move, 200.0f, 480.0f);
    app.dispatchTouch(TouchEventPhase::Up, 200.0f, 480.0f);
    const int releasedOffset = app.browserController()->scrollOffset();
    app.tickFrame(0.1f);
    FB_REQUIRE(app.browserController()->scrollOffset() > releasedOffset, "Phone flick coasts in the embedded browser");
    app.dispatchTouch(TouchEventPhase::Down, 200.0f, 400.0f);
    const int stoppedOffset = app.browserController()->scrollOffset();
    app.dispatchTouch(TouchEventPhase::Up, 200.0f, 400.0f);
    app.tickFrame(0.1f);
    FB_REQUIRE(app.browserController()->scrollOffset() == stoppedOffset, "Touch stops embedded browser momentum");
    FB_REQUIRE(phoneDirectOpens.size() == 1, "Stopping momentum did not open a file");
    app.browserController()->scrollByRows(-app.browserController()->scrollOffset());
    app.renderSingleFrame();

    // 4. Hold finger (~0.50s) over item_10.txt (slot 2) -> opens Context Actions sheet -> Copy -> Paste in 'copied'!
    app.dispatchTouch(TouchEventPhase::Down, 200.0f, rowCenterY(2));
    app.tickFrame(0.50f);
    FB_REQUIRE(
        app.browserController()->focusPane() == kitfs::ui::FocusPane::ContextMenu &&
            !app.browserController()->hasContextPopup(),
        "Holding finger opened KitFS Context Actions bottom sheet"
    );
    app.renderSingleFrame();
    app.dispatchTouch(TouchEventPhase::Up, 200.0f, rowCenterY(2));
    FB_REQUIRE(
        app.browserController()->focusPane() == kitfs::ui::FocusPane::ContextMenu &&
            app.activeModal() == ActiveModal::None,
        "Lifting finger after long-press kept menu open without opening file"
    );

    // Activate Copy from the Context Actions sheet
    int copyIdx = -1;
    const auto& items = app.browserController()->contextMenu()->items;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        if (items[static_cast<std::size_t>(i)].action == kitfs::ui::ActionKind::Copy) {
            copyIdx = i;
            break;
        }
    }
    FB_REQUIRE(copyIdx >= 0, "Copy action listed in Phone Context Actions sheet");
    app.browserController()->activateContextMenuItem(copyIdx);
    FB_REQUIRE(app.browserController()->clipboard().items.size() == 1, "Copied item to clipboard");

    // Tap into "copied" folder (slot 1) -> tap bottom "PASTE HERE (1)" bar!
    app.renderSingleFrame();
    app.dispatchTouch(TouchEventPhase::Down, 200.0f, rowCenterY(1));
    app.dispatchTouch(TouchEventPhase::Up, 200.0f, rowCenterY(1));
    FB_REQUIRE(app.browserController()->currentDirectory().filename() == "copied", "Entered 'copied'");
    app.renderSingleFrame();

    // Bottom bar on 480x860 sits at y=758..816; left half = PASTE HERE (1)
    app.dispatchTouch(TouchEventPhase::Down, 120.0f, 787.0f);
    app.dispatchTouch(TouchEventPhase::Up, 120.0f, 787.0f);
    FB_REQUIRE(std::filesystem::exists(destDir / "item_10.txt"), "Pasted file into 'copied' via Phone Paste bar");

    // 5. Tap the top-right KitFS settings icon.
    app.dispatchTouch(TouchEventPhase::Down, 435.0f, 25.0f);
    app.dispatchTouch(TouchEventPhase::Up, 435.0f, 25.0f);
    FB_REQUIRE(app.activeModal() == ActiveModal::None && app.browserController()->focusPane() == kitfs::ui::FocusPane::SettingsRail, "Phone icon opens the shared KitFS Settings panel");
    app.renderSingleFrame();
    app.dispatchCommand(UiCommand::Back);

    // 6. Create a ZIP archive in 'copied' and verify Archive Preview + EXTRACT AUTO button!
    {
        auto crc32Fn = [](const std::uint8_t* data, std::size_t len) {
            std::uint32_t crc = 0xFFFFFFFFu;
            for (std::size_t i = 0; i < len; ++i) {
                crc ^= data[i];
                for (int b = 0; b < 8; ++b) crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
            }
            return ~crc;
        };
        std::vector<std::uint8_t> z;
        auto p16 = [&](std::uint16_t v) { z.push_back(v & 0xFFu); z.push_back((v >> 8) & 0xFFu); };
        auto p32 = [&](std::uint32_t v) {
            z.push_back(v & 0xFFu); z.push_back((v >> 8) & 0xFFu);
            z.push_back((v >> 16) & 0xFFu); z.push_back((v >> 24) & 0xFFu);
        };
        const std::vector<std::pair<std::string, std::string>> entries {
            { "first.txt", "FIRST" }, { "second.txt", "SECOND" }
        };
        std::vector<std::uint32_t> offs, crcs;
        for (const auto& [name, body] : entries) {
            offs.push_back(static_cast<std::uint32_t>(z.size()));
            const std::uint32_t c = crc32Fn(reinterpret_cast<const std::uint8_t*>(body.data()), body.size());
            crcs.push_back(c);
            p32(0x04034B50u); p16(20); p16(0x0800); p16(0); p16(0); p16(0);
            p32(c); p32(static_cast<std::uint32_t>(body.size())); p32(static_cast<std::uint32_t>(body.size()));
            p16(static_cast<std::uint16_t>(name.size())); p16(0);
            z.insert(z.end(), name.begin(), name.end());
            z.insert(z.end(), body.begin(), body.end());
        }
        const std::uint32_t cdStart = static_cast<std::uint32_t>(z.size());
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const auto& [name, body] = entries[i];
            p32(0x02014B50u); p16(20); p16(20); p16(0x0800); p16(0); p16(0); p16(0);
            p32(crcs[i]); p32(static_cast<std::uint32_t>(body.size())); p32(static_cast<std::uint32_t>(body.size()));
            p16(static_cast<std::uint16_t>(name.size())); p16(0); p16(0); p16(0); p16(0); p32(0);
            p32(offs[i]);
            z.insert(z.end(), name.begin(), name.end());
        }
        const std::uint32_t cdSize = static_cast<std::uint32_t>(z.size()) - cdStart;
        p32(0x06054B50u); p16(0); p16(0);
        p16(static_cast<std::uint16_t>(entries.size())); p16(static_cast<std::uint16_t>(entries.size()));
        p32(cdSize); p32(cdStart); p16(0);

        FB_REQUIRE(app.fileSystem().localResource(destDir / "photos.zip").writeAll(z).ok(), "Write photos.zip");
    }
    FB_REQUIRE(app.browserController()->refresh(), "Refresh copied folder");
    int zipRow = -1;
    for (int i = 0; i < static_cast<int>(app.browserController()->rows().size()); ++i) {
        if (app.browserController()->rows()[static_cast<std::size_t>(i)].label == "photos.zip") {
            zipRow = i;
            break;
        }
    }
    FB_REQUIRE(zipRow >= 0, "photos.zip visible in FileBlast");
    app.browserController()->activateFileRow(zipRow);
    FB_REQUIRE(app.activeModal() == ActiveModal::None, "Tapping photos.zip opens directly (no dialog)");
    FB_REQUIRE(
        phoneDirectOpens.size() == 2 && phoneDirectOpens[1] == "photos.zip|direct",
        "photos.zip handed to system opener on tap"
    );
    {
        auto zipRes = app.fileSystem().resolve((destDir / "photos.zip").string());
        FB_REQUIRE(zipRes.ok(), "Resolve photos.zip");
        app.openFilePreview(*zipRes);
    }
    FB_REQUIRE(app.activeModal() == ActiveModal::FilePreview, "Archive Preview available programmatically");
    FB_REQUIRE(
        app.activePreview().has_value() && app.activePreview()->isArchivePreview &&
            app.activePreview()->archiveEntryCount == 2,
        "Archive Preview inspected 2 ZIP entries"
    );
    app.renderSingleFrame();
    // Default button is 2 (CLOSE); Left moves to 1 (EXTRACT AUTO); Confirm extracts into photos/!
    app.dispatchCommand(UiCommand::Left);
    app.dispatchCommand(UiCommand::Confirm);
    FB_REQUIRE(app.activeModal() == ActiveModal::None, "Archive Preview closed after starting extract");
    FB_REQUIRE(
        std::filesystem::exists(destDir / "photos" / "first.txt") &&
            std::filesystem::exists(destDir / "photos" / "second.txt"),
        "EXTRACT AUTO created photos/ subfolder and extracted both files"
    );

    (void)readmeSlot;
    app.shutdown();
    std::filesystem::remove_all(root);
}

void testMovieBlastDefaultVideoHandoffAndOpenWithChooser() {
    const auto root = std::filesystem::temp_directory_path() / "fileblast_movieblast_handoff_test";
    std::filesystem::remove_all(root);
    const auto dataDir = root / "data";
    const auto localDir = root / "local";
    std::filesystem::create_directories(localDir);

    {
        kitfs::FileSystem seed;
        FB_REQUIRE(seed.localResource(localDir / "clip.mp4").writeText("MP4DATA").ok(), "Write clip.mp4");
        FB_REQUIRE(seed.localResource(localDir / "doc.pdf").writeText("PDFDATA").ok(), "Write doc.pdf");
    }

    auto mockSmb = std::make_shared<MockSmbFileBackend>();

    LaunchOptions opts;
    opts.dataDirOverride = dataDir;
    opts.layoutOverride = LayoutPreference::Tv;
    opts.hidden = true;

    FileBlastApp app;
    std::string err;
    FB_REQUIRE(app.initialize(opts, &err), "Init FileBlast: " + err);
    app.fileSystem().registerBackend("smb", mockSmb);
    app.setFilenameEncoding(kitfs::TextEncoding::Cp1251);

    // Seed saved SMB credentials and open smb://192.168.1.50/Files
    const auto smbUri = kitfs::Uri::parse("smb://192.168.1.50/Files");
    FB_REQUIRE(smbUri.ok(), "Parse SMB URI");
    kitfs::Credentials creds;
    creds.username = "user";
    creds.password = "pass";
    creds.domain = "WORKGROUP";
    creds.anonymous = false;
    app.fileSystem().credentials().setForUri(*smbUri, creds, /*persist=*/true);
    FB_REQUIRE(app.browserController()->openPath("smb://192.168.1.50/Files"), "Open SMB share");

    // Capture MovieBlast handoff and Open With chooser invocations
    std::vector<MovieBlastLaunchRequest> mbLaunches;
    bool mbInstalled = true;
    app.setMovieBlastLauncherForTest([&](const MovieBlastLaunchRequest& req) -> bool {
        mbLaunches.push_back(req);
        return mbInstalled;
    });

    std::vector<std::tuple<std::filesystem::path, std::string, std::string>> localChooserCalls;
    std::vector<std::tuple<std::string, std::string, std::string>> streamChooserCalls;
    std::vector<bool> streamForceChooser;
    app.setExternalOpenersForTest(
        [&](const std::filesystem::path& p, const std::string& mime, const std::string& title, bool) -> bool {
            localChooserCalls.emplace_back(p, mime, title);
            return true;
        },
        [&](const std::string& url, const std::string& mime, const std::string& title, bool force) -> bool {
            streamChooserCalls.emplace_back(url, mime, title);
            streamForceChooser.push_back(force);
            return true;
        }
    );

    int videoIdx = -1;
    for (int i = 0; i < static_cast<int>(app.browserController()->rows().size()); ++i) {
        if (app.browserController()->rows()[static_cast<std::size_t>(i)].label == "Video.mkv") {
            videoIdx = i;
            break;
        }
    }
    FB_REQUIRE(videoIdx >= 0, "Video.mkv visible on SMB share");

    // 1. Default open on SMB Video.mkv launches MovieBlast with transferred credentials + HTTP fallback!
    app.browserController()->activateFileRow(videoIdx);
    FB_REQUIRE(app.activeModal() == ActiveModal::None, "Video opened directly in MovieBlast (no preview modal)");
    FB_REQUIRE(mbLaunches.size() == 1, "MovieBlast launcher called once");
    FB_REQUIRE(mbLaunches[0].mediaUri == "smb://192.168.1.50/Files/Video.mkv", "Canonical SMB URI transferred");
    FB_REQUIRE(mbLaunches[0].hasCredentials, "Remote credentials flag set");
    FB_REQUIRE(mbLaunches[0].credUsername == "user" && mbLaunches[0].credPassword == "pass", "Credentials transferred");
    FB_REQUIRE(mbLaunches[0].credDomain == "WORKGROUP", "SMB domain transferred");
    FB_REQUIRE(mbLaunches[0].saveCredentials, "Save-credentials preference transferred");
    FB_REQUIRE(mbLaunches[0].filenameEncoding == "cp1251", "Filename encoding transferred");
    FB_REQUIRE(
        mbLaunches[0].fallbackStreamUrl.rfind("http://127.0.0.1:", 0) == 0,
        "Fallback localhost HTTP stream URL provided"
    );

    // 2. TV Actions Rail "Open With" on SMB Video.mkv opens system stream chooser (NEVER sends credentials!)
    app.browserController()->focusFileRow(videoIdx);
    app.dispatchCommand(UiCommand::Right);
    FB_REQUIRE(
        app.browserController()->focusPane() == kitfs::ui::FocusPane::ActionsRail &&
            app.browserController()->focusedAction() == kitfs::ui::ActionKind::OpenWith,
        "TV Actions Rail focused on Open With for file row"
    );
    app.dispatchCommand(UiCommand::Confirm);
    FB_REQUIRE(streamChooserCalls.size() == 1, "Open With triggered remote stream chooser");
    FB_REQUIRE(streamForceChooser.back(), "Open With forces the app chooser");
    FB_REQUIRE(
        std::get<0>(streamChooserCalls[0]).rfind("http://127.0.0.1:", 0) == 0,
        "Open With uses localhost HTTP stream URL"
    );
    FB_REQUIRE(
        std::get<0>(streamChooserCalls[0]).find("pass") == std::string::npos,
        "Open With URL never leaks SMB password"
    );
    FB_REQUIRE(std::get<1>(streamChooserCalls[0]) == "video/x-matroska", "MIME type detected for MKV");

    // 3. When MovieBlast is NOT installed, tapping Video.mkv falls back to opening it directly in the default app
    mbInstalled = false;
    app.browserController()->activateFileRow(videoIdx);
    FB_REQUIRE(app.activeModal() == ActiveModal::None, "No dialog when MovieBlast is missing");
    FB_REQUIRE(
        streamChooserCalls.size() == 2 && !streamForceChooser.back(),
        "Fell back to direct system open (no chooser) when MovieBlast missing"
    );

    // 4. Phone Long-Press ContextMenu "Open With..." on local file triggers local chooser!
    mbInstalled = true;
    app.setLayoutPreference(LayoutPreference::Phone);
    FB_REQUIRE(app.browserController()->openPath(localDir.string()), "Open local dir");
    int pdfIdx = -1;
    int mp4Idx = -1;
    for (int i = 0; i < static_cast<int>(app.browserController()->rows().size()); ++i) {
        if (app.browserController()->rows()[static_cast<std::size_t>(i)].label == "doc.pdf") pdfIdx = i;
        if (app.browserController()->rows()[static_cast<std::size_t>(i)].label == "clip.mp4") mp4Idx = i;
    }
    FB_REQUIRE(pdfIdx >= 0 && mp4Idx >= 0, "Local files visible");

    // Tapping local clip.mp4 launches MovieBlast directly with local file path
    mbLaunches.clear();
    app.browserController()->activateFileRow(mp4Idx);
    FB_REQUIRE(mbLaunches.size() == 1 && !mbLaunches[0].hasCredentials, "Local video launches MovieBlast without remote creds");
    FB_REQUIRE(mbLaunches[0].mediaUri == (localDir / "clip.mp4").string(), "Local video path passed to MovieBlast");

    // Long-press doc.pdf -> "Open With..." -> invokes local external chooser!
    FB_REQUIRE(app.browserController()->openContextMenuForRow(pdfIdx), "Opened Phone ContextMenu for doc.pdf");
    FB_REQUIRE(
        app.browserController()->contextMenu().has_value() &&
            !app.browserController()->contextMenu()->items.empty() &&
            app.browserController()->contextMenu()->items[0].action == kitfs::ui::ActionKind::OpenWith,
        "Open With listed first in Phone ContextMenu"
    );
    app.browserController()->activateContextMenuItem(0);
    FB_REQUIRE(localChooserCalls.size() == 1, "Phone Open With invoked local chooser");
    FB_REQUIRE(std::get<0>(localChooserCalls[0]) == (localDir / "doc.pdf"), "Correct local file passed");
    FB_REQUIRE(std::get<1>(localChooserCalls[0]) == "application/pdf", "Correct MIME type passed");

    app.shutdown();
    std::filesystem::remove_all(root);
}

void testAddSourceAdvancedOptionsAndSaveCheckbox() {
    const auto dataDir = std::filesystem::temp_directory_path() / "fileblast_advanced_source_test";
    std::filesystem::remove_all(dataDir);
    {
        LaunchOptions opts;
        opts.dataDirOverride = dataDir;
        opts.layoutOverride = LayoutPreference::Tv;
        opts.hidden = true;
        FileBlastApp app;
        std::string err;
        FB_REQUIRE(app.initialize(opts, &err), "Initialize source form test: " + err);
        app.fileSystem().registerBackend("smb", std::make_shared<MockSmbFileBackend>());
        app.openAddSourceModal();
        for (char c : std::string("nas.local/Files")) app.dispatchTextChar(c);
        app.dispatchCommand(UiCommand::Down);
        for (char c : std::string("user")) app.dispatchTextChar(c);
        app.dispatchCommand(UiCommand::Down);
        for (char c : std::string("pass")) app.dispatchTextChar(c);
        app.renderSingleFrame();

        app.dispatchPointer({640, 520, true, false});
        app.renderSingleFrame();
        app.dispatchCommand(UiCommand::Down); // Label
        for (char c : std::string("Living Room")) app.dispatchTextChar(c);
        app.dispatchCommand(UiCommand::Down); // Domain
        for (char c : std::string("WORKGROUP")) app.dispatchTextChar(c);
        app.dispatchCommand(UiCommand::Down); // Filename encoding
        app.dispatchCommand(UiCommand::Right);
        const auto expectedEncoding = kitfs::supportedTextEncodings().front().encoding;
        app.dispatchCommand(UiCommand::Up); // Domain
        app.dispatchCommand(UiCommand::Up); // Label
        app.dispatchCommand(UiCommand::Up); // Advanced
        app.dispatchCommand(UiCommand::Confirm); // Collapse without discarding changes
        app.renderSingleFrame();
        app.dispatchPointer({640, 475, true, false}); // Uncheck Save credentials below buttons
        app.dispatchCommand(UiCommand::Up); // Cancel
        app.dispatchCommand(UiCommand::Up); // Add & Open
        app.dispatchCommand(UiCommand::Confirm);
        FB_REQUIRE(app.activeModal() == ActiveModal::None, "Submit remains above the optional controls");
        const auto uri = kitfs::Uri::parse("smb://nas.local/Files").value();
        const auto mount = app.fileSystem().findMountForUri(uri);
        FB_REQUIRE(mount && mount->label == "Living Room", "Collapsed label is submitted");
        FB_REQUIRE(mount->filenameEncoding == expectedEncoding, "Collapsed encoding is submitted");
        const auto creds = app.fileSystem().credentials().findForUri(uri);
        FB_REQUIRE(creds && creds->domain == "WORKGROUP", "Collapsed domain is submitted");
        FB_REQUIRE(!app.fileSystem().credentials().hasSavedCredentialsForUri(uri),
                   "Unchecked credentials remain session-only");
        app.shutdown();
    }
    {
        LaunchOptions opts;
        opts.dataDirOverride = dataDir;
        opts.hidden = true;
        FileBlastApp app;
        std::string err;
        FB_REQUIRE(app.initialize(opts, &err), "Reload source form test: " + err);
        const auto uri = kitfs::Uri::parse("smb://nas.local/Files").value();
        FB_REQUIRE(!app.fileSystem().credentials().findForUri(uri),
                   "Unchecked credentials are not reloaded from disk");
        const auto mount = app.fileSystem().findMountForUri(uri);
        FB_REQUIRE(mount && mount->label == "Living Room", "Advanced mount settings persist");
        app.shutdown();
    }
    std::filesystem::remove_all(dataDir);
}

void runAll() {
    testTvLayoutSmbRegisterCp1251PreviewAndSettings();
    testDesktopMouseActions();
    testPhoneLayoutTapNavigateDragScrollAndLongPressActions();
    testMovieBlastDefaultVideoHandoffAndOpenWithChooser();
    testAddSourceAdvancedOptionsAndSaveCheckbox();
}

} // namespace

int main() {
    return fileblast::test::runTestSuite("AppIntegrationTests", &runAll);
}
