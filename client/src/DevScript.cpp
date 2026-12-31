#include "cardgame/client/DevScript.hpp"

#include <sstream>

#include "rlgl.h"

namespace cardgame::client {

DevScript::DevScript(const std::string& text) {
    std::stringstream all{text};
    std::string item;
    while (std::getline(all, item, ';')) {
        std::stringstream in{item};
        Step s{};
        char colon = 0;
        if (!(in >> s.at >> colon >> s.command)) {
            continue;
        }
        if (s.command == "shot") {
            in >> s.name;
        } else {
            in >> s.x >> s.y;
        }
        steps_.push_back(s);
    }
}

bool DevScript::update(double now, ui::Input& input) {
    bool pressed = false;
    while (next_ < steps_.size() && steps_[next_].at <= now && !pressed && pending_.empty()) {
        const Step& s = steps_[next_++];
        if (s.command == "quit") {
            return false;
        }
        if (s.command == "shot") {
            pending_ = s.name;
        } else {
            mouse_ = {s.x, s.y};
            pressed = s.command == "click";
        }
    }
    input.mouse = {mouse_.x * static_cast<float>(GetScreenWidth()), mouse_.y * static_cast<float>(GetScreenHeight())};
    input.pressed = pressed;
    return true;
}

void DevScript::capture() {
    if (pending_.empty()) {
        return;
    }
    rlDrawRenderBatchActive();
    const Image image = LoadImageFromScreen();
    ExportImage(image, (pending_ + ".png").c_str());
    UnloadImage(image);
    pending_.clear();
}

} // namespace cardgame::client
