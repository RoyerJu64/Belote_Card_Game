#pragma once

#include <cstddef>
#include <string>

#include "raylib.h"

#include "cardgame/cards/Suit.hpp"

namespace cardgame::client::ui {

// A small immediate-mode toolkit: smoked-glass panels, brass hairlines, two
// embedded typefaces. Sizes are expressed in "design" units on a 1080-high
// canvas; `px()` converts them, so the interface scales with the window.

namespace theme {
inline constexpr Color kInk{13, 18, 22, 255};
inline constexpr Color kPanel{13, 18, 22, 222};
inline constexpr Color kGold{214, 170, 84, 255};
inline constexpr Color kGoldDim{214, 170, 84, 110};
inline constexpr Color kText{244, 237, 221, 255};
inline constexpr Color kTextDim{176, 170, 156, 255};
inline constexpr Color kRed{226, 82, 76, 255};
inline constexpr Color kWarning{238, 150, 92, 255};
} // namespace theme

enum class Face { Title, Book, Medium, Semi };
enum class Align { Left, Center, Right };

/// Pointer and keyboard for the current frame. Kept separate from raylib so a
/// script can drive the interface (see DevScript).
struct Input {
    Vector2 mouse{};
    bool pressed{false};
    bool enter{false};
    bool tab{false};
};

void load(const Texture2D& suitIcons);
void unload();
void beginFrame(const Input& input, float dt);
[[nodiscard]] const Input& input();

[[nodiscard]] float scale();
[[nodiscard]] inline float px(float v) { return v * scale(); }
/// Window size in design units (height is always 1080).
[[nodiscard]] float width();
inline constexpr float kHeight = 1080.0f;

/// All coordinates below are in design units.
float textWidth(const std::string& s, float size, Face face = Face::Book);
void text(const std::string& s, float x, float y, float size, Color color = theme::kText,
          Face face = Face::Book, Align align = Align::Left);
/// Text drawn letter by letter with extra tracking, for small capitals labels.
void label(const std::string& s, float x, float y, float size, Color color = theme::kTextDim,
           Align align = Align::Left);
void panel(Rectangle r, float radius = 18.0f, float opacity = 1.0f, bool accent = false);
void suit(Suit s, float cx, float cy, float size, float opacity = 1.0f);
void line(float x0, float y, float x1, Color color = theme::kGoldDim);

enum class Style { Primary, Secondary, Danger };
/// True on the frame the button is clicked.
[[nodiscard]] bool button(Rectangle r, const std::string& caption, bool enabled = true,
                          Style style = Style::Secondary, float size = 26.0f);
/// A selectable tile; draws only the frame and returns true when clicked.
[[nodiscard]] bool tile(Rectangle r, bool selected, bool enabled = true);

[[nodiscard]] bool hovering(Rectangle r);
/// True if any widget of the previous frame was under the pointer.
[[nodiscard]] bool pointerBusy();

/// A single-line editable text field. Click to focus; types printable ASCII.
struct TextField {
    std::string text;
    std::size_t maxLength{24};
    bool focused{false};
};
void textField(TextField& field, Rectangle r, const char* placeholder);

[[nodiscard]] const char* suitName(Suit s); ///< "Trèfle", "Carreau"…
[[nodiscard]] Color fade(Color c, float opacity);

} // namespace cardgame::client::ui
