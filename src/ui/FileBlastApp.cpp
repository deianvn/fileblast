#include "ui/FileBlastApp.hpp"
#include "ui/BitmapFont.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>

namespace fileblast::ui {
namespace {

constexpr int kTvWidth = 1280;
constexpr int kTvHeight = 720;
constexpr int kPhoneWidth = 480;
constexpr int kPhoneHeight = 860;

struct SourceProtoSpec {
    const char* scheme;
    const char* displayName;
    const char* placeholder;
    bool isRemote;
    bool isSmb;
};

constexpr std::array<SourceProtoSpec, 7> kSourceProtos { {
    { "smb", "SMB", "192.168.1.50/Files OR 192.168.1.50", true, true },
    { "smbs", "SMBS", "192.168.1.50/Files OR 192.168.1.50", true, true },
    { "webdavs", "WEBDAVS", "cloud.example.com/dav", true, false },
    { "webdav", "WEBDAV", "nas.local/webdav", true, false },
    { "ftp", "FTP", "nas.local/files", true, false },
    { "ftps", "FTPS", "nas.local/files", true, false },
    { "file", "LOCAL", "/Volumes/Drive", false, false },
} };

std::string trimCopy(std::string_view text) {
    std::size_t a = 0;
    while (a < text.size() && std::isspace(static_cast<unsigned char>(text[a]))) ++a;
    std::size_t b = text.size();
    while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1]))) --b;
    return std::string(text.substr(a, b - a));
}

std::string sanitizeId(std::string_view label) {
    std::string out = "src_";
    for (unsigned char ch : label) {
        if (std::isalnum(ch)) out.push_back(static_cast<char>(std::tolower(ch)));
        else if (ch == ' ' || ch == '-' || ch == '_') out.push_back('_');
    }
    if (out.size() <= 4) out += std::to_string(static_cast<long long>(std::time(nullptr)));
    return out;
}

bool pointInRect(float px, float py, const kit2d::Rect& r) noexcept {
    return px >= static_cast<float>(r.x) && px < static_cast<float>(r.x + r.width) &&
        py >= static_cast<float>(r.y) && py < static_cast<float>(r.y + r.height);
}

void drawPanel(kit2d::Graphics& g, const kit2d::Rect& r, bool focused, bool accentFill = false) {
    if (accentFill) {
        g.setColor(37, 99, 235, 240);
    } else if (focused) {
        g.setColor(30, 52, 84, 248);
    } else {
        g.setColor(16, 24, 40, 242);
    }
    g.fillRect(r);

    if (focused) {
        g.setColor(56, 189, 248, 255);
        g.drawRect(r);
        g.drawRect({ r.x + 1, r.y + 1, r.width - 2, r.height - 2 });
    } else {
        g.setColor(44, 62, 92, 255);
        g.drawRect(r);
    }
}

kitfs::ui::Theme makeFileBlastTheme() {
    kitfs::ui::Theme t;
    t.background = { 10, 15, 26, 255 };
    t.headerBg = { 15, 23, 40, 255 };
    t.panelBg = { 14, 21, 36, 255 };
    t.panelBorder = { 42, 62, 92, 255 };
    t.panelBorderFocused = { 56, 189, 248, 255 };

    t.rowIdle = { 17, 26, 44, 255 };
    t.rowAlt = { 20, 30, 50, 255 };
    t.rowFocused = { 26, 56, 94, 255 };
    t.rowSelected = { 22, 74, 70, 255 };
    t.rowSelectedFocused = { 28, 102, 96, 255 };

    t.actionIdle = { 20, 32, 54, 255 };
    t.actionFocused = { 37, 99, 235, 255 };
    t.actionActive = { 24, 98, 86, 255 };
    t.actionDisabled = { 14, 20, 34, 255 };

    t.accent = { 56, 189, 248, 255 };
    t.accentWarm = { 251, 191, 36, 255 };
    t.success = { 74, 222, 128, 255 };
    t.danger = { 248, 113, 113, 255 };
    t.textPrimary = { 241, 245, 249, 255 };
    t.textSecondary = { 176, 196, 222, 255 };
    t.textMuted = { 114, 136, 166, 255 };
    t.modalBg = { 16, 25, 42, 255 };
    t.inputBg = { 10, 16, 28, 255 };
    return t;
}

std::filesystem::path resolveDefaultDataDir() {
    std::unique_ptr<char, decltype(&SDL_free)> raw {
        SDL_GetPrefPath("fileblast", "fileblast"),
        SDL_free
    };
    if (raw && raw.get()[0] != '\0') {
        return std::filesystem::path { raw.get() };
    }
    return std::filesystem::current_path() / "fileblast-data";
}

kitfs::ui::TouchPhase toKitfsTouchPhase(platform::TouchEventPhase p) noexcept {
    switch (p) {
    case platform::TouchEventPhase::Down: return kitfs::ui::TouchPhase::Down;
    case platform::TouchEventPhase::Move: return kitfs::ui::TouchPhase::Move;
    case platform::TouchEventPhase::Up: return kitfs::ui::TouchPhase::Up;
    case platform::TouchEventPhase::Cancel: return kitfs::ui::TouchPhase::Cancel;
    }
    return kitfs::ui::TouchPhase::Cancel;
}

} // namespace

FileBlastApp::FileBlastApp() = default;

FileBlastApp::~FileBlastApp() {
    shutdown();
}

kitfs::ui::BrowserController* FileBlastApp::browserController() noexcept {
    return browserView_ ? &browserView_->controller() : nullptr;
}

bool FileBlastApp::isPhoneLayout() const noexcept {
    return browserView_ ? browserView_->isPhoneLayout() : false;
}

bool FileBlastApp::initialize(const LaunchOptions& options, std::string* errorOut) {
    options_ = options;
    detectedFormFactor_ = platform::detectPlatformFormFactor();

    const auto dataDir = options.dataDirOverride.empty()
        ? resolveDefaultDataDir()
        : options.dataDirOverride;
#if defined(__ANDROID__)
    {
        std::error_code ec;
        const auto tmpDir = dataDir / "tmp";
        std::filesystem::create_directories(tmpDir, ec);
        if (!ec) {
            setenv("TMPDIR", tmpDir.c_str(), 1);
        }
    }
#endif
    config_ = std::make_unique<core::FileBlastConfig>(dataDir);
    config_->load();

    layoutPref_ = options.layoutOverride.value_or(config_->layoutPreference());
    showHiddenFiles_ = options.showHiddenOverride.value_or(config_->showHiddenFiles());
    selectedFsEncoding_ = kitfs::textEncodingFromKey(
        options.initialFilenameEncoding.empty()
            ? config_->defaultFilenameEncoding()
            : options.initialFilenameEncoding
    );

    const bool startAsPhone = (layoutPref_ == core::LayoutPreference::Phone) ||
        (layoutPref_ == core::LayoutPreference::Auto &&
         detectedFormFactor_ == platform::DeviceFormFactor::Phone);

    platform::PlatformConfig pcfg;
    pcfg.windowTitle = "FileBlast";
    pcfg.width = options.windowWidthOverride > 0
        ? options.windowWidthOverride
        : (startAsPhone ? kPhoneWidth : kTvWidth);
    pcfg.height = options.windowHeightOverride > 0
        ? options.windowHeightOverride
        : (startAsPhone ? kPhoneHeight : kTvHeight);
    pcfg.fullscreen = options.fullscreen ||
        detectedFormFactor_ == platform::DeviceFormFactor::Tv;
    pcfg.hidden = options.hidden;
    if (!platform_.initialize(pcfg, errorOut)) {
        return false;
    }

    logicalW_ = pcfg.width;
    logicalH_ = pcfg.height;
    uiViewport_ = kit2d::Viewport {
        static_cast<float>(logicalW_),
        static_cast<float>(logicalH_),
        kit2d::Viewport::Fit
    };
    uiViewport_.update(logicalW_, logicalH_);

    fileSystem_.setFallbackFilenameEncoding(selectedFsEncoding_);
    (void)fileSystem_.credentials().enablePersistence(config_->credentialsVaultPath());
    (void)fileSystem_.favourites().enablePersistence(config_->favouritesPath());

    configureDefaultMounts();

    browserView_ = std::make_unique<kitfs::ui::BrowserView>(fileSystem_, makeFileBlastTheme());
    browserView_->prepare();
    applyEffectiveLayoutMode();

    auto& ctrl = browserView_->controller();
    ctrl.setHeaderTitle("FILEBLAST");
    ctrl.setAddSourceLabel("Add SMB / WebDAVS / FTP / Local Source");
    ctrl.setAutoDiscoveryEnabled(true);
    ctrl.setShowHiddenFiles(showHiddenFiles_);
    ctrl.setAsyncOperationsEnabled(!options.hidden);
    ctrl.setActions(kitfs::ui::Actions::ALL);
    ctrl.setFileFilter(kitfs::ui::Filter::ALL);
    kitfs::ui::BrowserCallbacks callbacks;
    callbacks.onOpenFile = [this](kitfs::Resource resource) {
        handleFileOpened(std::move(resource));
    };
    callbacks.onOpenWith = [this](kitfs::Resource resource) {
        openResourceWithChooser(resource);
    };
    callbacks.canRun = [this](const kitfs::Resource& resource) {
#if defined(__ANDROID__)
        return kitfs::ui::FileFilter(kitfs::ui::Filter::APK).matches(resource.name());
#else
        const auto local = resource.uri().toLocalPath();
        return local && platform_.canRunFile(*local);
#endif
    };
    callbacks.onRun = [this](kitfs::Resource resource) {
        if (pendingRunFile_.valid()) return;
        pendingRunTitle_ = resource.displayName();
        const auto cache = config_->dataDir() / "run-cache";
        pendingRunFile_ = std::async(std::launch::async, [resource, cache] {
            return resource.materializeToLocalFile(cache);
        });
        statusBanner_ = "PREPARING INSTALLER / APPLICATION...";
        statusBannerTimer_ = 0;
    };
    callbacks.onRequestAddSource = [this]() {
        openAddSourceModal();
    };
    callbacks.onDiscoveredServerOpened = [this](const kitfs::DiscoveredServer& srv) {
        statusBanner_ = "CONNECTED TO " + srv.name;
        statusBannerTimer_ = 2.5f;
    };
    callbacks.onRequestClose = [this]() {
        running_ = false;
    };
    callbacks.onCopyPathToClipboard = [](const std::string& path) -> bool {
        return SDL_SetClipboardText(path.c_str());
    };
    ctrl.setCallbacks(std::move(callbacks));

    if (!options.initialPathOrUri.empty()) {
        if (!ctrl.openPath(options.initialPathOrUri)) {
            ctrl.openSourcesRoot();
        }
    } else {
        ctrl.openSourcesRoot();
    }

    running_ = true;
    return true;
}

