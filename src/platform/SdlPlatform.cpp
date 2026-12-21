#include "platform/SdlPlatform.hpp"
#include "platform/Kit2dSdlBackend.hpp"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#elif defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <jni.h>
#endif

#if !defined(__ANDROID__) && !defined(_WIN32)
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <spawn.h>
#include <unistd.h>
#include <thread>
extern char** environ;
#endif

#include <kitfs/Uri.hpp>

#include <cctype>
#include <algorithm>

#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#endif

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
    return SDL_IsTV() ? DeviceFormFactor::Tv : DeviceFormFactor::Phone;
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

        case SDL_EVENT_WINDOW_FOCUS_LOST:
            if (hasActiveFinger_ || mouseTouchHeld_) {
                hasActiveFinger_ = false;
                mouseTouchHeld_ = false;
                out.touchEvents.push_back({ TouchEventPhase::Cancel, 0.0f, 0.0f });
            }
            break;

        case SDL_EVENT_WILL_ENTER_BACKGROUND:
        case SDL_EVENT_DID_ENTER_BACKGROUND:
            if (hasActiveFinger_ || mouseTouchHeld_) {
                hasActiveFinger_ = false;
                mouseTouchHeld_ = false;
                out.touchEvents.push_back({ TouchEventPhase::Cancel, 0.0f, 0.0f });
            }
            out.enteredBackground = true;
            break;

        case SDL_EVENT_WILL_ENTER_FOREGROUND:
        case SDL_EVENT_DID_ENTER_FOREGROUND:
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            hasActiveFinger_ = false;
            mouseTouchHeld_ = false;
            out.enteredForeground = true;
            break;

        case SDL_EVENT_RENDER_TARGETS_RESET:
        case SDL_EVENT_RENDER_DEVICE_RESET:
            out.renderReset = true;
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
                // Android TV remotes send OK/DPAD_CENTER as SDLK_SELECT and Back as SDLK_AC_BACK.
                if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER ||
                    ev.key.key == SDLK_SELECT || ev.key.key == SDLK_AC_BACK ||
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

            if (ev.key.repeat) {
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

    if (SDL_Window* window = sdlWindow(); window && (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS)) {
        const auto* keyboard = SDL_GetKeyboardState(nullptr);
        bool up = keyboard[SDL_SCANCODE_UP], down = keyboard[SDL_SCANCODE_DOWN];
        for (const auto& [id, pad] : gamepads_) {
            (void)id;
            up |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP) ||
                SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) < -18000;
            down |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) ||
                SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) > 18000;
        }
        out.verticalNavigation = up == down ? 0 : up ? -1 : 1;
    }
    return out;
}

bool SdlPlatform::canRunFile(const std::filesystem::path& path) const {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return false;
#if defined(__ANDROID__)
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return extension == ".apk";
#elif defined(_WIN32)
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return extension == ".exe" || extension == ".com" || extension == ".msi" || extension == ".bat" || extension == ".cmd";
#else
    return ::access(path.c_str(), X_OK) == 0;
#endif
}

bool SdlPlatform::runFile(const std::filesystem::path& path, const std::string& title) const {
    if (!canRunFile(path)) return false;
#if defined(__ANDROID__)
    return openLocalFileExternally(path, "application/vnd.android.package-archive", title, false);
#elif defined(_WIN32)
    (void)title;
    return reinterpret_cast<std::intptr_t>(ShellExecuteW(nullptr, L"open", path.c_str(), nullptr,
        path.parent_path().c_str(), SW_SHOWNORMAL)) > 32;
#else
    (void)title;
    std::string executable = path.string();
    char* arguments[] { executable.data(), nullptr };
    pid_t pid = 0;
    if (posix_spawn(&pid, executable.c_str(), nullptr, nullptr, arguments, environ) != 0) return false;
    std::thread([pid] { int status; while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {} }).detach();
    return true;
#endif
}

void SdlPlatform::toggleFullscreen() {
    SDL_Window* win = sdlWindow();
    if (!win) return;
    isFullscreen_ = !isFullscreen_;
    SDL_SetWindowFullscreen(win, isFullscreen_);
}

bool SdlPlatform::openLocalFileExternally(
    const std::filesystem::path& localPath,
    const std::string& mimeType,
    const std::string& title,
    bool forceChooser
) const {
#if defined(__ANDROID__)
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->ExceptionCheck()) return false;
    if (env->PushLocalFrame(16) != JNI_OK) {
        env->ExceptionClear();
        return false;
    }
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    jclass cls = activity ? env->GetObjectClass(activity) : nullptr;
    jmethodID mid = cls
        ? env->GetMethodID(cls, "openLocalFileExternal", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Z)Z")
        : nullptr;
    bool ok = false;
    if (mid) {
        jstring jPath = env->NewStringUTF(localPath.string().c_str());
        jstring jMime = env->NewStringUTF(mimeType.c_str());
        jstring jTitle = env->NewStringUTF(title.c_str());
        ok = env->CallBooleanMethod(
                 activity, mid, jPath, jMime, jTitle, forceChooser ? JNI_TRUE : JNI_FALSE
             ) == JNI_TRUE;
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        ok = false;
    }
    env->PopLocalFrame(nullptr);
    return ok;
