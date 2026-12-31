#pragma once

#include <string>
#include <vector>

#include "cardgame/client/Ui.hpp"

namespace cardgame::client {

/// Drives the interface from a script and takes screenshots, for visual checks
/// without touching the desktop (the window stays hidden):
///
///   belote_client --script "1:shot menu;1.2:click 0.2 0.6;9:shot deal;10:quit"
///
/// Each step is "<seconds>:<command>". Commands: `click x y`, `move x y` (as
/// fractions of the window), `shot name` (PNG in the current directory), `quit`.
class DevScript {
public:
    explicit DevScript(const std::string& text);
    /// Applies the steps that are due; returns false once `quit` is reached.
    bool update(double now, ui::Input& input);
    /// To call after the frame was drawn and before EndDrawing.
    void capture();

private:
    struct Step {
        double at;
        std::string command;
        std::string name;
        float x{0}, y{0};
    };
    std::vector<Step> steps_;
    std::size_t next_{0};
    Vector2 mouse_{0.5f, 0.4f};
    std::string pending_;
};

} // namespace cardgame::client