void FileBlastApp::configureDefaultMounts() {
    config_->applyMountsTo(fileSystem_);

    auto addEnvMount = [&](const char* envVar, const char* id, const char* label) {
        if (const char* uri = std::getenv(envVar); uri && uri[0] != '\0') {
            if (!fileSystem_.findMount(id).has_value()) {
                kitfs::MountConfig m;
                m.id = id;
                m.label = label;
                m.rootUri = uri;
                (void)fileSystem_.addMount(std::move(m));
            }
        }
    };
    addEnvMount("KITFS_SMB_URL", "env_smb", "SMB Share");
    addEnvMount("KITFS_WEBDAV_URL", "env_webdav", "WebDAV Share");
    addEnvMount("KITFS_FTP_URL", "env_ftp", "FTP Server");

    int cliIdx = 0;
    for (const auto& [label, uri] : options_.initialMounts) {
        kitfs::MountConfig m;
        m.id = "cli_" + std::to_string(++cliIdx);
        m.label = label.empty() ? m.id : label;
        m.rootUri = uri;
        (void)fileSystem_.addMount(std::move(m));
    }

    std::error_code ec;
    auto addLocal = [&](const char* id, const char* label, const std::filesystem::path& p) {
        if (!std::filesystem::exists(p, ec)) return;
        kitfs::MountConfig m;
        m.id = id;
        m.label = label;
        m.rootUri = kitfs::Uri::fromLocalPath(p).toString(false);
        (void)fileSystem_.addMount(std::move(m));
    };

#if defined(__ANDROID__)
    {
        kitfs::MountConfig m;
        m.id = "shared_storage";
        m.label = "Phone Storage";
        m.rootUri = kitfs::Uri::fromLocalPath("/storage/emulated/0").toString(false);
        (void)fileSystem_.addMount(std::move(m));
    }
    addLocal("android_downloads", "Downloads", "/storage/emulated/0/Download");
    addLocal("android_documents", "Documents", "/storage/emulated/0/Documents");
    addLocal("android_dcim", "Camera & Photos (DCIM)", "/storage/emulated/0/DCIM");
#else
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        addLocal("local_home", "Home Folder", home);
        addLocal("local_downloads", "Downloads", std::filesystem::path(home) / "Downloads");
    }
    addLocal("local_root", "Local Disk (/)", "/");
#endif
}

void FileBlastApp::applyEffectiveLayoutMode() {
    if (!browserView_) return;
    switch (layoutPref_) {
    case core::LayoutPreference::Tv:
        browserView_->setLayoutMode(kitfs::ui::LayoutMode::Tv);
        break;
    case core::LayoutPreference::Phone:
        browserView_->setLayoutMode(kitfs::ui::LayoutMode::Phone);
        break;
    case core::LayoutPreference::Auto:
        if (detectedFormFactor_ == platform::DeviceFormFactor::Tv) {
            browserView_->setLayoutMode(kitfs::ui::LayoutMode::Tv);
        } else if (detectedFormFactor_ == platform::DeviceFormFactor::Phone) {
            browserView_->setLayoutMode(kitfs::ui::LayoutMode::Phone);
        } else {
            browserView_->setLayoutMode(kitfs::ui::LayoutMode::Auto);
        }
        break;
    }
}

kit2d::Point FileBlastApp::computeLogicalUiSize() const {
    const auto win = platform_.windowSize();
    const int outW = win.x > 0 ? win.x : kTvWidth;
    const int outH = win.y > 0 ? win.y : kTvHeight;

    const bool usePhoneLogical = (layoutPref_ == core::LayoutPreference::Phone) ||
        (layoutPref_ == core::LayoutPreference::Auto &&
         (detectedFormFactor_ == platform::DeviceFormFactor::Phone ||
          outH > outW || outW < 820));

    if (!usePhoneLogical) {
        return { kTvWidth, kTvHeight };
    }

    if (outH >= outW) {
        // Portrait phone: keep crisp 480px logical width and aspect-matched height
        const float aspect = static_cast<float>(outH) / static_cast<float>(std::max(1, outW));
        const int h = std::clamp(static_cast<int>(std::lround(480.0f * aspect)), 640, 1080);
        return { kPhoneWidth, h };
    }
    // Landscape phone: keep comfortable touch proportions while remaining < 820px wide
    const float aspect = static_cast<float>(outW) / static_cast<float>(std::max(1, outH));
    const int w = std::clamp(static_cast<int>(std::lround(480.0f * aspect)), 640, 800);
    return { w, 480 };
}

bool FileBlastApp::isTextEntryActive() const noexcept {
    if (activeModal_ == ActiveModal::AddSource && !addSourceModal_.oskOpen) {
        return addSourceModal_.focusedField == AddSourceModalState::Field::Label ||
            addSourceModal_.focusedField == AddSourceModalState::Field::Location ||
            addSourceModal_.focusedField == AddSourceModalState::Field::Username ||
            addSourceModal_.focusedField == AddSourceModalState::Field::Password ||
            addSourceModal_.focusedField == AddSourceModalState::Field::Domain;
    }
    if (activeModal_ == ActiveModal::None && browserView_) {
        const auto& ctrl = browserView_->controller();
        if (ctrl.focusPane() == kitfs::ui::FocusPane::CredentialsModal &&
            ctrl.credentialsDialog().has_value() &&
            !ctrl.credentialsDialog()->oskOpen) {
            const auto f = ctrl.credentialsDialog()->focusedField;
            return f == kitfs::ui::CredentialsDialogState::Field::Username ||
                f == kitfs::ui::CredentialsDialogState::Field::Password ||
                f == kitfs::ui::CredentialsDialogState::Field::Domain;
        }
    }
    return false;
}

void FileBlastApp::setLayoutPreference(core::LayoutPreference pref) {
    layoutPref_ = pref;
    applyEffectiveLayoutMode();
    if (config_) {
        config_->setLayoutPreference(pref);
        config_->save();
    }
    statusBanner_ = "LAYOUT: " + std::string(core::layoutPreferenceDisplayName(pref));
    statusBannerTimer_ = 2.6f;
}

void FileBlastApp::setFilenameEncoding(kitfs::TextEncoding encoding) {
    selectedFsEncoding_ = encoding;
    fileSystem_.setFallbackFilenameEncoding(encoding);
    if (config_) {
        config_->setDefaultFilenameEncoding(std::string(kitfs::textEncodingKey(encoding)));
        config_->save();
    }
    if (browserView_) {
        auto& ctrl = browserView_->controller();
        if (!ctrl.isAtSourcesRoot() && ctrl.currentDirectory().isValid() && !ctrl.isBusy()) {
            ctrl.refresh();
        }
    }
    statusBanner_ = "FILENAME ENCODING: " + std::string(kitfs::textEncodingDisplayName(encoding));
    statusBannerTimer_ = 2.6f;
}

void FileBlastApp::setShowHiddenFiles(bool show) {
    showHiddenFiles_ = show;
    if (browserView_) {
        browserView_->controller().setShowHiddenFiles(show);
    }
    if (config_) {
        config_->setShowHiddenFiles(show);
        config_->save();
    }
    statusBanner_ = show ? "HIDDEN FILES: SHOWN" : "HIDDEN FILES: HIDDEN";
    statusBannerTimer_ = 2.2f;
}

void FileBlastApp::cycleFilenameEncoding(int delta) {
    const auto& encs = kitfs::supportedTextEncodings();
    int idx = 0;
    for (int i = 0; i < static_cast<int>(encs.size()); ++i) {
        if (encs[static_cast<std::size_t>(i)].encoding == selectedFsEncoding_) {
            idx = i;
            break;
        }
    }
    const int next = (idx + delta + static_cast<int>(encs.size())) % static_cast<int>(encs.size());
    setFilenameEncoding(encs[static_cast<std::size_t>(next)].encoding);
}

void FileBlastApp::cycleLayoutPreference(int delta) {
    constexpr std::array<core::LayoutPreference, 3> kOrder {
        core::LayoutPreference::Auto,
        core::LayoutPreference::Tv,
        core::LayoutPreference::Phone,
    };
    int idx = 0;
    for (int i = 0; i < 3; ++i) {
        if (kOrder[static_cast<std::size_t>(i)] == layoutPref_) {
            idx = i;
            break;
        }
    }
    const int next = (idx + delta + 3) % 3;
    setLayoutPreference(kOrder[static_cast<std::size_t>(next)]);
}