#else
    (void)mimeType;
    (void)title;
    (void)forceChooser;
    const std::string url = kitfs::Uri::fromLocalPath(localPath).toString(false);
    return SDL_OpenURL(url.c_str());
#endif
}

bool SdlPlatform::openStreamUrlExternally(
    const std::string& url,
    const std::string& mimeType,
    const std::string& title,
    bool forceChooser
) const {
#if defined(__ANDROID__)
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->ExceptionCheck()) return false;
    if (env->PushLocalFrame(16) != JNI_OK) {
        env->ExceptionClear();
        return false;
    }
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    jclass cls = activity ? env->GetObjectClass(activity) : nullptr;
    jmethodID mid = cls
        ? env->GetMethodID(cls, "openStreamUrlExternal", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Z)Z")
        : nullptr;
    bool ok = false;
    if (mid) {
        jstring jUrl = env->NewStringUTF(url.c_str());
        jstring jMime = env->NewStringUTF(mimeType.c_str());
        jstring jTitle = env->NewStringUTF(title.c_str());
        ok = env->CallBooleanMethod(
                 activity, mid, jUrl, jMime, jTitle, forceChooser ? JNI_TRUE : JNI_FALSE
             ) == JNI_TRUE;
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        ok = false;
    }
    env->PopLocalFrame(nullptr);
    return ok;
#else
    (void)mimeType;
    (void)title;
    (void)forceChooser;
    return SDL_OpenURL(url.c_str());
#endif
}

bool SdlPlatform::launchMovieBlast(const MovieBlastLaunchRequest& request) const {
    if (request.mediaUri.empty() && request.fallbackStreamUrl.empty()) {
        return false;
    }

#if defined(__ANDROID__)
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->ExceptionCheck()) return false;
    if (env->PushLocalFrame(24) != JNI_OK) {
        env->ExceptionClear();
        return false;
    }
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    jclass cls = activity ? env->GetObjectClass(activity) : nullptr;
    jmethodID mid = cls
        ? env->GetMethodID(
              cls,
              "openInMovieBlast",
              "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
              "Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;ZZ)Z"
          )
        : nullptr;
    bool ok = false;
    if (mid) {
        jstring jMedia = env->NewStringUTF(request.mediaUri.c_str());
        jstring jFallback = env->NewStringUTF(request.fallbackStreamUrl.c_str());
        jstring jTitle = env->NewStringUTF(request.displayTitle.c_str());
        jstring jEnc = env->NewStringUTF(request.filenameEncoding.c_str());
        jstring jUser = env->NewStringUTF(request.credUsername.c_str());
        jstring jPass = env->NewStringUTF(request.credPassword.c_str());
        jstring jDomain = env->NewStringUTF(request.credDomain.c_str());
        ok = env->CallBooleanMethod(
                 activity,
                 mid,
                 jMedia,
                 jFallback,
                 jTitle,
                 jEnc,
                 jUser,
                 jPass,
                 jDomain,
                 request.hasCredentials ? JNI_TRUE : JNI_FALSE,
                 request.saveCredentials ? JNI_TRUE : JNI_FALSE
             ) == JNI_TRUE;
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        ok = false;
    }
    env->PopLocalFrame(nullptr);
    return ok;
