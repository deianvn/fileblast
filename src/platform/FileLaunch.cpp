#include "platform/AppPlatform.hpp"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#elif defined(__ANDROID__)
#include <kit2d/platform/android/Activity.hpp>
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
bool AppPlatform::canRunFile(const std::filesystem::path& path) const {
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

bool AppPlatform::runFile(const std::filesystem::path& path, const std::string& title) const {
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

bool AppPlatform::openLocalFileExternally(
    const std::filesystem::path& localPath,
    const std::string& mimeType,
    const std::string& title,
    bool forceChooser
) const {
#if defined(__ANDROID__)
    auto* env = kit2d::android::environment();
    if (!env || env->ExceptionCheck()) return false;
    if (env->PushLocalFrame(16) != JNI_OK) {
        env->ExceptionClear();
        return false;
    }
    const auto activity = kit2d::android::activity();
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
    return kit2d::openUrl(url);
#endif
}

bool AppPlatform::openStreamUrlExternally(
    const std::string& url,
    const std::string& mimeType,
    const std::string& title,
    bool forceChooser
) const {
#if defined(__ANDROID__)
    auto* env = kit2d::android::environment();
    if (!env || env->ExceptionCheck()) return false;
    if (env->PushLocalFrame(16) != JNI_OK) {
        env->ExceptionClear();
        return false;
    }
    const auto activity = kit2d::android::activity();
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
    return kit2d::openUrl(url);
#endif
}

bool AppPlatform::launchMovieBlast(const MovieBlastLaunchRequest& request) const {
    if (request.mediaUri.empty() && request.fallbackStreamUrl.empty()) {
        return false;
    }

#if defined(__ANDROID__)
    auto* env = kit2d::android::environment();
    if (!env || env->ExceptionCheck()) return false;
    if (env->PushLocalFrame(24) != JNI_OK) {
        env->ExceptionClear();
        return false;
    }
    const auto activity = kit2d::android::activity();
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
        if (const auto base = kit2d::basePath(); !base.empty()) {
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

} // namespace fileblast::platform