std::optional<std::uint64_t> FileBlastApp::findCachedFileSize(const kitfs::Resource& resource) const {
    if (browserView_) {
        if (const auto* row = browserView_->controller().focusedRow();
            row && row->kind == kitfs::ui::BrowserRow::Kind::Entry &&
            row->uri == resource.uriString() &&
            row->entry.size > 0) {
            return row->entry.size;
        }
    }
    return std::nullopt;
}

void FileBlastApp::handleFileOpened(kitfs::Resource resource) {
    if (!resource.valid()) return;

    // Default viewer for video files: launch MovieBlast directly with transferred credentials!
    if (core::isVideoFilename(resource.displayName())) {
        if (openVideoInMovieBlast(resource)) {
            statusBanner_ = "OPENING IN MOVIEBLAST...";
            statusBannerTimer_ = 2.6f;
            return;
        }
    }

    // Open all other files (and videos if MovieBlast is not installed) directly without a popup dialog;
    // actions like Open With, Extract, Copy, Cut, Copy Path live on tap-and-hold (Phone) / Actions Rail (TV).
    (void)openResourceExternally(resource, /*forceChooser=*/false);
}

bool FileBlastApp::openVideoInMovieBlast(const kitfs::Resource& resource) {
    if (!resource.valid()) return false;

    platform::MovieBlastLaunchRequest req;
    req.displayTitle = resource.displayName();
    req.filenameEncoding = std::string(
        kitfs::textEncodingKey(fileSystem_.effectiveFilenameEncodingForUri(resource.uri()))
    );

    if (auto localPath = resource.uri().toLocalPath(); localPath.has_value()) {
        req.mediaUri = localPath->string();
    } else {
        req.mediaUri = resource.uri().withoutCredentials().toString(false);
        if (auto creds = fileSystem_.credentials().findForUri(resource.uri()); creds.has_value()) {
            if (!creds->anonymous && (!creds->username.empty() || !creds->password.empty())) {
                req.hasCredentials = true;
                req.credUsername = creds->username;
                req.credPassword = creds->password;
                req.credDomain = creds->domain;
                req.saveCredentials = fileSystem_.credentials().hasSavedCredentialsForUri(resource.uri());
            }
        }
        // Provide a loopback HTTP stream fallback in case MovieBlast lacks a native client for
        // this protocol (e.g. WebDAV/FTP on Android) while still preferring direct native SMB!
        req.fallbackStreamUrl = streamServer_.serveResource(resource, findCachedFileSize(resource));
    }

    if (movieBlastLauncherOverride_) {
        return movieBlastLauncherOverride_(req);
    }
    return platform_.launchMovieBlast(req);
}

bool FileBlastApp::openResourceExternally(
    const kitfs::Resource& resource,
    bool forceChooser,
    std::optional<std::uint64_t> knownSize
) {
    if (!resource.valid()) return false;
    const std::string title = resource.displayName();
    const std::string mime = core::mimeTypeForFilename(title);

    if (auto localPath = resource.uri().toLocalPath(); localPath.has_value()) {
        const bool ok = externalLocalOpenerOverride_
            ? externalLocalOpenerOverride_(*localPath, mime, title, forceChooser)
            : platform_.openLocalFileExternally(*localPath, mime, title, forceChooser);
        statusBanner_ = ok
            ? (forceChooser ? "OPEN WITH..." : "OPENING FILE...")
            : "NO APP FOUND - HOLD FILE FOR ACTIONS";
        statusBannerTimer_ = 2.6f;
        return ok;
    }

    // Remote file (SMB / WebDAV / FTP): stream via localhost HTTP Range server without ever
    // sharing network credentials with third-party apps!
    const std::optional<std::uint64_t> sizeHint = knownSize.has_value()
        ? knownSize
        : findCachedFileSize(resource);
    const std::string streamUrl = streamServer_.serveResource(resource, sizeHint);
    if (streamUrl.empty()) {
        statusBanner_ = "FAILED TO START LOCAL STREAM SERVER";
        statusBannerTimer_ = 3.2f;
        return false;
    }
    const bool ok = externalStreamOpenerOverride_
        ? externalStreamOpenerOverride_(streamUrl, mime, title, forceChooser)
        : platform_.openStreamUrlExternally(streamUrl, mime, title, forceChooser);
    statusBanner_ = ok
        ? (forceChooser ? "OPEN WITH..." : "STREAMING FILE...")
        : "NO APP FOUND - HOLD FILE FOR ACTIONS";
    statusBannerTimer_ = 2.8f;
    return ok;
}

void FileBlastApp::openResourceWithChooser(
    const kitfs::Resource& resource,
    std::optional<std::uint64_t> knownSize
) {
    (void)openResourceExternally(resource, /*forceChooser=*/true, knownSize);
}

void FileBlastApp::openFilePreview(const kitfs::Resource& resource) {
    const auto enc = fileSystem_.effectiveFilenameEncodingForUri(resource.uri());
    const kitfs::Entry* cachedEntry = nullptr;
    if (browserView_) {
        if (const auto* row = browserView_->controller().focusedRow();
            row && row->kind == kitfs::ui::BrowserRow::Kind::Entry &&
            row->uri == resource.uriString()) {
            cachedEntry = &row->entry;
        }
    }
    previewResource_ = resource;
    previewData_ = core::loadFilePreview(resource, enc, 128u * 1024u, cachedEntry);
    previewState_ = {};
    previewState_.focusedButton = 2; // Default focus on Close for fast Back/OK dismissal
    activeModal_ = ActiveModal::FilePreview;
}

void FileBlastApp::openPreviewExternally() {
    if (!previewResource_.has_value() || !previewResource_->valid()) return;
    const std::optional<std::uint64_t> knownSize =
        (previewData_ && previewData_->sizeBytes > 0)
            ? std::optional<std::uint64_t>(previewData_->sizeBytes)
            : std::nullopt;
    openResourceWithChooser(*previewResource_, knownSize);
}

void FileBlastApp::openSettingsModal() {
    settingsIndex_ = 0;
    activeModal_ = ActiveModal::Settings;
}

void FileBlastApp::openAddSourceModal() {
    addSourceModal_ = {};
    addSourceModal_.open = true;
    addSourceModal_.protocolIndex = 0;
    addSourceModal_.focusedField = AddSourceModalState::Field::Location;
    activeModal_ = ActiveModal::AddSource;
}

int FileBlastApp::run() {
    int frames = 0;
    auto last = std::chrono::steady_clock::now();

    while (running_) {
        const auto now = std::chrono::steady_clock::now();
        const float dt = std::clamp(
            std::chrono::duration<float>(now - last).count(),
            0.0f,
            0.1f
        );
        last = now;

        const bool simTouch = isPhoneLayout() && activeModal_ != ActiveModal::AddSource;
        const auto events = platform_.pollEvents(isTextEntryActive(), simTouch);
        if (events.quitRequested) {
            running_ = false;
            break;
        }
        if (events.enteredBackground) {
            isBackgrounded_ = true;
        }
        if (events.enteredForeground) {
            isBackgrounded_ = false;
            if (browserView_) {
                browserView_->handleTouchInput(kitfs::ui::TouchPhase::Cancel, 0.0f, 0.0f, nullptr);
            }
        }
        if (events.renderReset && browserView_) {
            try {
                browserView_->rebuildGraphics();
            } catch (const std::exception& ex) {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Atlas rebuild error: %s", ex.what());
            }
        }

        for (char ch : events.typedChars) dispatchTextChar(ch);
        if (events.backspacePressed) dispatchBackspace();
        for (const auto& t : events.touchEvents) dispatchTouch(t.phase, t.x, t.y);
        for (const auto& ptr : events.pointerEvents) dispatchPointer(ptr);
        for (const auto cmd : events.commands) dispatchCommand(cmd);

        if (browserView_) browserView_->controller().setNavigationHeld(
            activeModal_ == ActiveModal::None ? events.verticalNavigation : 0);
        tickFrame(dt);
        if (!isBackgrounded_) {
            try {
                renderFrame();
            } catch (const std::exception& ex) {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Render error: %s", ex.what());
            }
        }

        ++frames;
        if (options_.headlessFrames > 0 && frames >= options_.headlessFrames) {
            running_ = false;
        } else {
            SDL_Delay(16);
        }
    }

    shutdown();
    return 0;
}

void FileBlastApp::shutdown() {
    if (pendingRunFile_.valid()) { pendingRunFile_.wait(); (void)pendingRunFile_.get(); }
    streamServer_.stop();
    if (config_) {
        config_->save();
    }
    browserView_.reset();
    fileSystem_.disconnectAll();
    platform_.shutdown();
    running_ = false;
}

void FileBlastApp::tickFrame(float dtSeconds) {
    if (pendingRunFile_.valid() && pendingRunFile_.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
        auto file = pendingRunFile_.get();
        if (!file) statusBanner_ = "RUN ERROR: " + file.error().message;
        else {
            runFiles_.push_back(std::move(*file));
            statusBanner_ = platform_.runFile(runFiles_.back().path(), pendingRunTitle_)
                ? "OPENING INSTALLER / APPLICATION..." : "UNABLE TO RUN THIS FILE";
        }
        statusBannerTimer_ = 3.0f;
    }
    if (statusBannerTimer_ > 0.0f) {
        statusBannerTimer_ = std::max(0.0f, statusBannerTimer_ - dtSeconds);
        if (statusBannerTimer_ == 0.0f) {
            statusBanner_.clear();
        }
    }
    if (browserView_) {
        browserView_->tick(dtSeconds);
    }
}

void FileBlastApp::dispatchTextChar(char ch) {
    if (ch < 32 || ch > 126) return;
    if (activeModal_ == ActiveModal::AddSource) {
        if (auto* buf = activeAddSourceTextBuffer()) buf->push_back(ch);
    } else if (activeModal_ == ActiveModal::None && browserView_) {
        browserView_->controller().handleTextInput(ch);
    }
}

