#include "cardgame/client/Ui.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <unordered_map>
#include <vector>

#include "cardgame/client/gfx/Assets.hpp"

namespace cardgame::client::ui {

namespace {

struct State {
    std::map<std::pair<int, int>, Font> fonts; ///< (face, pixel size) -> rasterised font
    std::unordered_map<std::string, float> heat; ///< hover animation per widget
    Texture2D icons{};
    Input in;
    float dt{0.016f};
    bool busy{false};
    bool wasBusy{false};
};
State g;

constexpr std::array<const char*, 4> kFiles{"fonts/AbrilFatface-Regular.ttf", "fonts/Jost-400-Book.ttf",
                                            "fonts/Jost-500-Medium.ttf", "fonts/Jost-600-Semi.ttf"};

/// Fonts are rasterised at the exact pixel size they are shown at: crisper than
/// scaling one big atlas, and only a handful of sizes exist.
const Font& font(Face face, float size) {
    const int pixels = std::clamp(static_cast<int>(std::lround(px(size))), 8, 220);
    const auto key = std::make_pair(static_cast<int>(face), pixels);
    const auto it = g.fonts.find(key);
    if (it != g.fonts.end()) {
        return it->second;
    }
    static const std::vector<int> codepoints = [] {
        std::vector<int> cp;
        for (int c = 32; c < 127; ++c) { cp.push_back(c); }
        for (int c = 160; c < 256; ++c) { cp.push_back(c); }
        for (const int c : {0x152, 0x153, 0x2013, 0x2014, 0x2019, 0x2026, 0x2212}) { cp.push_back(c); }
        return cp;
    }();
    const assets::Blob blob = assets::find(kFiles[static_cast<std::size_t>(face)]);
    Font f = LoadFontFromMemory(".ttf", blob.data, static_cast<int>(blob.size), pixels,
                                const_cast<int*>(codepoints.data()), static_cast<int>(codepoints.size()));
    SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
    return g.fonts.emplace(key, f).first->second;
}

Rectangle toPx(Rectangle r) { return {px(r.x), px(r.y), px(r.width), px(r.height)}; }

float roundness(Rectangle r, float radius) {
    return std::clamp(2.0f * radius / std::min(r.width, r.height), 0.0f, 1.0f);
}

float& heat(const std::string& id, bool on) {
    float& h = g.heat[id];
    h += ((on ? 1.0f : 0.0f) - h) * (1.0f - std::exp(-16.0f * g.dt));
    return h;
}

Color mix(Color a, Color b, float t) {
    const auto m = [t](unsigned char x, unsigned char y) {
        return static_cast<unsigned char>(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t);
    };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}

std::string idOf(const std::string& s, Rectangle r) {
    return s + '#' + std::to_string(static_cast<int>(r.x)) + ',' + std::to_string(static_cast<int>(r.y));
}

} // namespace

void load(const Texture2D& suitIcons) { g.icons = suitIcons; }

void unload() {
    for (auto& [key, f] : g.fonts) {
        UnloadFont(f);
    }
    g.fonts.clear();
}

void beginFrame(const Input& in, float dt) {
    // A window resize retires every rasterised size.
    static int lastHeight = 0;
    if (GetScreenHeight() != lastHeight) {
        lastHeight = GetScreenHeight();
        unload();
    }
    g.in = in;
    g.dt = dt;
    g.wasBusy = g.busy;
    g.busy = false;
}

const Input& input() { return g.in; }
float scale() {
    const auto w = static_cast<float>(GetScreenWidth());
    const auto h = static_cast<float>(GetScreenHeight());
    return std::max(0.3f, std::min(h / kHeight, w / 1180.0f));
}
float width() { return static_cast<float>(GetScreenWidth()) / scale(); }

Color fade(Color c, float opacity) {
    c.a = static_cast<unsigned char>(static_cast<float>(c.a) * std::clamp(opacity, 0.0f, 1.0f));
    return c;
}

float textWidth(const std::string& s, float size, Face face) {
    const Font& f = font(face, size);
    return MeasureTextEx(f, s.c_str(), static_cast<float>(f.baseSize), 0).x / scale();
}

void text(const std::string& s, float x, float y, float size, Color color, Face face, Align align) {
    const Font& f = font(face, size);
    const float w = MeasureTextEx(f, s.c_str(), static_cast<float>(f.baseSize), 0).x;
    float left = px(x);
    if (align == Align::Center) { left -= w / 2; }
    if (align == Align::Right) { left -= w; }
    DrawTextEx(f, s.c_str(), {std::round(left), std::round(px(y))}, static_cast<float>(f.baseSize), 0, color);
}

void label(const std::string& s, float x, float y, float size, Color color, Align align) {
    const Font& f = font(Face::Semi, size);
    const float gap = px(size * 0.14f);
    const float w = MeasureTextEx(f, s.c_str(), static_cast<float>(f.baseSize), gap).x;
    float left = px(x);
    if (align == Align::Center) { left -= w / 2; }
    if (align == Align::Right) { left -= w; }
    DrawTextEx(f, s.c_str(), {std::round(left), std::round(px(y))}, static_cast<float>(f.baseSize), gap, color);
}

void panel(Rectangle r, float radius, float opacity, bool accent) {
    if (opacity <= 0.01f) {
        return;
    }
    for (int i = 4; i >= 1; --i) { // soft drop shadow
        const auto e = static_cast<float>(i) * 5.0f;
        const Rectangle s{r.x - e, r.y - e + 6, r.width + 2 * e, r.height + 2 * e};
        DrawRectangleRounded(toPx(s), roundness(s, radius + e), 8, fade(BLACK, 0.09f * opacity));
    }
    DrawRectangleRounded(toPx(r), roundness(r, radius), 10, fade(theme::kPanel, opacity));
    const Rectangle inner{r.x + 5, r.y + 5, r.width - 10, r.height - 10};
    DrawRectangleRoundedLines(toPx(inner), roundness(inner, radius - 5), 10, std::max(1.0f, px(1.4f)),
                              fade(accent ? theme::kGold : theme::kGoldDim, opacity));
}

void suit(Suit s, float cx, float cy, float size, float opacity) {
    if (static_cast<int>(s) > 3) {
        return;
    }
    const bool red = s == Suit::Hearts || s == Suit::Diamonds;
    const Rectangle src{256.0f * static_cast<float>(s), 0, 256, 256};
    DrawTexturePro(g.icons, src, toPx({cx - size / 2, cy - size / 2, size, size}), {0, 0}, 0,
                   fade(red ? theme::kRed : theme::kText, opacity));
}

void line(float x0, float y, float x1, Color color) {
    DrawRectangleRec({px(x0), px(y), px(x1 - x0), std::max(1.0f, px(1.4f))}, color);
}

bool hovering(Rectangle r) {
    const bool over = CheckCollisionPointRec(g.in.mouse, toPx(r));
    g.busy = g.busy || over;
    return over;
}

bool pointerBusy() { return g.wasBusy; }

bool button(Rectangle r, const std::string& caption, bool enabled, Style style, float size) {
    const bool over = hovering(r) && enabled;
    const float h = heat(idOf(caption, r), over);
    const float rd = roundness(r, 12);
    const Rectangle at{r.x, r.y - 2.0f * h, r.width, r.height};

    Color fill{};
    Color ink = theme::kText;
    if (!enabled) {
        fill = {40, 44, 46, 190};
        ink = {120, 118, 110, 255};
    } else if (style == Style::Primary) {
        fill = mix({196, 148, 62, 255}, {236, 192, 104, 255}, h);
        ink = {30, 20, 10, 255};
    } else if (style == Style::Danger) {
        fill = mix({122, 30, 36, 255}, {164, 44, 48, 255}, h);
    } else {
        fill = mix({30, 40, 44, 245}, {52, 66, 68, 255}, h);
    }
    DrawRectangleRounded(toPx({at.x, at.y + 4, at.width, at.height}), rd, 8, {0, 0, 0, 90});
    DrawRectangleRounded(toPx(at), rd, 8, fill);
    if (enabled && style == Style::Primary) { // polished-brass highlight
        const Rectangle top{at.x + 4, at.y + 3, at.width - 8, at.height * 0.42f};
        DrawRectangleRounded(toPx(top), roundness(top, 9), 8, {255, 236, 190, 46});
    } else if (enabled) {
        DrawRectangleRoundedLines(toPx(at), rd, 8, std::max(1.0f, px(1.3f)),
                                  mix(theme::kGoldDim, theme::kGold, h));
    }
    text(caption, at.x + at.width / 2, at.y + (at.height - size) / 2 - size * 0.04f, size, ink, Face::Semi,
         Align::Center);
    return over && g.in.pressed;
}

bool tile(Rectangle r, bool selected, bool enabled) {
    const bool over = hovering(r) && enabled;
    const float h = heat(idOf("tile", r), over || selected);
    const float rd = roundness(r, 14);
    DrawRectangleRounded(toPx(r), rd, 8, mix({26, 34, 38, 235}, selected ? Color{66, 52, 26, 245} : Color{42, 54, 56, 245}, h));
    DrawRectangleRoundedLines(toPx(r), rd, 8, std::max(1.0f, px(selected ? 2.6f : 1.3f)),
                              selected ? theme::kGold : mix(fade(theme::kGoldDim, 0.6f), theme::kGold, h));
    return over && g.in.pressed;
}

void textField(TextField& field, Rectangle r, const char* placeholder) {
    if (g.in.pressed) {
        field.focused = CheckCollisionPointRec(g.in.mouse, toPx(r));
    }
    const bool over = hovering(r);
    if (field.focused) {
        for (int c = GetCharPressed(); c > 0; c = GetCharPressed()) {
            if (c >= 32 && c < 127 && field.text.size() < field.maxLength) {
                field.text.push_back(static_cast<char>(c));
            }
        }
        if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !field.text.empty()) {
            field.text.pop_back();
        }
    }
    const float h = heat(idOf("field", r), over || field.focused);
    const float rd = roundness(r, 10);
    DrawRectangleRounded(toPx(r), rd, 8, {6, 10, 12, 200});
    DrawRectangleRoundedLines(toPx(r), rd, 8, std::max(1.0f, px(field.focused ? 2.2f : 1.3f)),
                              mix(fade(theme::kGoldDim, 0.7f), theme::kGold, h));

    const float size = 27.0f;
    const float ty = r.y + (r.height - size) / 2 - 1;
    const bool empty = field.text.empty();
    text(empty ? placeholder : field.text, r.x + 18, ty, size, empty ? fade(theme::kTextDim, 0.6f) : theme::kText);
    if (field.focused && std::fmod(GetTime(), 1.0) < 0.55) {
        const float cx = r.x + 19 + (empty ? 0.0f : textWidth(field.text, size));
        DrawRectangleRec(toPx({cx, r.y + 12, 2, r.height - 24}), theme::kGold);
    }
}

const char* suitName(Suit s) {
    switch (s) {
        case Suit::Clubs:    return "Trèfle";
        case Suit::Diamonds: return "Carreau";
        case Suit::Hearts:   return "Cœur";
        case Suit::Spades:   return "Pique";
        default:             return "—";
    }
}

} // namespace cardgame::client::ui
