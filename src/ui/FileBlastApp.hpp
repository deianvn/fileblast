#pragma once

#include "core/FileBlastConfig.hpp"
#include "core/FilePreview.hpp"
#include "core/LocalHttpStreamServer.hpp"
#include "platform/AppPlatform.hpp"

#include <kit2d/scene/Viewport.hpp>
#include <kit2d/sprite/SpriteBatch.hpp>
#include <kitfs/kitfs.hpp>
#include <kitfs/ui/ui.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fileblast::ui {

enum class ActiveModal : std::uint8_t {
    None = 0,
    AddSource,
    FilePreview,
    Settings,
};

struct LaunchOptions {
    std::filesystem::path dataDirOverride;
    std::string initialPathOrUri;
    std::string initialFilenameEncoding; // e.g. "cp1251", "cp1253", "auto"
    std::optional<core::LayoutPreference> layoutOverride;
    std::optional<bool> showHiddenOverride;
    std::vector<std::pair<std::string, std::string>> initialMounts; // (label, uri)
    int windowWidthOverride { 0 };
    int windowHeightOverride { 0 };
    bool fullscreen { false };
    bool hidden { false };
    int headlessFrames { 0 };
};

class FileBlastApp {
public:
    FileBlastApp();
    ~FileBlastApp();

    bool initialize(const LaunchOptions& options, std::string* errorOut = nullptr);
    int run();
    void shutdown();

    // Accessors & test helpers
    kitfs::FileSystem& fileSystem() noexcept { return fileSystem_; }
    core::FileBlastConfig& config() noexcept { return *config_; }
    kitfs::ui::BrowserView* browserView() noexcept { return browserView_.get(); }
    kitfs::ui::BrowserController* browserController() noexcept;

    ActiveModal activeModal() const noexcept { return activeModal_; }
    bool isPhoneLayout() const noexcept;
    core::LayoutPreference layoutPreference() const noexcept { return layoutPref_; }
    kitfs::TextEncoding filenameEncoding() const noexcept { return selectedFsEncoding_; }
    bool showHiddenFiles() const noexcept { return showHiddenFiles_; }
    const std::string& statusBanner() const noexcept { return statusBanner_; }
    const std::optional<core::FilePreviewData>& activePreview() const noexcept { return previewData_; }

    void setLayoutPreference(core::LayoutPreference pref);
    void setFilenameEncoding(kitfs::TextEncoding encoding);
    void setShowHiddenFiles(bool show);
    void openFilePreview(const kitfs::Resource& resource);
    bool openVideoInMovieBlast(const kitfs::Resource& resource);
    bool openResourceExternally(
        const kitfs::Resource& resource,
        bool forceChooser,
        std::optional<std::uint64_t> knownSize = std::nullopt
    );
    void openResourceWithChooser(
        const kitfs::Resource& resource,
        std::optional<std::uint64_t> knownSize = std::nullopt
    );
    void openSettingsModal();
    void openAddSourceModal();

    // Test hooks for verifying MovieBlast handoff, direct open, and Open With without spawning external GUI apps.
    using MovieBlastLauncherFn = std::function<bool(const platform::MovieBlastLaunchRequest&)>;
    using ExternalLocalOpenerFn = std::function<bool(const std::filesystem::path&, const std::string&, const std::string&, bool)>;
    using ExternalStreamOpenerFn = std::function<bool(const std::string&, const std::string&, const std::string&, bool)>;
    void setMovieBlastLauncherForTest(MovieBlastLauncherFn fn) { movieBlastLauncherOverride_ = std::move(fn); }
    void setExternalOpenersForTest(ExternalLocalOpenerFn localFn, ExternalStreamOpenerFn streamFn) {
        externalLocalOpenerOverride_ = std::move(localFn);
        externalStreamOpenerOverride_ = std::move(streamFn);
    }

    void dispatchCommand(platform::UiCommand cmd);
    void dispatchTouch(platform::TouchEventPhase phase, float x, float y, bool fromMouse = false);
    void dispatchPointer(const platform::PointerEvent& ptr);
    void dispatchTextChar(char ch);
    void dispatchBackspace();
    void tickFrame(float dtSeconds);
    void renderSingleFrame();

private:
    struct AddSourceModalState {
        enum class Field : int {
            Protocol = 0,
            Label = 1,
            Location = 2,
            Username = 3,
            Password = 4,
            Domain = 5,
            SaveCredentials = 6,
            FilenameEncoding = 7,
            Submit = 8,
            Cancel = 9,
            Advanced = 10,
        };