void FileBlastApp::dispatchBackspace() {
    if (activeModal_ == ActiveModal::AddSource) {
        if (auto* buf = activeAddSourceTextBuffer(); buf && !buf->empty()) buf->pop_back();
    } else if (activeModal_ == ActiveModal::None && browserView_) {
        browserView_->controller().handleTextBackspace();
    }
}

void FileBlastApp::dispatchCommand(platform::UiCommand cmd) {
    if (cmd == platform::UiCommand::ToggleFullscreen) {
        platform_.toggleFullscreen();
        return;
    }

    if (activeModal_ == ActiveModal::AddSource) {
        handleAddSourceCommand(cmd);
        return;
    }
    if (activeModal_ == ActiveModal::FilePreview) {
        handlePreviewCommand(cmd);
        return;
    }
    if (activeModal_ == ActiveModal::Settings) {
        handleSettingsCommand(cmd);
        return;
    }

    if (!browserView_) return;
    auto& ctrl = browserView_->controller();
    const bool inModal = ctrl.isBusy() ||
        ctrl.focusPane() == kitfs::ui::FocusPane::CredentialsModal ||
        ctrl.focusPane() == kitfs::ui::FocusPane::ConflictModal;

    switch (cmd) {
    case platform::UiCommand::Up: ctrl.handleCommand(kitfs::ui::NavCommand::Up); break;
    case platform::UiCommand::Down: ctrl.handleCommand(kitfs::ui::NavCommand::Down); break;
    case platform::UiCommand::Left: ctrl.handleCommand(kitfs::ui::NavCommand::Left); break;
    case platform::UiCommand::Right: ctrl.handleCommand(kitfs::ui::NavCommand::Right); break;
    case platform::UiCommand::Confirm: ctrl.handleCommand(kitfs::ui::NavCommand::Confirm); break;
    case platform::UiCommand::Back: ctrl.handleCommand(kitfs::ui::NavCommand::Back); break;
    case platform::UiCommand::Settings:
        if (!inModal) openSettingsModal();
        break;
    case platform::UiCommand::CycleEncoding:
        if (!inModal) cycleFilenameEncoding(+1);
        break;
    case platform::UiCommand::ToggleHidden:
        if (!inModal) setShowHiddenFiles(!showHiddenFiles_);
        break;
    default:
        break;
    }
}

void FileBlastApp::dispatchTouch(platform::TouchEventPhase phase, float x, float y) {
    const kit2d::Vec2 world = uiViewport_.unproject({ x, y });

    if (activeModal_ == ActiveModal::AddSource) {
        if (phase == platform::TouchEventPhase::Up) {
            handleAddSourceTap(world.x, world.y, /*openOskOnFieldTap=*/true);
        }
        return;
    }
    if (activeModal_ == ActiveModal::Settings) {
        if (phase == platform::TouchEventPhase::Up) {
            handleSettingsTap(world.x, world.y);
        }
        return;
    }
    if (activeModal_ == ActiveModal::FilePreview) {
        if (phase == platform::TouchEventPhase::Down) {
            previewState_.touchDragging = false;
            previewState_.touchStartY = world.y;
            previewState_.touchLastY = world.y;
            previewState_.dragAccumY = 0.0f;
        } else if (phase == platform::TouchEventPhase::Move) {
            if (std::fabs(world.y - previewState_.touchStartY) > 12.0f) {
                previewState_.touchDragging = true;
            }
            if (previewState_.touchDragging && previewData_ && previewData_->isTextPreview) {
                previewState_.dragAccumY += (world.y - previewState_.touchLastY);
                constexpr float kLineStep = 20.0f;
                const int maxScroll = std::max(0, static_cast<int>(previewData_->textLines.size()) - 10);
                while (previewState_.dragAccumY <= -kLineStep) {
                    previewState_.scrollLine = std::min(maxScroll, previewState_.scrollLine + 1);
                    previewState_.dragAccumY += kLineStep;
                }
                while (previewState_.dragAccumY >= kLineStep) {
                    previewState_.scrollLine = std::max(0, previewState_.scrollLine - 1);
                    previewState_.dragAccumY -= kLineStep;
                }
            }
            previewState_.touchLastY = world.y;
        } else if (phase == platform::TouchEventPhase::Up) {
            if (!previewState_.touchDragging) {
                handlePreviewTap(world.x, world.y);
            }
            previewState_.touchDragging = false;
        } else {
            previewState_.touchDragging = false;
        }
        return;
    }

    if (!browserView_) return;
    if (phase == platform::TouchEventPhase::Up && handleBrowserHeaderPillTap(world.x, world.y)) {
        browserView_->handleTouchInput(kitfs::ui::TouchPhase::Cancel, x, y, &uiViewport_);
        return;
    }
    browserView_->handleTouchInput(toKitfsTouchPhase(phase), x, y, &uiViewport_);
}

void FileBlastApp::dispatchPointer(const platform::PointerEvent& ptr) {
    const kit2d::Vec2 world = uiViewport_.unproject({ ptr.x, ptr.y });

    if (activeModal_ == ActiveModal::AddSource) {
        if (ptr.leftClick) handleAddSourceTap(world.x, world.y, isPhoneLayout());
        return;
    }
    if (activeModal_ == ActiveModal::Settings) {
        if (ptr.leftClick) handleSettingsTap(world.x, world.y);
        return;
    }
    if (activeModal_ == ActiveModal::FilePreview) {
        if (ptr.scrollY != 0 && previewData_ && previewData_->isTextPreview) {
            const int maxScroll = std::max(0, static_cast<int>(previewData_->textLines.size()) - 10);
            previewState_.scrollLine = std::clamp(
                previewState_.scrollLine + (ptr.scrollY > 0 ? -3 : 3), 0, maxScroll
            );
        }
        if (ptr.leftClick) handlePreviewTap(world.x, world.y);
        return;
    }

    if (!browserView_) return;
    if (ptr.leftClick && handleBrowserHeaderPillTap(world.x, world.y)) {
        return;
    }
    browserView_->handlePointerInput(ptr.x, ptr.y, ptr.leftClick, ptr.rightClick, ptr.scrollY, &uiViewport_);
}

bool FileBlastApp::handleBrowserHeaderPillTap(float wx, float wy) {
    if (!browserView_ || activeModal_ != ActiveModal::None) return false;
    const auto& ctrl = browserView_->controller();
    if (ctrl.isBusy() ||
        ctrl.focusPane() == kitfs::ui::FocusPane::CredentialsModal ||
        ctrl.focusPane() == kitfs::ui::FocusPane::ConflictModal ||
        ctrl.focusPane() == kitfs::ui::FocusPane::ContextMenu) {
        return false;
    }

    if (isPhoneLayout()) {
        const kit2d::Rect setBtn { logicalW_ - 82, 11, 70, 30 };
        if (pointInRect(wx, wy, setBtn)) {
            openSettingsModal();
            return true;
        }
        return false;
    }

    const kit2d::Rect setBtn { logicalW_ - 140, 46, 120, 28 };
    const kit2d::Rect encBtn { logicalW_ - 294, 46, 146, 28 };
    if (pointInRect(wx, wy, setBtn)) {
        openSettingsModal();
        return true;
    }
    if (pointInRect(wx, wy, encBtn)) {
        cycleFilenameEncoding(+1);
        return true;
    }
    return false;
}

std::vector<FileBlastApp::AddSourceModalState::Field> FileBlastApp::visibleAddSourceFields() const {
    const auto& proto = kSourceProtos[static_cast<std::size_t>(addSourceModal_.protocolIndex)];
    std::vector<AddSourceModalState::Field> fields {
        AddSourceModalState::Field::Protocol,
        AddSourceModalState::Field::Label,
        AddSourceModalState::Field::Location,
    };
    if (proto.isRemote) {
        fields.push_back(AddSourceModalState::Field::Username);
        fields.push_back(AddSourceModalState::Field::Password);
        if (proto.isSmb) {
            fields.push_back(AddSourceModalState::Field::Domain);
        }
        fields.push_back(AddSourceModalState::Field::SaveCredentials);
        fields.push_back(AddSourceModalState::Field::FilenameEncoding);
    }
    fields.push_back(AddSourceModalState::Field::Submit);
    fields.push_back(AddSourceModalState::Field::Cancel);
    return fields;
}

std::string* FileBlastApp::activeAddSourceTextBuffer() {
    if (activeModal_ != ActiveModal::AddSource) return nullptr;
    switch (addSourceModal_.focusedField) {
    case AddSourceModalState::Field::Label: return &addSourceModal_.label;
    case AddSourceModalState::Field::Location: return &addSourceModal_.location;
    case AddSourceModalState::Field::Username: return &addSourceModal_.username;
    case AddSourceModalState::Field::Password: return &addSourceModal_.password;
    case AddSourceModalState::Field::Domain: return &addSourceModal_.domain;
    default: return nullptr;
    }
}

