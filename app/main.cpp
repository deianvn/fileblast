#include "ui/FileBlastApp.hpp"

#include <kit2d/GameMain.hpp>

#include <cstdio>
#include <cstdlib>
#include <string>

int kit2d::gameMain(int argc, char** argv) {
    fileblast::ui::LaunchOptions options;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--phone" || arg == "--mobile") {
            options.layoutOverride = fileblast::core::LayoutPreference::Phone;
        } else if (arg == "--tv") {
            options.layoutOverride = fileblast::core::LayoutPreference::Tv;
        } else if (arg == "--auto") {
            options.layoutOverride = fileblast::core::LayoutPreference::Auto;
        } else if (arg == "--fs-encoding" && i + 1 < argc) {
            options.initialFilenameEncoding = argv[++i];
        } else if (arg == "--show-hidden") {
            options.showHiddenOverride = true;
        } else if (arg == "--mount" && i + 1 < argc) {
            const std::string spec = argv[++i];
            const auto eq = spec.find('=');
            if (eq != std::string::npos && eq > 0 && eq + 1 < spec.size()) {
                options.initialMounts.emplace_back(spec.substr(0, eq), spec.substr(eq + 1));
            } else {
                options.initialMounts.emplace_back("Network Share", spec);
            }
        } else if (arg == "--data-dir" && i + 1 < argc) {
            options.dataDirOverride = argv[++i];
        } else if (arg == "--fullscreen") {
            options.fullscreen = true;
        } else if (arg == "--hidden") {
            options.hidden = true;
        } else if (arg == "--headless-frames" && i + 1 < argc) {
            options.headlessFrames = std::atoi(argv[++i]);
        } else if (!arg.empty() && arg.front() != '-') {
            options.initialPathOrUri = arg;
        }
    }

    fileblast::ui::FileBlastApp app;
    std::string error;
    if (!app.initialize(options, &error)) {
        std::fprintf(stderr, "FileBlast failed to initialize: %s\n", error.c_str());
        return 1;
    }
    return app.run();
}
