#include "platform/SdlPlatform.hpp"
#include "platform/Kit2dSdlBackend.hpp"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include <cctype>

namespace fileblast::platform {
namespace {

char translateTextKey(SDL_Keycode key, SDL_Keymod mod) noexcept {
    const bool shift = (mod & SDL_KMOD_SHIFT) != 0;
    if (key >= SDLK_A && key <= SDLK_Z) {
        const char base = static_cast<char>('a' + (key - SDLK_A));
        return shift ? static_cast<char>(std::toupper(static_cast<unsigned char>(base))) : base;
    }
    if (key >= SDLK_0 && key <= SDLK_9) {
        static constexpr char kShifted[10] = { ')', '!', '@', '#', '$', '%', '^', '&', '*', '(' };
        const int idx = static_cast<int>(key - SDLK_0);
        return shift ? kShifted[idx] : static_cast<char>('0' + idx);
    }
    switch (key) {
    case SDLK_SPACE: return ' ';
    case SDLK_MINUS: return shift ? '_' : '-';
    case SDLK_EQUALS: return shift ? '+' : '=';
    case SDLK_LEFTBRACKET: return shift ? '{' : '[';
    case SDLK_RIGHTBRACKET: return shift ? '}' : ']';
    case SDLK_BACKSLASH: return shift ? '|' : '\\';
    case SDLK_SEMICOLON: return shift ? ':' : ';';
    case SDLK_APOSTROPHE: return shift ? '"' : '\'';
    case SDLK_GRAVE: return shift ? '~' : '`';
    case SDLK_COMMA: return shift ? '<' : ',';
    case SDLK_PERIOD: return shift ? '>' : '.';
    case SDLK_SLASH: return shift ? '?' : '/';
    default: return '\0';
    }
}

UiCommand commandForKey(SDL_Keycode key) noexcept {
    switch (key) {
    case SDLK_UP: return UiCommand::Up;
    case SDLK_DOWN: return UiCommand::Down;
    case SDLK_LEFT: return UiCommand::Left;
    case SDLK_RIGHT: return UiCommand::Right;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_SELECT:
    case SDLK_SPACE:
        return UiCommand::Confirm;
    case SDLK_ESCAPE:
    case SDLK_BACKSPACE:
    case SDLK_AC_BACK:
        return UiCommand::Back;
    case SDLK_M:
    case SDLK_TAB:
        return UiCommand::Settings;
    case SDLK_E:
        return UiCommand::CycleEncoding;
    case SDLK_H:
        return UiCommand::ToggleHidden;
    case SDLK_F:
        return UiCommand::ToggleFullscreen;
    default:
        return UiCommand::None;
    }
}

} // namespace

DeviceFormFactor detectPlatformFormFactor() noexcept {
#if defined(__APPLE__) && defined(TARGET_OS_TV) && TARGET_OS_TV
    return DeviceFormFactor::Tv;
#elif defined(__APPLE__) && defined(TARGET_OS_IOS) && TARGET_OS_IOS
    return DeviceFormFactor::Phone;
#elif defined(__ANDROID__)
    return SDL_IsAndroidTV() ? DeviceFormFactor::Tv : DeviceFormFactor::Phone;
#else
    return DeviceFormFactor::Auto;
#endif
}

SdlPlatform::SdlPlatform() = default;

SdlPlatform::~SdlPlatform() {
    shutdown();
}

bool SdlPlatform::initialize(const PlatformConfig& config, std::string* errorOut) {
    shutdown();

    try {
        kit_ = std::make_unique<kit2d::Kit>(
            kit2d::Flags::INIT_VIDEO |
            kit2d::Flags::INIT_GAMECONTROLLER |
            kit2d::Flags::INIT_EVENTS
        );

        std::uint32_t winFlags = kit2d::Flags::WINDOW_ALLOW_HIGHDPI;
        if (config.hidden) {
            winFlags |= kit2d::Flags::WINDOW_HIDDEN;
        } else if (config.fullscreen) {
            winFlags |= kit2d::Flags::WINDOW_FULLSCREEN_DESKTOP;
            isFullscreen_ = true;
        } else {
            winFlags |= kit2d::Flags::WINDOW_RESIZABLE;
        }

        window_ = std::make_unique<kit2d::Window>(
            config.windowTitle.c_str(),
            kit2d::Flags::WINDOWPOS_CENTERED,
            kit2d::Flags::WINDOWPOS_CENTERED,
            config.width,
            config.height,
            winFlags
        );
    } catch (const std::exception& ex) {
        if (errorOut) *errorOut = ex.what();
        shutdown();
        return false;
    }

    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetJoysticks(&count)) {
        for (int i = 0; i < count; ++i) {
            if (SDL_IsGamepad(ids[i])) {
                if (SDL_Gamepad* pad = SDL_OpenGamepad(ids[i])) {
                    gamepads_[ids[i]] = pad;
                }
            }
        }
        SDL_free(ids);
    }
    return true;
}