void FileBlastApp::handleAddSourceOskCommand(platform::UiCommand cmd) {
    const auto& rows = kitfs::ui::BrowserController::oskRows(addSourceModal_.oskUpper);
    const int totalRows = static_cast<int>(rows.size()) + 1;
    auto rowLen = [&](int r) -> int {
        return r < static_cast<int>(rows.size())
            ? static_cast<int>(rows[static_cast<std::size_t>(r)].size())
            : 4;
    };

    switch (cmd) {
    case platform::UiCommand::Up:
        addSourceModal_.oskRow = (addSourceModal_.oskRow + totalRows - 1) % totalRows;
        addSourceModal_.oskCol = std::min(addSourceModal_.oskCol, rowLen(addSourceModal_.oskRow) - 1);
        break;
    case platform::UiCommand::Down:
        addSourceModal_.oskRow = (addSourceModal_.oskRow + 1) % totalRows;
        addSourceModal_.oskCol = std::min(addSourceModal_.oskCol, rowLen(addSourceModal_.oskRow) - 1);
        break;
    case platform::UiCommand::Left: {
        const int len = rowLen(addSourceModal_.oskRow);
        addSourceModal_.oskCol = (addSourceModal_.oskCol + len - 1) % len;
        break;
    }
    case platform::UiCommand::Right: {
        const int len = rowLen(addSourceModal_.oskRow);
        addSourceModal_.oskCol = (addSourceModal_.oskCol + 1) % len;
        break;
    }
    case platform::UiCommand::Back:
        addSourceModal_.oskOpen = false;
        break;
    case platform::UiCommand::Confirm:
        if (addSourceModal_.oskRow < static_cast<int>(rows.size())) {
            dispatchTextChar(rows[static_cast<std::size_t>(addSourceModal_.oskRow)]
                                 [static_cast<std::size_t>(addSourceModal_.oskCol)]);
        } else {
            switch (addSourceModal_.oskCol) {
            case 0: addSourceModal_.oskUpper = !addSourceModal_.oskUpper; break;
            case 1: dispatchTextChar(' '); break;
            case 2: dispatchBackspace(); break;
            case 3: addSourceModal_.oskOpen = false; break;
            default: break;
            }
        }
        break;
    default:
        break;
    }
}

void FileBlastApp::submitAddSourceModal() {
    const auto& proto = kSourceProtos[static_cast<std::size_t>(addSourceModal_.protocolIndex)];
    std::string rawLoc = trimCopy(addSourceModal_.location);
    if (rawLoc.empty()) {
        statusBanner_ = "ENTER A SERVER HOST/SHARE OR PATH";
        statusBannerTimer_ = 3.0f;
        return;
    }
    if (proto.isRemote) {
        std::replace(rawLoc.begin(), rawLoc.end(), '\\', '/');
    }

    std::string fullUri = rawLoc;
    if (fullUri.find("://") == std::string::npos) {
        if (std::string_view(proto.scheme) == "file") {
            fullUri = kitfs::Uri::fromLocalPath(rawLoc).toString(false);
        } else {
            while (!rawLoc.empty() && rawLoc.front() == '/') rawLoc.erase(rawLoc.begin());
            fullUri = std::string(proto.scheme) + "://" + rawLoc;
        }
    }

    auto parsed = kitfs::Uri::parse(fullUri);
    if (!parsed || (parsed->isRemote() && parsed->host().empty())) {
        statusBanner_ = "INVALID SERVER URI";
        statusBannerTimer_ = 3.2f;
        return;
    }

    kitfs::MountConfig mount;
    const std::string cleanLabel = trimCopy(addSourceModal_.label);
    if (!cleanLabel.empty()) {
        mount.label = cleanLabel;
    } else if (!parsed->host().empty()) {
        const std::string share = parsed->smbShare();
        mount.label = std::string(proto.displayName) + " " + parsed->host() +
            (share.empty() ? "" : ("/" + share));
    } else {
        mount.label = std::string(proto.displayName) + " Storage";
    }
    mount.id = sanitizeId(mount.label);
    mount.rootUri = parsed->withoutCredentials().toString(false);
    if (proto.isRemote && addSourceModal_.filenameEncodingIndex > 0) {
        const auto& encs = kitfs::supportedTextEncodings();
        const std::size_t idx = static_cast<std::size_t>(addSourceModal_.filenameEncodingIndex - 1);
        if (idx < encs.size()) {
            mount.filenameEncoding = encs[idx].encoding;
        }
    }

    const std::string user = trimCopy(addSourceModal_.username);
    const std::string domain = trimCopy(addSourceModal_.domain);
    if (!user.empty() || !addSourceModal_.password.empty() || !domain.empty()) {
        kitfs::Credentials creds;
        creds.username = user;
        creds.password = addSourceModal_.password;
        creds.domain = domain;
        creds.anonymous = false;
        fileSystem_.credentials().setForUri(*parsed, std::move(creds), addSourceModal_.saveCredentials);
    }

    std::string err;
    if (!config_->upsertMount(mount, &err)) {
        statusBanner_ = "MOUNT ERROR: " + err;
        statusBannerTimer_ = 3.2f;
        return;
    }
    config_->save();
    (void)fileSystem_.addMount(mount);

    addSourceModal_.open = false;
    addSourceModal_.oskOpen = false;
    activeModal_ = ActiveModal::None;
    if (browserView_) {
        browserView_->controller().openSourcesRoot();
        (void)browserView_->controller().openPath(mount.rootUri);
    }
}

void FileBlastApp::handleAddSourceCommand(platform::UiCommand cmd) {
    if (addSourceModal_.oskOpen) {
        handleAddSourceOskCommand(cmd);
        return;
    }

    const auto order = visibleAddSourceFields();
    int curIdx = 0;
    for (int i = 0; i < static_cast<int>(order.size()); ++i) {
        if (order[static_cast<std::size_t>(i)] == addSourceModal_.focusedField) {
            curIdx = i;
            break;
        }
    }
    const int n = static_cast<int>(order.size());
    auto clampFocus = [&]() {
        const auto updated = visibleAddSourceFields();
        for (auto f : updated) {
            if (f == addSourceModal_.focusedField) return;
        }
        addSourceModal_.focusedField = AddSourceModalState::Field::Protocol;
    };

    switch (cmd) {
    case platform::UiCommand::Up:
        addSourceModal_.focusedField = order[static_cast<std::size_t>((curIdx + n - 1) % n)];
        break;
    case platform::UiCommand::Down:
        addSourceModal_.focusedField = order[static_cast<std::size_t>((curIdx + 1) % n)];
        break;
    case platform::UiCommand::Left:
        if (addSourceModal_.focusedField == AddSourceModalState::Field::Protocol) {
            const int pCount = static_cast<int>(kSourceProtos.size());
            addSourceModal_.protocolIndex = (addSourceModal_.protocolIndex + pCount - 1) % pCount;
            clampFocus();
        } else if (addSourceModal_.focusedField == AddSourceModalState::Field::SaveCredentials) {
            addSourceModal_.saveCredentials = !addSourceModal_.saveCredentials;
        } else if (addSourceModal_.focusedField == AddSourceModalState::Field::FilenameEncoding) {
            const int eCount = static_cast<int>(kitfs::supportedTextEncodings().size()) + 1;
            addSourceModal_.filenameEncodingIndex =
                (addSourceModal_.filenameEncodingIndex + eCount - 1) % eCount;
        }
        break;
    case platform::UiCommand::Right:
        if (addSourceModal_.focusedField == AddSourceModalState::Field::Protocol) {
            const int pCount = static_cast<int>(kSourceProtos.size());
            addSourceModal_.protocolIndex = (addSourceModal_.protocolIndex + 1) % pCount;
            clampFocus();
        } else if (addSourceModal_.focusedField == AddSourceModalState::Field::SaveCredentials) {
            addSourceModal_.saveCredentials = !addSourceModal_.saveCredentials;
        } else if (addSourceModal_.focusedField == AddSourceModalState::Field::FilenameEncoding) {
            const int eCount = static_cast<int>(kitfs::supportedTextEncodings().size()) + 1;
            addSourceModal_.filenameEncodingIndex =
                (addSourceModal_.filenameEncodingIndex + 1) % eCount;
        }
        break;
    case platform::UiCommand::Confirm:
        switch (addSourceModal_.focusedField) {
        case AddSourceModalState::Field::Protocol: {
            const int pCount = static_cast<int>(kSourceProtos.size());
            addSourceModal_.protocolIndex = (addSourceModal_.protocolIndex + 1) % pCount;
            clampFocus();
            break;
        }
        case AddSourceModalState::Field::SaveCredentials:
            addSourceModal_.saveCredentials = !addSourceModal_.saveCredentials;
            break;
        case AddSourceModalState::Field::FilenameEncoding: {
            const int eCount = static_cast<int>(kitfs::supportedTextEncodings().size()) + 1;
            addSourceModal_.filenameEncodingIndex =
                (addSourceModal_.filenameEncodingIndex + 1) % eCount;
            break;
        }
        case AddSourceModalState::Field::Submit:
            submitAddSourceModal();
            break;
        case AddSourceModalState::Field::Cancel:
            addSourceModal_.open = false;
            activeModal_ = ActiveModal::None;
            break;
        default:
            addSourceModal_.oskOpen = true;
            addSourceModal_.oskRow = 1;
            addSourceModal_.oskCol = 0;
            break;
        }
        break;
    case platform::UiCommand::Back:
        addSourceModal_.open = false;
        activeModal_ = ActiveModal::None;
        break;
    default:
        break;
    }
}

