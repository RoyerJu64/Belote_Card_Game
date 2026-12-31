#pragma once

#include <array>
#include <string>
#include <unordered_map>
#include <vector>

#include "raylib.h"

#include "cardgame/cards/Suit.hpp"

namespace cardgame::client::gfx {

/// Card size in world units (1 unit is about 11 cm; the felt lies at y = 0).
inline constexpr float kCardW = 0.90f;
inline constexpr float kCardH = 1.26f;
inline constexpr float kCardT = 0.012f;
inline constexpr float kRimY = 0.10f;
inline constexpr float kRimRadius = 4.86f;

/// One card to draw. Locally a card lies in the XZ plane, face towards +Y, its
/// top edge towards -Z.
struct CardDraw {
    int face{-1};       ///< atlas cell (row * 8 + column), -1 when unknown
    Matrix transform{};
    float bend{0.0f};
    float cover{0.0f};  ///< width hidden by the next card in a fan (soft shadow)
    float dim{0.0f};
    float flash{0.0f};
    float glow{0.0f};   ///< strength of the golden "playable" halo
    bool held{false};   ///< in the local player's hand: softer light, no shadow
};

enum class Prop { MedalClubs, MedalDiamonds, MedalHearts, MedalSpades, Dealer, Drink };

struct PropDraw {
    Prop prop;
    Matrix transform{};
};

struct SpriteDraw {
    Vector3 position{};
    float size{1.0f};
    Vector4 color{1, 1, 1, 1};
};

struct ConfettiDraw {
    Vector3 position{};
    Vector3 axisA{};
    Vector3 axisB{};
    Color color{};
};

/// Everything that moves, rebuilt each frame. The room itself is static.
struct FrameScene {
    Camera3D camera{};
    std::vector<CardDraw> cards;
    std::vector<PropDraw> props;
    std::vector<SpriteDraw> sprites;
    std::vector<ConfettiDraw> confetti;
};

enum class Quality { Light, Full };

/// Draws the salon. Lighting is baked in Blender (client/art/scene.py), which
/// leaves only cheap work at run time: one small shadow map for the cards, a
/// half-resolution planar reflection for the varnished rim, and environment
/// reflections looked up in a pre-rendered panorama.
class Renderer {
public:
    Renderer() = default;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void load();
    void unload();

    /// Must be called between BeginDrawing and EndDrawing, before any 2D.
    void render(const FrameScene& scene);

    [[nodiscard]] const Texture2D& suitIcons() const noexcept { return icons_; }

    Quality quality{Quality::Full};

private:
    struct Program {
        Shader shader{};
        std::unordered_map<std::string, int> locations;
        int at(const char* name);
        void set(const char* name, float v);
        void set(const char* name, int v);
        void set(const char* name, Vector2 v);
        void set(const char* name, Vector3 v);
        void set(const char* name, Vector4 v);
        void set(const char* name, const Matrix& v);
    };
    struct Surface {
        Mesh mesh{};
        Texture2D baked{};
        Vector3 tint{1, 1, 1};
        float rough{0.5f};
        float metal{0.0f};
        float coat{0.0f};
        float gain{1.0f}; ///< grading of the baked light
        int kind{0};
    };
    struct NamedMesh {
        std::string name;
        Mesh mesh{};
    };

    static std::vector<NamedMesh> loadMeshes(const char* asset);
    static Program loadProgram(const char* fragment, bool mirror = false);
    void ensureMirror(int width, int height);
    void beginView(const Camera3D& camera, bool mirrored);
    void beginPass(Program& program, const Camera3D& camera, bool mirrored);
    void drawMesh(const Mesh& mesh, Program& program, const Texture2D& baked, const Matrix& m);
    void drawSurface(Program& program, const Surface& s, const Matrix& m);
    void drawTable();
    void drawRoom(Program& program);
    void drawProps(Program& program, const FrameScene& scene);
    void drawCards(const FrameScene& scene, bool mirrored);
    void drawGlass(const FrameScene& scene);
    void drawGlows(const FrameScene& scene);
    void renderShadow(const FrameScene& scene);
    void renderMirror(const FrameScene& scene);

    Program static_, card_, glass_, glow_, depth_;
    Program staticMirror_, cardMirror_; ///< same shaders, clipped at the rim plane
    Texture2D env_{}, cards_{}, icons_{};
    std::unordered_map<std::string, Texture2D> baked_;
    std::vector<Surface> table_, room_, chair_;
    std::array<std::vector<Surface>, 6> props_;
    Mesh glassMesh_{}, liquidMesh_{};
    Mesh cardMesh_{}, quad_{}, halo_{};
    std::vector<Mesh> owned_;
    RenderTexture2D shadow_{}, mirror_{};
    Matrix lightVP_{};
    bool drawingMirror_{false};
    float time_{0.0f};
};

} // namespace cardgame::client::gfx