        bool open { false };
        int protocolIndex { 0 }; // 0=smb, 1=smbs, 2=webdavs, 3=webdav, 4=ftp, 5=ftps, 6=file
        std::string label;
        std::string location;
        std::string username;
        std::string password;
        std::string domain;
        bool saveCredentials { true };
        bool advancedOpen { false };
        int filenameEncodingIndex { 0 }; // 0=App Default, 1..N=supportedTextEncodings()
        Field focusedField { Field::Location };
        bool oskOpen { false };
        int oskRow { 1 };
        int oskCol { 0 };
        bool oskUpper { false };
    };

    struct AddSourceLayout {
        kit2d::Rect panel;
        std::vector<std::pair<AddSourceModalState::Field, kit2d::Rect>> fields;
        int labelWidth;
        int keyboardY;
    };

    struct PreviewModalState {
        int scrollLine { 0 };
        int focusedButton { 0 }; // 0=Open External, 1=Copy Path, 2=Close
        bool touchDragging { false };
        float touchStartY { 0.0f };
        float touchLastY { 0.0f };
        float dragAccumY { 0.0f };
    };

    void configureDefaultMounts();
    void applyEffectiveLayoutMode();
    kit2d::Point computeLogicalUiSize() const;
    bool isTextEntryActive() const noexcept;
    void cycleFilenameEncoding(int delta);
    void cycleLayoutPreference(int delta);
    void handleFileOpened(kitfs::Resource resource);
    std::optional<std::uint64_t> findCachedFileSize(const kitfs::Resource& resource) const;
    void openPreviewExternally();

    std::vector<AddSourceModalState::Field> visibleAddSourceFields() const;
    AddSourceLayout computeAddSourceLayout(int width, int height) const;
    std::string* activeAddSourceTextBuffer();
    void handleAddSourceCommand(platform::UiCommand cmd);
    void handleAddSourceOskCommand(platform::UiCommand cmd);
    void handleAddSourceTap(float wx, float wy, bool openOskOnFieldTap);
    void submitAddSourceModal();

    void handlePreviewCommand(platform::UiCommand cmd);
    void handlePreviewTap(float wx, float wy);
    void handleSettingsCommand(platform::UiCommand cmd);
    void handleSettingsTap(float wx, float wy);

    void renderFrame();
    void renderBrowser(kit2d::Graphics& g, int uiW, int uiH);
    void renderAddSourceModal(kit2d::Graphics& g, int uiW, int uiH);
    void renderPreviewModal(kit2d::Graphics& g, int uiW, int uiH);
    void renderSettingsModal(kit2d::Graphics& g, int uiW, int uiH);

    LaunchOptions options_ {};
    kit2d::DeviceFormFactor detectedFormFactor_ { kit2d::DeviceFormFactor::Desktop };
    platform::AppPlatform platform_;
    kit2d::Viewport uiViewport_ { 1280.0f, 720.0f, kit2d::Viewport::Fit };
    kit2d::SpriteBatch spriteBatch_ { 2048 };
    int logicalW_ { 1280 };
    int logicalH_ { 720 };

    kitfs::FileSystem fileSystem_;
    std::unique_ptr<core::FileBlastConfig> config_;
    std::unique_ptr<kitfs::ui::BrowserView> browserView_;
    std::vector<kitfs::MaterializedFile> runFiles_;
    std::future<kitfs::Result<kitfs::MaterializedFile>> pendingRunFile_;
    std::string pendingRunTitle_;

    core::LayoutPreference layoutPref_ { core::LayoutPreference::Auto };
    kitfs::TextEncoding selectedFsEncoding_ { kitfs::TextEncoding::Auto };
    bool showHiddenFiles_ { false };

    ActiveModal activeModal_ { ActiveModal::None };
    AddSourceModalState addSourceModal_ {};
    std::optional<core::FilePreviewData> previewData_;
    std::optional<kitfs::Resource> previewResource_;
    core::LocalHttpStreamServer streamServer_;
    PreviewModalState previewState_ {};
    int settingsIndex_ { 0 }; // 0=Layout Mode, 1=Filename Encoding, 2=Show Hidden Files, 3=Close

    std::string statusBanner_;
    float statusBannerTimer_ { 0.0f };
    bool isBackgrounded_ { false };
    bool running_ { false };

    MovieBlastLauncherFn movieBlastLauncherOverride_;
    ExternalLocalOpenerFn externalLocalOpenerOverride_;
    ExternalStreamOpenerFn externalStreamOpenerOverride_;
};

} // namespace fileblast::ui