void FileBlastApp::handleAddSourceTap(float wx, float wy, bool openOskOnFieldTap) {
    const auto& proto = kSourceProtos[static_cast<std::size_t>(addSourceModal_.protocolIndex)];
    const int fieldRows = proto.isRemote ? (proto.isSmb ? 8 : 7) : 3;
    const int mw = std::min(780, logicalW_ - 24);
    const int rowPitch = (logicalW_ < 600) ? 40 : 44;
    const int baseH = 148 + fieldRows * rowPitch;
    const int mh = addSourceModal_.oskOpen ? (baseH + 178) : baseH;
    const int mx = (logicalW_ - mw) / 2;
    const int my = std::max(12, (logicalH_ - mh) / 2);
    const int labelW = (logicalW_ < 600) ? 116 : 196;

    const auto fields = visibleAddSourceFields();
    int fy = my + 74;
    for (auto f : fields) {
        if (f == AddSourceModalState::Field::Submit || f == AddSourceModalState::Field::Cancel) continue;
        if (pointInRect(wx, wy, { mx + labelW, fy, mw - labelW - 18, rowPitch - 6 })) {
            addSourceModal_.focusedField = f;
            if (f == AddSourceModalState::Field::Protocol) {
                addSourceModal_.oskOpen = false;
                const int pCount = static_cast<int>(kSourceProtos.size());
                addSourceModal_.protocolIndex = (addSourceModal_.protocolIndex + 1) % pCount;
            } else if (f == AddSourceModalState::Field::SaveCredentials) {
                addSourceModal_.oskOpen = false;
                addSourceModal_.saveCredentials = !addSourceModal_.saveCredentials;
            } else if (f == AddSourceModalState::Field::FilenameEncoding) {
                addSourceModal_.oskOpen = false;
                const int eCount = static_cast<int>(kitfs::supportedTextEncodings().size()) + 1;
                addSourceModal_.filenameEncodingIndex =
                    (addSourceModal_.filenameEncodingIndex + 1) % eCount;
            } else {
                addSourceModal_.oskOpen = openOskOnFieldTap;
            }
            return;
        }
        fy += rowPitch;
    }

    const int btnY = fy + 8;
    const int btnW = (mw - 52) / 2;
    if (pointInRect(wx, wy, { mx + 18, btnY, btnW, 42 })) {
        submitAddSourceModal();
        return;
    }
    if (pointInRect(wx, wy, { mx + 34 + btnW, btnY, btnW, 42 })) {
        addSourceModal_.open = false;
        addSourceModal_.oskOpen = false;
        activeModal_ = ActiveModal::None;
        return;
    }

    if (addSourceModal_.oskOpen) {
        const auto& rows = kitfs::ui::BrowserController::oskRows(addSourceModal_.oskUpper);
        const int oskY = btnY + 52;
        constexpr int keyH = 28;
        constexpr int keyGap = 4;
        for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
            const auto& rowStr = rows[static_cast<std::size_t>(r)];
            const int cols = static_cast<int>(rowStr.size());
            const int keyW = (mw - 36 - keyGap * (cols - 1)) / cols;
            for (int c = 0; c < cols; ++c) {
                const kit2d::Rect kr { mx + 18 + c * (keyW + keyGap), oskY + r * (keyH + keyGap), keyW, keyH };
                if (pointInRect(wx, wy, kr)) {
                    dispatchTextChar(rowStr[static_cast<std::size_t>(c)]);
                    return;
                }
            }
        }
        const int utilRow = static_cast<int>(rows.size());
        const int utilW = (mw - 36 - keyGap * 3) / 4;
        const int utilY = oskY + utilRow * (keyH + keyGap);
        for (int c = 0; c < 4; ++c) {
            const kit2d::Rect kr { mx + 18 + c * (utilW + keyGap), utilY, utilW, keyH };
            if (pointInRect(wx, wy, kr)) {
                switch (c) {
                case 0: addSourceModal_.oskUpper = !addSourceModal_.oskUpper; break;
                case 1: dispatchTextChar(' '); break;
                case 2: dispatchBackspace(); break;
                case 3: addSourceModal_.oskOpen = false; break;
                default: break;
                }
                return;
            }
        }
    }
}

void FileBlastApp::handlePreviewCommand(platform::UiCommand cmd) {
    if (!previewData_) {
        activeModal_ = ActiveModal::None;
        return;
    }
    const int maxScroll = previewData_->isTextPreview
        ? std::max(0, static_cast<int>(previewData_->textLines.size()) - 10)
        : 0;

    switch (cmd) {
    case platform::UiCommand::Up:
        previewState_.scrollLine = std::max(0, previewState_.scrollLine - 3);
        break;
    case platform::UiCommand::Down:
        previewState_.scrollLine = std::min(maxScroll, previewState_.scrollLine + 3);
        break;
    case platform::UiCommand::Left:
        previewState_.focusedButton = (previewState_.focusedButton + 2) % 3;
        break;
    case platform::UiCommand::Right:
        previewState_.focusedButton = (previewState_.focusedButton + 1) % 3;
        break;
    case platform::UiCommand::Confirm:
        if (previewData_->isArchivePreview && previewResource_.has_value() && browserView_) {
            if (previewState_.focusedButton == 0) {
                const kitfs::Uri uri = previewResource_->uri();
                activeModal_ = ActiveModal::None;
                (void)browserView_->controller().extractArchiveUri(uri, kitfs::ExtractMode::Here);
            } else if (previewState_.focusedButton == 1) {
                const kitfs::Uri uri = previewResource_->uri();
                activeModal_ = ActiveModal::None;
                (void)browserView_->controller().extractArchiveUri(uri, kitfs::ExtractMode::AutoSubfolder);
            } else {
                activeModal_ = ActiveModal::None;
            }
        } else if (previewState_.focusedButton == 0) {
            openPreviewExternally();
        } else if (previewState_.focusedButton == 1) {
            (void)SDL_SetClipboardText(previewData_->copyablePath.c_str());
            statusBanner_ = "COPIED PATH: " + previewData_->copyablePath;
            statusBannerTimer_ = 2.6f;
        } else {
            activeModal_ = ActiveModal::None;
        }
        break;
    case platform::UiCommand::Back:
        activeModal_ = ActiveModal::None;
        break;
    default:
        break;
    }
}

void FileBlastApp::handlePreviewTap(float wx, float wy) {
    if (!previewData_) {
        activeModal_ = ActiveModal::None;
        return;
    }
    const int mw = std::min(880, logicalW_ - 28);
    const int mh = previewData_->isTextPreview
        ? std::min(620, logicalH_ - 48)
        : std::min(340, logicalH_ - 64);
    const int mx = (logicalW_ - mw) / 2;
    const int my = (logicalH_ - mh) / 2;

    if (!pointInRect(wx, wy, { mx, my, mw, mh })) {
        activeModal_ = ActiveModal::None;
        return;
    }

    const int btnY = my + mh - 58;
    const int gap = 10;
    const int btnW = (mw - 36 - gap * 2) / 3;
    for (int i = 0; i < 3; ++i) {
        const kit2d::Rect br { mx + 18 + i * (btnW + gap), btnY, btnW, 42 };
        if (pointInRect(wx, wy, br)) {
            previewState_.focusedButton = i;
            handlePreviewCommand(platform::UiCommand::Confirm);
            return;
        }
    }
}

void FileBlastApp::handleSettingsCommand(platform::UiCommand cmd) {
    constexpr int kRows = 4; // 0=Layout, 1=Encoding, 2=Hidden Files, 3=Close
    switch (cmd) {
    case platform::UiCommand::Up:
        settingsIndex_ = (settingsIndex_ + kRows - 1) % kRows;
        break;
    case platform::UiCommand::Down:
        settingsIndex_ = (settingsIndex_ + 1) % kRows;
        break;
    case platform::UiCommand::Left:
        if (settingsIndex_ == 0) cycleLayoutPreference(-1);
        else if (settingsIndex_ == 1) cycleFilenameEncoding(-1);
        else if (settingsIndex_ == 2) setShowHiddenFiles(!showHiddenFiles_);
        break;
    case platform::UiCommand::Right:
        if (settingsIndex_ == 0) cycleLayoutPreference(+1);
        else if (settingsIndex_ == 1) cycleFilenameEncoding(+1);
        else if (settingsIndex_ == 2) setShowHiddenFiles(!showHiddenFiles_);
        break;
    case platform::UiCommand::Confirm:
        if (settingsIndex_ == 0) cycleLayoutPreference(+1);
        else if (settingsIndex_ == 1) cycleFilenameEncoding(+1);
        else if (settingsIndex_ == 2) setShowHiddenFiles(!showHiddenFiles_);
        else activeModal_ = ActiveModal::None;
        break;
    case platform::UiCommand::Back:
    case platform::UiCommand::Settings:
        activeModal_ = ActiveModal::None;
        break;
    default:
        break;
    }
}

void FileBlastApp::handleSettingsTap(float wx, float wy) {
    constexpr int kRows = 4;
    const int mw = std::min(680, logicalW_ - 28);
    const int rowH = 54;
    const int mh = 116 + kRows * (rowH + 10);
    const int mx = (logicalW_ - mw) / 2;
    const int my = (logicalH_ - mh) / 2;

    if (!pointInRect(wx, wy, { mx, my, mw, mh })) {
        activeModal_ = ActiveModal::None;
        return;
    }

    for (int i = 0; i < kRows; ++i) {
        const int ry = my + 78 + i * (rowH + 10);
        if (pointInRect(wx, wy, { mx + 18, ry, mw - 36, rowH })) {
            settingsIndex_ = i;
            handleSettingsCommand(platform::UiCommand::Confirm);
            return;
        }
    }
}

void FileBlastApp::renderSingleFrame() {
    renderFrame();
}