#elif !defined(_WIN32)
    auto isExecutableFile = [](const std::filesystem::path& p) -> bool {
        std::error_code ec;
        return !p.empty() && std::filesystem::is_regular_file(p, ec) && ::access(p.c_str(), X_OK) == 0;
    };

    std::filesystem::path movieBlastBin;
    if (const char* envBin = std::getenv("MOVIEBLAST_BIN"); envBin && envBin[0] != '\0') {
        std::filesystem::path candidate(envBin);
        if (isExecutableFile(candidate)) {
            movieBlastBin = std::move(candidate);
        }
    }
    if (movieBlastBin.empty()) {
        std::vector<std::filesystem::path> candidates;
        if (const char* base = SDL_GetBasePath(); base && base[0] != '\0') {
            std::filesystem::path baseDir(base);
            candidates.push_back(baseDir / "movieblast");
            candidates.push_back(baseDir / ".." / "movieblast" / "build" / "movieblast");
            candidates.push_back(baseDir / ".." / ".." / "movieblast" / "build" / "movieblast");
        }
        std::error_code ec;
        const auto cwd = std::filesystem::current_path(ec);
        if (!ec) {
            candidates.push_back(cwd / "movieblast");
            candidates.push_back(cwd / "movieblast" / "build" / "movieblast");
            candidates.push_back(cwd / ".." / "movieblast" / "build" / "movieblast");
        }
        for (const auto& c : candidates) {
            if (isExecutableFile(c)) {
                movieBlastBin = std::filesystem::weakly_canonical(c, ec);
                if (ec || movieBlastBin.empty()) movieBlastBin = c;
                break;
            }
        }
    }
    if (movieBlastBin.empty()) {
        if (const char* pathEnv = std::getenv("PATH"); pathEnv && pathEnv[0] != '\0') {
            std::string_view pv(pathEnv);
            std::size_t start = 0;
            while (start <= pv.size()) {
                const auto sep = pv.find(':', start);
                const std::string_view dir = (sep == std::string_view::npos)
                    ? pv.substr(start)
                    : pv.substr(start, sep - start);
                if (!dir.empty()) {
                    const auto candidate = std::filesystem::path(dir) / "movieblast";
                    if (isExecutableFile(candidate)) {
                        movieBlastBin = candidate;
                        break;
                    }
                }
                if (sep == std::string_view::npos) break;
                start = sep + 1;
            }
        }
    }
    if (movieBlastBin.empty()) {
        return false;
    }

    auto escapeField = [](std::string_view input) -> std::string {
        std::string out;
        out.reserve(input.size());
        for (unsigned char ch : input) {
            if (ch == '%' || ch == '|' || ch == '\n' || ch == '\r' || ch == '\0') {
                static constexpr char kHex[] = "0123456789ABCDEF";
                out.push_back('%');
                out.push_back(kHex[(ch >> 4) & 0xFu]);
                out.push_back(kHex[ch & 0xFu]);
            } else {
                out.push_back(static_cast<char>(ch));
            }
        }
        return out;
    };

    std::ostringstream payload;
    payload << "MOVIEBLAST_HANDOFF_V1\n";
    payload << "MEDIA|" << escapeField(request.mediaUri) << '\n';
    payload << "FALLBACK|" << escapeField(request.fallbackStreamUrl) << '\n';
    payload << "TITLE|" << escapeField(request.displayTitle) << '\n';
    payload << "FSENC|" << escapeField(request.filenameEncoding) << '\n';
    payload << "USER|" << escapeField(request.credUsername) << '\n';
    payload << "PASS|" << escapeField(request.credPassword) << '\n';
    payload << "DOMAIN|" << escapeField(request.credDomain) << '\n';
    payload << "HAS_CREDS|" << (request.hasCredentials ? "1" : "0") << '\n';
    payload << "SAVE_CREDS|" << (request.saveCredentials ? "1" : "0") << '\n';
    payload << "SUB|\n";
    const std::string data = payload.str();

    std::error_code ec;
    const auto tmpDir = std::filesystem::temp_directory_path(ec);
    if (ec) {
        return false;
    }
    static std::atomic<std::uint64_t> sSeq { 0 };
    std::filesystem::path handoffPath;
    int fd = -1;
    for (int attempt = 0; attempt < 16 && fd < 0; ++attempt) {
        const auto seq = ++sSeq;
        handoffPath = tmpDir / (
            "movieblast-handoff-" + std::to_string(static_cast<long>(::getpid())) +
            "-" + std::to_string(seq) + ".dat"
        );
        fd = ::open(handoffPath.c_str(), O_WRONLY | O_CREAT | O_EXCL, static_cast<mode_t>(0600));
    }
    if (fd < 0) {
        return false;
    }
    (void)::fchmod(fd, static_cast<mode_t>(0600));

    std::size_t written = 0;
    while (written < data.size()) {
        const ssize_t n = ::write(fd, data.data() + written, data.size() - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            std::filesystem::remove(handoffPath, ec);
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    ::close(fd);

    const std::string binStr = movieBlastBin.string();
    const std::string handoffStr = handoffPath.string();

    // Double-fork so MovieBlast runs cleanly detached without leaving zombie children.
    const pid_t first = ::fork();
    if (first < 0) {
        std::filesystem::remove(handoffPath, ec);
        return false;
    }
    if (first == 0) {
        const pid_t second = ::fork();
        if (second == 0) {
            (void)::setsid();
            char* const argv[] = {
                const_cast<char*>(binStr.c_str()),
                const_cast<char*>("--handoff-file"),
                const_cast<char*>(handoffStr.c_str()),
                nullptr
            };
            ::execv(binStr.c_str(), argv);
            ::_exit(127);
        }
        ::_exit(0);
    }
    int status = 0;
    while (::waitpid(first, &status, 0) < 0 && errno == EINTR) {}
    return true;
#else
    return false;
#endif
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
