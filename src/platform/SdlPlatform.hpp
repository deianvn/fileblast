#pragma once

#include <SDL3/SDL.h>
#include <kit2d/core.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fileblast::platform {

enum class DeviceFormFactor : std::uint8_t {
    Auto = 0, // Desktop / unknown: adapts dynamically to window aspect & touch
    Tv,       // Apple TV, Android TV, or forced TV mode
    Phone,    // iOS / Android phone, or forced Phone mode
};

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

struct PointerEvent {
    float x { 0.0f };
    float y { 0.0f };
    bool leftClick { false };
    bool rightClick { false };
    int scrollY { 0 };
};

enum class TouchEventPhase : std::uint8_t {
    Down = 0,
    Move,
    Up,
    Cancel,
};

struct TouchEvent {
    TouchEventPhase phase { TouchEventPhase::Down };
    float x { 0.0f };
    float y { 0.0f };
};

struct FrameEvents {
    bool quitRequested { false };
    bool enteredBackground { false };
    bool enteredForeground { false };
    bool renderReset { false };
    int verticalNavigation { 0 };
    std::vector<UiCommand> commands;
    std::vector<char> typedChars;
    bool backspacePressed { false };
    std::vector<PointerEvent> pointerEvents;
    std::vector<TouchEvent> touchEvents;
};

struct PlatformConfig {
    std::string windowTitle { "FileBlast" };
    int width { 1280 };
    int height { 720 };
    bool fullscreen { false };
    bool hidden { false };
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

DeviceFormFactor detectPlatformFormFactor() noexcept;

class SdlPlatform {
public:
    SdlPlatform();
    ~SdlPlatform();

    SdlPlatform(const SdlPlatform&) = delete;
    SdlPlatform& operator=(const SdlPlatform&) = delete;

    bool initialize(const PlatformConfig& config, std::string* errorOut = nullptr);
    void shutdown();

    // When simulateTouchWithMouse is true (Phone mode on desktop), left mouse button
    // press/drag/release emits TouchEvent Down/Move/Up so tap, drag-scroll, and hold-for-Actions
    // work natively with a mouse too!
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
    kit2d::Point outputSize() const;
    kit2d::Graphics& graphics() noexcept { return graphics_; }
    SDL_Renderer* sdlRenderer() const noexcept;
    SDL_Window* sdlWindow() const noexcept;

private:
    std::unique_ptr<kit2d::Kit> kit_;
    std::unique_ptr<kit2d::Window> window_;
    kit2d::Graphics graphics_;
    bool isFullscreen_ { false };

    std::unordered_map<SDL_JoystickID, SDL_Gamepad*> gamepads_;
    bool hasActiveFinger_ { false };
    SDL_FingerID activeFingerId_ { 0 };
    bool mouseTouchHeld_ { false };
};

} // namespace fileblast::platform