void FileBlastApp::renderFrame() {
    auto& g = platform_.graphics();

    const auto desiredLogical = computeLogicalUiSize();
    if (desiredLogical.x != logicalW_ || desiredLogical.y != logicalH_) {
        logicalW_ = desiredLogical.x;
        logicalH_ = desiredLogical.y;
        uiViewport_ = kit2d::Viewport {
            static_cast<float>(logicalW_),
            static_cast<float>(logicalH_),
            kit2d::Viewport::Fit
        };
    }
    uiViewport_.update(logicalW_, logicalH_);

    // Map SDL renderer coordinate space cleanly to logical UI dimensions
    if (SDL_Renderer* r = platform_.sdlRenderer()) {
        SDL_SetRenderLogicalPresentation(
            r, logicalW_, logicalH_, SDL_LOGICAL_PRESENTATION_LETTERBOX
        );
    }

    g.setColor(10, 15, 26, 255);
    g.clear();

    renderBrowser(g, logicalW_, logicalH_);

    if (activeModal_ == ActiveModal::AddSource) {
        renderAddSourceModal(g, logicalW_, logicalH_);
    } else if (activeModal_ == ActiveModal::FilePreview) {
        renderPreviewModal(g, logicalW_, logicalH_);
    } else if (activeModal_ == ActiveModal::Settings) {
        renderSettingsModal(g, logicalW_, logicalH_);
    }

    if (!statusBanner_.empty()) {
        const int maxChars = std::max(24, (logicalW_ - 48) / 12);
        const std::string text = kitfs::ui::truncateUtf8(statusBanner_, static_cast<std::size_t>(maxChars));
        const int bw = std::min(logicalW_ - 24, BitmapFont::measureWidth(text, 2) + 28);
        const int bx = (logicalW_ - bw) / 2;
        const int by = isPhoneLayout() ? (logicalH_ - 96) : 14;
        g.setColor(14, 24, 42, 238);
        g.fillRect({ bx, by, bw, 34 });
        g.setColor(56, 189, 248, 255);
        g.drawRect({ bx, by, bw, 34 });
        BitmapFont::drawTextCentered(g, text, logicalW_ / 2, by + 10, 2, 241, 245, 249);
    }

    g.present();
}

void FileBlastApp::renderBrowser(kit2d::Graphics& g, int uiW, int uiH) {
    if (!browserView_) return;

    // KitFS SpriteBatch uses projection matching logical UI space
    kit2d::Viewport localVp {
        static_cast<float>(uiW),
        static_cast<float>(uiH),
        kit2d::Viewport::Fit
    };
    localVp.update(uiW, uiH);
    spriteBatch_.setProjection(localVp.getProjection());
    spriteBatch_.begin(g);
    browserView_->render(spriteBatch_, kit2d::Rect { 0, 0, uiW, uiH });
    spriteBatch_.end();

    if (activeModal_ != ActiveModal::None) return;
    const auto& ctrl = browserView_->controller();
    if (ctrl.isBusy() ||
        ctrl.focusPane() == kitfs::ui::FocusPane::CredentialsModal ||
        ctrl.focusPane() == kitfs::ui::FocusPane::ConflictModal ||
        ctrl.focusPane() == kitfs::ui::FocusPane::ContextMenu) {
        return;
    }

    if (isPhoneLayout()) {
        // Compact thumb-tappable Settings button in top-right header
        const kit2d::Rect setBtn { uiW - 82, 11, 70, 30 };
        g.setColor(24, 38, 64, 240);
        g.fillRect(setBtn);
        g.setColor(56, 189, 248, 255);
        g.drawRect(setBtn);
        BitmapFont::drawTextCentered(g, "SET", setBtn.x + setBtn.width / 2, setBtn.y + 8, 2, 241, 245, 249);
    } else {
        // TV/Desktop header pills in reserved right slot of row 2
        std::string keyUpper(kitfs::textEncodingKey(selectedFsEncoding_));
        std::transform(keyUpper.begin(), keyUpper.end(), keyUpper.begin(), [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        });
        const kit2d::Rect encBtn { uiW - 294, 46, 146, 28 };
        g.setColor(20, 32, 54, 238);
        g.fillRect(encBtn);
        g.setColor(selectedFsEncoding_ == kitfs::TextEncoding::Auto ? 52 : 56,
                   selectedFsEncoding_ == kitfs::TextEncoding::Auto ? 74 : 189,
                   selectedFsEncoding_ == kitfs::TextEncoding::Auto ? 108 : 248,
                   255);
        g.drawRect(encBtn);
        BitmapFont::drawTextCentered(
            g, "ENC:" + keyUpper, encBtn.x + encBtn.width / 2, encBtn.y + 7, 2, 241, 245, 249
        );

        const kit2d::Rect setBtn { uiW - 140, 46, 120, 28 };
        g.setColor(20, 32, 54, 238);
        g.fillRect(setBtn);
        g.setColor(56, 189, 248, 255);
        g.drawRect(setBtn);
        BitmapFont::drawTextCentered(
            g, "MENU [M]", setBtn.x + setBtn.width / 2, setBtn.y + 7, 2, 241, 245, 249
        );
    }
}

void FileBlastApp::renderAddSourceModal(kit2d::Graphics& g, int uiW, int uiH) {
    g.setColor(4, 8, 16, 210);
    g.fillRect({ 0, 0, uiW, uiH });

    const auto& proto = kSourceProtos[static_cast<std::size_t>(addSourceModal_.protocolIndex)];
    const int fieldRows = proto.isRemote ? (proto.isSmb ? 8 : 7) : 3;
    const int mw = std::min(780, uiW - 24);
    const int rowPitch = (uiW < 600) ? 40 : 44;
    const int baseH = 148 + fieldRows * rowPitch;
    const int mh = addSourceModal_.oskOpen ? (baseH + 178) : baseH;
    const int mx = (uiW - mw) / 2;
    const int my = std::max(12, (uiH - mh) / 2);
    const int labelW = (uiW < 600) ? 116 : 196;
    const int maxValChars = std::max(14, (mw - labelW - 36) / 12);

    drawPanel(g, { mx, my, mw, mh }, true);
    BitmapFont::drawText(g, "ADD STORAGE SOURCE", mx + 18, my + 16, 2, 56, 189, 248);
    BitmapFont::drawText(
        g,
        kitfs::ui::truncateUtf8(
            isPhoneLayout()
                ? "TAP FIELDS TO EDIT  |  BLANK USER = GUEST"
                : "TYPE OR PRESS OK FOR KEYBOARD  |  BLANK USER = GUEST",
            static_cast<std::size_t>(std::max(24, (mw - 36) / 12))
        ),
        mx + 18,
        my + 44,
        2,
        148,
        163,
        184
    );

    auto drawField = [&](int fy, const char* name, const std::string& val, bool isPlaceholder,
                         AddSourceModalState::Field field) {
        const bool focused = !addSourceModal_.oskOpen && addSourceModal_.focusedField == field;
        BitmapFont::drawText(g, name, mx + 18, fy + 10, 2, 176, 196, 222);
        const kit2d::Rect box { mx + labelW, fy, mw - labelW - 18, rowPitch - 6 };
        drawPanel(g, box, focused);
        std::string display = val;
        if (focused && field != AddSourceModalState::Field::Protocol &&
            field != AddSourceModalState::Field::SaveCredentials &&
            field != AddSourceModalState::Field::FilenameEncoding) {
            display = isPlaceholder ? "_" : (display + "_");
        }
        const std::uint8_t c = (isPlaceholder && !focused) ? 128 : 241;
        BitmapFont::drawText(
            g,
            kitfs::ui::truncateUtf8(display, static_cast<std::size_t>(maxValChars)),
            box.x + 10,
            box.y + 10,
            2,
            c,
            c,
            c
        );
    };

    int fy = my + 74;
    drawField(fy, "PROTOCOL", std::string("< ") + proto.displayName + " >", false, AddSourceModalState::Field::Protocol);
    fy += rowPitch;
    drawField(fy, "LABEL", addSourceModal_.label.empty() ? "HOME NAS" : addSourceModal_.label,
        addSourceModal_.label.empty(), AddSourceModalState::Field::Label);
    fy += rowPitch;
    drawField(fy, proto.isSmb ? "HOST/SHR" : (proto.isRemote ? "HOST/DIR" : "PATH"),
        addSourceModal_.location.empty() ? proto.placeholder : addSourceModal_.location,
        addSourceModal_.location.empty(), AddSourceModalState::Field::Location);
    fy += rowPitch;

    if (proto.isRemote) {
        drawField(fy, "USER", addSourceModal_.username.empty() ? "(GUEST)" : addSourceModal_.username,
            addSourceModal_.username.empty(), AddSourceModalState::Field::Username);
        fy += rowPitch;
        const std::string masked(addSourceModal_.password.size(), '*');
        drawField(fy, "PASS", masked.empty() ? "(OPT)" : masked, masked.empty(), AddSourceModalState::Field::Password);
        fy += rowPitch;
        if (proto.isSmb) {
            drawField(fy, "DOMAIN", addSourceModal_.domain.empty() ? "(OPT)" : addSourceModal_.domain,
                addSourceModal_.domain.empty(), AddSourceModalState::Field::Domain);
            fy += rowPitch;
        }
        drawField(
            fy,
            "SAVE",
            addSourceModal_.saveCredentials ? "[ON] AUTO-RECONNECT" : "[OFF] SESSION",
            false,
            AddSourceModalState::Field::SaveCredentials
        );
        fy += rowPitch;
        std::string encVal;
        if (addSourceModal_.filenameEncodingIndex == 0) {
            encVal = "< DEFAULT (" + std::string(kitfs::textEncodingKey(selectedFsEncoding_)) + ") >";
        } else {
            const auto& encs = kitfs::supportedTextEncodings();
            const std::size_t idx = static_cast<std::size_t>(addSourceModal_.filenameEncodingIndex - 1);
            encVal = "< " + std::string(kitfs::textEncodingDisplayName(
                idx < encs.size() ? encs[idx].encoding : kitfs::TextEncoding::Auto
            )) + " >";
        }
        drawField(fy, "ENCODING", encVal, false, AddSourceModalState::Field::FilenameEncoding);
        fy += rowPitch;
    }

    const int btnY = fy + 8;
    const int btnW = (mw - 52) / 2;
    const bool subFocus = !addSourceModal_.oskOpen && addSourceModal_.focusedField == AddSourceModalState::Field::Submit;
    const bool canFocus = !addSourceModal_.oskOpen && addSourceModal_.focusedField == AddSourceModalState::Field::Cancel;
    drawPanel(g, { mx + 18, btnY, btnW, 42 }, subFocus, subFocus);
    BitmapFont::drawTextCentered(g, "ADD & OPEN", mx + 18 + btnW / 2, btnY + 14, 2, 241, 245, 249);
    drawPanel(g, { mx + 34 + btnW, btnY, btnW, 42 }, canFocus);
    BitmapFont::drawTextCentered(g, "CANCEL", mx + 34 + btnW + btnW / 2, btnY + 14, 2, 241, 245, 249);

    if (addSourceModal_.oskOpen) {
        const auto& rows = kitfs::ui::BrowserController::oskRows(addSourceModal_.oskUpper);
        const int oskY = btnY + 52;
        constexpr int keyH = 28;
        constexpr int keyGap = 4;
        for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
            const auto& rowStr = rows[static_cast<std::size_t>(r)];
            const int cols = static_cast<int>(rowStr.size());
            const int keyW = (mw - 36 - keyGap * (cols - 1)) / cols;
            for (int c = 0; c < cols; ++c) {
                const bool kf = (addSourceModal_.oskRow == r && addSourceModal_.oskCol == c);
                const kit2d::Rect kr { mx + 18 + c * (keyW + keyGap), oskY + r * (keyH + keyGap), keyW, keyH };
                drawPanel(g, kr, kf, kf);
                BitmapFont::drawTextCentered(
                    g, std::string(1, rowStr[static_cast<std::size_t>(c)]), kr.x + kr.width / 2, kr.y + 7, 2, 241, 245, 249
                );
            }
        }
        constexpr std::array<const char*, 4> utils { "SHIFT", "SPACE", "BKSP", "DONE" };
        const int utilRow = static_cast<int>(rows.size());
        const int utilW = (mw - 36 - keyGap * 3) / 4;
        const int utilY = oskY + utilRow * (keyH + keyGap);
        for (int c = 0; c < 4; ++c) {
            const bool kf = (addSourceModal_.oskRow == utilRow && addSourceModal_.oskCol == c);
            const kit2d::Rect kr { mx + 18 + c * (utilW + keyGap), utilY, utilW, keyH };
            drawPanel(g, kr, kf, kf);
            BitmapFont::drawTextCentered(g, utils[static_cast<std::size_t>(c)], kr.x + kr.width / 2, utilY + 7, 2, 241, 245, 249);
        }
    }
}

