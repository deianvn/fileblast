#pragma once

#include <kit2d/core.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace fileblast::platform {

using TouchEventPhase = kit2d::TouchPhase;
using PointerEvent = kit2d::PointerEvent;
using PlatformConfig = kit2d::WindowConfig;

enum class UiCommand : std::uint8_t {
    None = 0,
    Up,
    Down,
    Left,
    Right,
    Confirm,
    Back,
    Settings,
    CycleEncoding,
    ToggleHidden,
    ToggleFullscreen,
};

struct FrameEvents {
    kit2d::EventFrame input;
    kit2d::TextInput text;
    std::vector<UiCommand> commands;
};

// Direct handoff payload sent exclusively to MovieBlast when opening a video file.
// Credentials are never exposed to third-party "Open With" apps or desktop process argv.
struct MovieBlastLaunchRequest {
    std::string mediaUri;
    std::string fallbackStreamUrl;
    std::string displayTitle;
    std::string filenameEncoding;
    std::string credUsername;
    std::string credPassword;
    std::string credDomain;
    bool hasCredentials { false };
    bool saveCredentials { false };
};

class AppPlatform {
public:
    AppPlatform();
    ~AppPlatform();

    AppPlatform(const AppPlatform&) = delete;
    AppPlatform& operator=(const AppPlatform&) = delete;

    bool initialize(const PlatformConfig& config, std::string* errorOut = nullptr);
    void shutdown();

    // Phone layout uses mouse-emulated gestures for click and drag-scrolling.
    FrameEvents pollEvents(bool textEntryActive = false, bool simulateTouchWithMouse = false);

    void toggleFullscreen();
    bool openLocalFileExternally(
        const std::filesystem::path& localPath,
        const std::string& mimeType,
        const std::string& title,
        bool forceChooser = false
    ) const;
    bool openStreamUrlExternally(
        const std::string& url,
        const std::string& mimeType,
        const std::string& title,
        bool forceChooser = false
    ) const;
    bool launchMovieBlast(const MovieBlastLaunchRequest& request) const;
    bool canRunFile(const std::filesystem::path& path) const;
    bool runFile(const std::filesystem::path& path, const std::string& title) const;
    kit2d::Point windowSize() const;
    kit2d::Graphics& graphics() noexcept { return graphics_; }
private:
    std::unique_ptr<kit2d::Kit> kit_;
    std::unique_ptr<kit2d::Window> window_;
    kit2d::Graphics graphics_;
    bool isFullscreen_ { false };

};

} // namespace fileblast::platform