void SdlPlatform::shutdown() {
    for (auto& [id, pad] : gamepads_) {
        if (pad) SDL_CloseGamepad(pad);
    }
    gamepads_.clear();
    hasActiveFinger_ = false;
    mouseTouchHeld_ = false;
    window_.reset();
    kit_.reset();
    isFullscreen_ = false;
}

FrameEvents SdlPlatform::pollEvents(bool textEntryActive, bool simulateTouchWithMouse) {
    FrameEvents out;
    SDL_Event ev {};

    auto toRenderCoords = [&](float wx, float wy) -> std::pair<float, float> {
        float rx = wx;
        float ry = wy;
        if (SDL_Renderer* r = sdlRenderer()) {
            SDL_RenderCoordinatesFromWindow(r, wx, wy, &rx, &ry);
        }
        return { rx, ry };
    };

    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            out.quitRequested = true;
            break;

        case SDL_EVENT_GAMEPAD_ADDED:
            if (gamepads_.find(ev.gdevice.which) == gamepads_.end()) {
                if (SDL_Gamepad* pad = SDL_OpenGamepad(ev.gdevice.which)) {
                    gamepads_[ev.gdevice.which] = pad;
                }
            }
            break;

        case SDL_EVENT_GAMEPAD_REMOVED:
            if (auto it = gamepads_.find(ev.gdevice.which); it != gamepads_.end()) {
                if (it->second) SDL_CloseGamepad(it->second);
                gamepads_.erase(it);
            }
            break;

        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            switch (ev.gbutton.button) {
            case SDL_GAMEPAD_BUTTON_DPAD_UP: out.commands.push_back(UiCommand::Up); break;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN: out.commands.push_back(UiCommand::Down); break;
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT: out.commands.push_back(UiCommand::Left); break;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: out.commands.push_back(UiCommand::Right); break;
            case SDL_GAMEPAD_BUTTON_SOUTH: out.commands.push_back(UiCommand::Confirm); break;
            case SDL_GAMEPAD_BUTTON_EAST: out.commands.push_back(UiCommand::Back); break;
            case SDL_GAMEPAD_BUTTON_START: out.commands.push_back(UiCommand::Settings); break;
            case SDL_GAMEPAD_BUTTON_WEST: out.commands.push_back(UiCommand::ToggleHidden); break;
            case SDL_GAMEPAD_BUTTON_NORTH:
            case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
                out.commands.push_back(UiCommand::CycleEncoding);
                break;
            default: break;
            }
            break;

        case SDL_EVENT_KEY_DOWN:
            if (textEntryActive) {
                if (ev.key.key == SDLK_BACKSPACE) {
                    out.backspacePressed = true;
                    break;
                }
                if (ev.key.key == SDLK_TAB && !ev.key.repeat) {
                    out.commands.push_back(UiCommand::Down);
                    break;
                }
                if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER ||
                    ev.key.key == SDLK_ESCAPE ||
                    ev.key.key == SDLK_UP || ev.key.key == SDLK_DOWN ||
                    ev.key.key == SDLK_LEFT || ev.key.key == SDLK_RIGHT) {
                    if (!ev.key.repeat) {
                        const UiCommand cmd = commandForKey(ev.key.key);
                        if (cmd != UiCommand::None) out.commands.push_back(cmd);
                    }
                    break;
                }
                if ((ev.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) == 0) {
                    const char ch = translateTextKey(ev.key.key, ev.key.mod);
                    if (ch != '\0') out.typedChars.push_back(ch);
                }
                break;
            }

            if (ev.key.repeat &&
                ev.key.key != SDLK_UP && ev.key.key != SDLK_DOWN) {
                break;
            }
            if (const UiCommand cmd = commandForKey(ev.key.key); cmd != UiCommand::None) {
                out.commands.push_back(cmd);
            }
            break;

        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            if (ev.button.which == SDL_TOUCH_MOUSEID) break;
            const auto [rx, ry] = toRenderCoords(ev.button.x, ev.button.y);
            if (simulateTouchWithMouse && ev.button.button == SDL_BUTTON_LEFT) {
                mouseTouchHeld_ = true;
                out.touchEvents.push_back({ TouchEventPhase::Down, rx, ry });
            } else if (ev.button.button == SDL_BUTTON_LEFT || ev.button.button == SDL_BUTTON_RIGHT) {
                out.pointerEvents.push_back({
                    rx,
                    ry,
                    ev.button.button == SDL_BUTTON_LEFT,
                    ev.button.button == SDL_BUTTON_RIGHT,
                    0
                });
            }
            break;
        }

        case SDL_EVENT_MOUSE_MOTION:
            if (ev.motion.which == SDL_TOUCH_MOUSEID) break;
            if (simulateTouchWithMouse && mouseTouchHeld_) {
                const auto [rx, ry] = toRenderCoords(ev.motion.x, ev.motion.y);
                out.touchEvents.push_back({ TouchEventPhase::Move, rx, ry });
            }
            break;

        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (ev.button.which == SDL_TOUCH_MOUSEID) break;
            if (mouseTouchHeld_ && ev.button.button == SDL_BUTTON_LEFT) {
                mouseTouchHeld_ = false;
                const auto [rx, ry] = toRenderCoords(ev.button.x, ev.button.y);
                out.touchEvents.push_back({ TouchEventPhase::Up, rx, ry });
            }
            break;

        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED: {
            const auto winSz = windowSize();
            const float wx = ev.tfinger.x * static_cast<float>(winSz.x > 0 ? winSz.x : 480);
            const float wy = ev.tfinger.y * static_cast<float>(winSz.y > 0 ? winSz.y : 860);
            const auto [fx, fy] = toRenderCoords(wx, wy);
            if (ev.type == SDL_EVENT_FINGER_DOWN) {
                if (!hasActiveFinger_) {
                    hasActiveFinger_ = true;
                    activeFingerId_ = ev.tfinger.fingerID;
                    out.touchEvents.push_back({ TouchEventPhase::Down, fx, fy });
                }
            } else if (hasActiveFinger_ && ev.tfinger.fingerID == activeFingerId_) {
                if (ev.type == SDL_EVENT_FINGER_MOTION) {
                    out.touchEvents.push_back({ TouchEventPhase::Move, fx, fy });
                } else {
                    const auto phase = (ev.type == SDL_EVENT_FINGER_CANCELED)
                        ? TouchEventPhase::Cancel
                        : TouchEventPhase::Up;
                    hasActiveFinger_ = false;
                    out.touchEvents.push_back({ phase, fx, fy });
                }
            }
            break;
        }

        case SDL_EVENT_MOUSE_WHEEL:
            if (ev.wheel.y != 0.0f) {
                out.pointerEvents.push_back({
                    0.0f, 0.0f, false, false, ev.wheel.y > 0.0f ? 1 : -1
                });
            }
            break;

        default:
            break;
        }
    }

    return out;
}

void SdlPlatform::toggleFullscreen() {
    SDL_Window* win = sdlWindow();
    if (!win) return;
    isFullscreen_ = !isFullscreen_;
    SDL_SetWindowFullscreen(win, isFullscreen_);
}

kit2d::Point SdlPlatform::windowSize() const {
    if (SDL_Window* win = sdlWindow()) {
        int w = 0;
        int h = 0;
        if (SDL_GetWindowSize(win, &w, &h) && w > 0 && h > 0) {
            return { w, h };
        }
    }
    return outputSize();
}

kit2d::Point SdlPlatform::outputSize() const {
    if (SDL_Renderer* r = sdlRenderer()) {
        int w = 0;
        int h = 0;
        if (SDL_GetCurrentRenderOutputSize(r, &w, &h) && w > 0 && h > 0) {
            return { w, h };
        }
    }
    return { 1280, 720 };
}

SDL_Renderer* SdlPlatform::sdlRenderer() const noexcept {
    return Kit2dSdlBridge::activeRenderer();
}

SDL_Window* SdlPlatform::sdlWindow() const noexcept {
    return Kit2dSdlBridge::activeWindow();
}

} // namespace fileblast::platform