void FileBlastApp::renderPreviewModal(kit2d::Graphics& g, int uiW, int uiH) {
    if (!previewData_) return;
    g.setColor(4, 8, 16, 210);
    g.fillRect({ 0, 0, uiW, uiH });

    const auto& p = *previewData_;
    const int mw = std::min(880, uiW - 28);
    const int mh = p.isTextPreview
        ? std::min(620, uiH - 48)
        : std::min(340, uiH - 64);
    const int mx = (uiW - mw) / 2;
    const int my = (uiH - mh) / 2;
    const int maxChars = std::max(24, (mw - 40) / 12);

    drawPanel(g, { mx, my, mw, mh }, true);

    const std::string badge(kitfs::protocolBadge(p.protocol));
    const int badgeW = BitmapFont::measureWidth(badge, 2) + 16;
    g.setColor(37, 99, 235, 255);
    g.fillRect({ mx + 18, my + 16, badgeW, 26 });
    BitmapFont::drawText(g, badge, mx + 26, my + 22, 2, 241, 245, 249);

    BitmapFont::drawText(
        g,
        kitfs::ui::truncateUtf8(p.displayName, static_cast<std::size_t>(std::max(14, maxChars - 8))),
        mx + 28 + badgeW,
        my + 22,
        2,
        241,
        245,
        249
    );

    const std::string meta = p.category + "  |  " + p.formattedSize + "  |  " + p.modifiedText;
    BitmapFont::drawText(
        g,
        kitfs::ui::truncateUtf8(meta, static_cast<std::size_t>(maxChars)),
        mx + 18,
        my + 52,
        2,
        148,
        163,
        184
    );

    if (p.isTextPreview) {
        const kit2d::Rect box { mx + 18, my + 82, mw - 36, mh - 154 };
        g.setColor(10, 16, 28, 255);
        g.fillRect(box);
        g.setColor(42, 62, 92, 255);
        g.drawRect(box);

        constexpr int lineH = 22;
        const int fitLines = std::max(1, (box.height - 16) / lineH);
        const int lineChars = std::max(20, (box.width - 20) / 12);
        const int start = std::clamp(previewState_.scrollLine, 0, std::max(0, static_cast<int>(p.textLines.size()) - 1));
        for (int i = 0; i < fitLines && (start + i) < static_cast<int>(p.textLines.size()); ++i) {
            BitmapFont::drawText(
                g,
                kitfs::ui::truncateUtf8(p.textLines[static_cast<std::size_t>(start + i)], static_cast<std::size_t>(lineChars)),
                box.x + 10,
                box.y + 10 + i * lineH,
                2,
                226,
                232,
                240
            );
        }
    } else {
        const kit2d::Rect box { mx + 18, my + 86, mw - 36, mh - 160 };
        g.setColor(10, 16, 28, 255);
        g.fillRect(box);
        g.setColor(42, 62, 92, 255);
        g.drawRect(box);

        BitmapFont::drawText(g, "PATH:", box.x + 14, box.y + 18, 2, 148, 163, 184);
        BitmapFont::drawText(
            g,
            kitfs::ui::truncateUtf8(p.displayPath, static_cast<std::size_t>(std::max(18, (box.width - 28) / 12))),
            box.x + 14,
            box.y + 42,
            2,
            241,
            245,
            249
        );
        BitmapFont::drawText(
            g,
            "SIZE: " + p.formattedSize + " (" + std::to_string(p.sizeBytes) + " BYTES)",
            box.x + 14,
            box.y + 78,
            2,
            176,
            196,
            222
        );
        if (!p.previewError.empty()) {
            BitmapFont::drawText(
                g,
                kitfs::ui::truncateUtf8("NOTE: " + p.previewError, static_cast<std::size_t>(maxChars - 2)),
                box.x + 14,
                box.y + 112,
                2,
                248,
                113,
                113
            );
        }
    }

    const int btnY = my + mh - 58;
    const int gap = 10;
    const int btnW = (mw - 36 - gap * 2) / 3;
    const std::array<const char*, 3> labels = p.isArchivePreview
        ? std::array<const char*, 3> { "EXTRACT", "EXTRACT AUTO", "CLOSE" }
        : std::array<const char*, 3> { "OPEN WITH", "COPY PATH", "CLOSE" };
    for (int i = 0; i < 3; ++i) {
        const bool focused = (previewState_.focusedButton == i);
        const kit2d::Rect br { mx + 18 + i * (btnW + gap), btnY, btnW, 42 };
        drawPanel(g, br, focused, focused);
        BitmapFont::drawTextCentered(
            g, labels[static_cast<std::size_t>(i)], br.x + br.width / 2, br.y + 14, 2, 241, 245, 249
        );
    }
}

void FileBlastApp::renderSettingsModal(kit2d::Graphics& g, int uiW, int uiH) {
    g.setColor(4, 8, 16, 210);
    g.fillRect({ 0, 0, uiW, uiH });

    constexpr int kRows = 4;
    const int mw = std::min(680, uiW - 28);
    const int rowH = 54;
    const int mh = 116 + kRows * (rowH + 10);
    const int mx = (uiW - mw) / 2;
    const int my = (uiH - mh) / 2;

    drawPanel(g, { mx, my, mw, mh }, true);
    BitmapFont::drawText(g, "FILEBLAST SETTINGS", mx + 20, my + 20, 2, 56, 189, 248);
    BitmapFont::drawText(
        g,
        isPhoneLayout() ? "TAP A ROW TO CHANGE" : "LEFT/RIGHT OR OK TO CHANGE   |   BACK TO CLOSE",
        mx + 20,
        my + 48,
        2,
        148,
        163,
        184
    );

    struct Row {
        std::string title;
        std::string value;
    };
    const std::array<Row, kRows> rows { {
        { "LAYOUT", std::string("< ") + std::string(core::layoutPreferenceDisplayName(layoutPref_)) + " >" },
        { "ENCODING", std::string("< ") + std::string(kitfs::textEncodingDisplayName(selectedFsEncoding_)) + " >" },
        { "HIDDEN FILES", showHiddenFiles_ ? "[ SHOWN ]" : "[ HIDDEN ]" },
        { "DONE", "CLOSE" },
    } };

    const int maxValChars = std::max(14, (mw - 200) / 12);
    for (int i = 0; i < kRows; ++i) {
        const int ry = my + 78 + i * (rowH + 10);
        const bool focused = (settingsIndex_ == i);
        drawPanel(g, { mx + 18, ry, mw - 36, rowH }, focused, focused);
        BitmapFont::drawText(g, rows[static_cast<std::size_t>(i)].title, mx + 32, ry + 19, 2, 241, 245, 249);
        const std::string val = kitfs::ui::truncateUtf8(
            rows[static_cast<std::size_t>(i)].value,
            static_cast<std::size_t>(maxValChars)
        );
        const int vw = BitmapFont::measureWidth(val, 2);
        BitmapFont::drawText(g, val, mx + mw - 32 - vw, ry + 19, 2, 241, 245, 249);
    }
}

} // namespace fileblast::ui
