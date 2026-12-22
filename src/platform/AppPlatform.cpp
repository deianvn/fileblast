#include "platform/AppPlatform.hpp"

namespace fileblast::platform {
namespace {

UiCommand commandForKey(kit2d::Key key) {
    using Key = kit2d::Key;
    switch (key) {
    case Key::Up: return UiCommand::Up;
    case Key::Down: return UiCommand::Down;
    case Key::Left: return UiCommand::Left;
    case Key::Right: return UiCommand::Right;
    case Key::Enter: case Key::KeypadEnter: case Key::Select: case Key::Space:
        return UiCommand::Confirm;
    case Key::Escape: case Key::Backspace: case Key::Back: return UiCommand::Back;
    case Key::M: case Key::Tab: return UiCommand::Settings;
    case Key::E: return UiCommand::CycleEncoding;
    case Key::H: return UiCommand::ToggleHidden;
    case Key::F: return UiCommand::ToggleFullscreen;
    default: return UiCommand::None;
    }
}

UiCommand commandForButton(kit2d::ControllerButton button) {
    using Button = kit2d::ControllerButton;
    switch (button) {
    case Button::DPadUp: return UiCommand::Up;
    case Button::DPadDown: return UiCommand::Down;
    case Button::DPadLeft: return UiCommand::Left;
    case Button::DPadRight: return UiCommand::Right;
    case Button::A: return UiCommand::Confirm;
    case Button::B: return UiCommand::Back;
    case Button::Start: return UiCommand::Settings;
    case Button::X: return UiCommand::ToggleHidden;
    case Button::Y: case Button::LeftShoulder: return UiCommand::CycleEncoding;
    default: return UiCommand::None;
    }
}

} // namespace

AppPlatform::AppPlatform() = default;
AppPlatform::~AppPlatform() = default;

bool AppPlatform::initialize(const PlatformConfig& config, std::string* errorOut) {
    shutdown();
    try {
        kit_ = std::make_unique<kit2d::Kit>(kit2d::Flags::INIT_VIDEO | kit2d::Flags::INIT_GAMECONTROLLER |
                                            kit2d::Flags::INIT_EVENTS);
        window_ = std::make_unique<kit2d::Window>(config);
        isFullscreen_ = config.fullscreen && !config.hidden;
        return true;
    } catch (const std::exception& error) {
        if (errorOut) *errorOut = error.what();
        shutdown();
        return false;
    }
}

void AppPlatform::shutdown() {
    window_.reset();
    kit_.reset();
}

FrameEvents AppPlatform::pollEvents(bool textEntryActive, bool simulateTouchWithMouse) {
    FrameEvents frame;
    frame.input = window_->pollEvents(simulateTouchWithMouse ? kit2d::MouseMode::EmulateTouch : kit2d::MouseMode::Pointer);
    for (const auto& event : frame.input.controls) {
        UiCommand command = UiCommand::None;
        if (const auto* key = std::get_if<kit2d::KeyEvent>(&event)) {
            command = commandForKey(frame.text.commandKey(*key, textEntryActive));
        } else if (const auto* button = std::get_if<kit2d::ButtonEvent>(&event); button && button->pressed) {
            command = commandForButton(button->button);
        }
        if (command != UiCommand::None) frame.commands.push_back(command);
    }
    return frame;
}

kit2d::Point AppPlatform::windowSize() const {
    const auto bounds = window_->getBounds();
    return {bounds.width, bounds.height};
}

void AppPlatform::toggleFullscreen() {
    window_->setFullscreen(!isFullscreen_);
    isFullscreen_ = !isFullscreen_;
}

} // namespace fileblast::platform
