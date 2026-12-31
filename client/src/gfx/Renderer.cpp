#include "cardgame/client/gfx/Renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>

#include "raymath.h"
#include "rlgl.h"

#include "cardgame/client/gfx/Assets.hpp"

namespace cardgame::client::gfx {

namespace {

constexpr int kShadowSize = 1024;
constexpr float kShadowFov = 74.0f;
constexpr Vector3 kLamp{0.0f, 8.25f, 0.0f};
constexpr Vector3 kGold{1.0f, 0.70f, 0.30f};

assets::Blob require(const std::string& name) {
    const assets::Blob blob = assets::find(name);
    if (blob.data == nullptr) {
        throw std::runtime_error{"ressource manquante : " + name};
    }
    return blob;
}

Texture2D loadTexture(const std::string& name) {
    const assets::Blob blob = require("textures/" + name);
    const char* ext = GetFileExtension(name.c_str());
    Image image = LoadImageFromMemory(ext, blob.data, static_cast<int>(blob.size));
    if (image.data == nullptr) {
        throw std::runtime_error{"texture illisible : " + name};
    }
    Texture2D texture = LoadTextureFromImage(image);
    UnloadImage(image);
    GenTextureMipmaps(&texture);
    SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(texture, TEXTURE_WRAP_CLAMP);
    return texture;
}

std::string shaderText(const char* name) {
    const assets::Blob blob = require(std::string{"shaders/"} + name);
    std::string text{reinterpret_cast<const char*>(blob.data), blob.size};
    // Comments are in French; some GLSL compilers reject any non-ASCII byte.
    std::replace_if(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) > 127; }, '?');
    return text;
}

template <class T>
T* rlCopy(const std::vector<T>& v) {
    T* out = static_cast<T*>(MemAlloc(static_cast<unsigned>(v.size() * sizeof(T))));
    std::memcpy(out, v.data(), v.size() * sizeof(T));
    return out;
}

struct MeshBuilder {
    std::vector<float> pos, nrm, uv;
    std::vector<unsigned short> idx;

    unsigned short add(Vector3 p, Vector3 n, float u, float v) {
        pos.insert(pos.end(), {p.x, p.y, p.z});
        nrm.insert(nrm.end(), {n.x, n.y, n.z});
        uv.insert(uv.end(), {u, v});
        return static_cast<unsigned short>(pos.size() / 3 - 1);
    }
    void tri(unsigned short a, unsigned short b, unsigned short c) { idx.insert(idx.end(), {a, b, c}); }

    [[nodiscard]] Mesh build() const {
        Mesh mesh{};
        mesh.vertexCount = static_cast<int>(pos.size() / 3);
        mesh.triangleCount = static_cast<int>(idx.size() / 3);
        mesh.vertices = rlCopy(pos);
        mesh.normals = rlCopy(nrm);
        mesh.texcoords = rlCopy(uv);
        mesh.indices = rlCopy(idx);
        UploadMesh(&mesh, false);
        return mesh;
    }
};

/// A thin rounded slab, sliced across its length so the vertex shader can bend
/// it. UV convention read by card.fs: u in [0,1] face, u in [2,3] back, -1 edge.
Mesh makeCardMesh() {
    constexpr float r = 0.055f;
    constexpr int kArc = 5;
    constexpr int kColumns = 8;
    constexpr float hw = kCardW / 2;
    constexpr float hh = kCardH / 2;

    std::vector<Vector2> rows; // (half width, z)
    for (int i = 0; i <= kArc; ++i) {
        const float a = PI / 2 * static_cast<float>(i) / kArc;
        rows.push_back({hw - r + r * std::sin(a), -hh + r - r * std::cos(a)});
    }
    for (int i = kArc; i >= 0; --i) {
        const float a = PI / 2 * static_cast<float>(i) / kArc;
        rows.push_back({hw - r + r * std::sin(a), hh - r + r * std::cos(a)});
    }

    MeshBuilder b;
    for (const int side : {1, -1}) {
        const float y = static_cast<float>(side) * kCardT / 2;
        std::vector<unsigned short> prev;
        for (const Vector2& row : rows) {
            std::vector<unsigned short> line;
            for (int c = 0; c <= kColumns; ++c) {
                const float x = row.x * (2.0f * static_cast<float>(c) / kColumns - 1.0f);
                const float u = side > 0 ? x / kCardW + 0.5f : 2.5f - x / kCardW;
                line.push_back(b.add({x, y, row.y}, {0, static_cast<float>(side), 0}, u,
                                     row.y / kCardH + 0.5f));
            }
            for (std::size_t c = 0; !prev.empty() && c + 1 < line.size(); ++c) {
                if (side > 0) {
                    b.tri(prev[c], line[c], line[c + 1]);
                    b.tri(prev[c], line[c + 1], prev[c + 1]);
                } else {
                    b.tri(prev[c], line[c + 1], line[c]);
                    b.tri(prev[c], prev[c + 1], line[c + 1]);
                }
            }
            prev = std::move(line);
        }
    }
    // Edge ribbon, walking around the outline.
    std::vector<Vector2> outline;
    for (const Vector2& row : rows) {
        outline.push_back({row.x, row.y});
    }
    for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
        outline.push_back({-it->x, it->y});
    }
    const std::size_t n = outline.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Vector2 p = outline[i];
        const Vector2 q = outline[(i + 1) % n];
        const Vector2 d = Vector2Normalize(Vector2Subtract(q, p));
        const Vector3 nn{-d.y * -1.0f, 0, d.x * -1.0f};
        const unsigned short a = b.add({p.x, kCardT / 2, p.y}, nn, -1, 0);
        const unsigned short c = b.add({p.x, -kCardT / 2, p.y}, nn, -1, 0);
        const unsigned short e = b.add({q.x, kCardT / 2, q.y}, nn, -1, 0);
        const unsigned short f = b.add({q.x, -kCardT / 2, q.y}, nn, -1, 0);
        b.tri(a, e, f);
        b.tri(a, f, c);
    }
    return b.build();
}

/// Flat quad in the XZ plane, facing +Y.
Mesh makeQuad(float hw, float hh) {
    MeshBuilder b;
    const auto p0 = b.add({-hw, 0, -hh}, {0, 1, 0}, 0, 0);
    const auto p1 = b.add({-hw, 0, hh}, {0, 1, 0}, 0, 1);
    const auto p2 = b.add({hw, 0, hh}, {0, 1, 0}, 1, 1);
    const auto p3 = b.add({hw, 0, -hh}, {0, 1, 0}, 1, 0);
    b.tri(p0, p1, p2);
    b.tri(p0, p2, p3);
    return b.build();
}

bool endsWith(const std::string& s, const char* suffix) {
    const std::size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

Vector3 enamel(char suit) {
    switch (suit) {
        case 'C': return {0.008f, 0.085f, 0.045f};
        case 'D': return {0.36f, 0.045f, 0.018f};
        case 'H': return {0.32f, 0.012f, 0.026f};
        default:  return {0.016f, 0.034f, 0.11f};
    }
}

} // namespace

// ---------------------------------------------------------------- uniforms

int Renderer::Program::at(const char* name) {
    const auto it = locations.find(name);
    if (it != locations.end()) {
        return it->second;
    }
    return locations[name] = GetShaderLocation(shader, name);
}
void Renderer::Program::set(const char* n, float v) { SetShaderValue(shader, at(n), &v, SHADER_UNIFORM_FLOAT); }
void Renderer::Program::set(const char* n, int v) { SetShaderValue(shader, at(n), &v, SHADER_UNIFORM_INT); }
void Renderer::Program::set(const char* n, Vector2 v) { SetShaderValue(shader, at(n), &v, SHADER_UNIFORM_VEC2); }
void Renderer::Program::set(const char* n, Vector3 v) { SetShaderValue(shader, at(n), &v, SHADER_UNIFORM_VEC3); }
void Renderer::Program::set(const char* n, Vector4 v) { SetShaderValue(shader, at(n), &v, SHADER_UNIFORM_VEC4); }
void Renderer::Program::set(const char* n, const Matrix& v) { SetShaderValueMatrix(shader, at(n), v); }

// ---------------------------------------------------------------- loading

Renderer::Program Renderer::loadProgram(const char* fragment, bool mirror) {
    const std::string vs = shaderText("mesh.vs");
    const std::string fs = shaderText("common.glsl") + (mirror ? "\n#define MIRROR\n" : "\n") + shaderText(fragment);
    Program p;
    p.shader = LoadShaderFromMemory(vs.c_str(), fs.c_str());
    if (p.shader.id == rlGetShaderIdDefault()) {
        throw std::runtime_error{std::string{"shader invalide : "} + fragment};
    }
    p.shader.locs[SHADER_LOC_MAP_DIFFUSE] = GetShaderLocation(p.shader, "texBaked");
    p.shader.locs[SHADER_LOC_MAP_METALNESS] = GetShaderLocation(p.shader, "texEnv");
    p.shader.locs[SHADER_LOC_MAP_NORMAL] = GetShaderLocation(p.shader, "texShadow");
    p.shader.locs[SHADER_LOC_MAP_ROUGHNESS] = GetShaderLocation(p.shader, "texMirror");
    return p;
}

/// Reads the "BLM1" container written by client/art/scene.py.
std::vector<Renderer::NamedMesh> Renderer::loadMeshes(const char* asset) {
    const assets::Blob blob = require(asset);
    const unsigned char* p = blob.data;
    const unsigned char* end = blob.data + blob.size;
    const auto take = [&](void* dst, std::size_t bytes) {
        if (static_cast<std::size_t>(end - p) < bytes) {
            throw std::runtime_error{std::string{"maillage tronqué : "} + asset};
        }
        std::memcpy(dst, p, bytes);
        p += bytes;
    };
    char magic[4];
    std::uint32_t count = 0;
    take(magic, 4);
    take(&count, 4);
    if (std::memcmp(magic, "BLM1", 4) != 0) {
        throw std::runtime_error{std::string{"format inattendu : "} + asset};
    }
    std::vector<NamedMesh> out;
    for (std::uint32_t m = 0; m < count; ++m) {
        char name[33]{};
        std::uint32_t vertices = 0;
        std::uint32_t indices = 0;
        take(name, 32);
        take(&vertices, 4);
        take(&indices, 4);
        std::vector<float> raw(static_cast<std::size_t>(vertices) * 8);
        MeshBuilder b;
        b.idx.resize(indices);
        take(raw.data(), raw.size() * sizeof(float));
        take(b.idx.data(), b.idx.size() * sizeof(unsigned short));
        for (std::size_t i = 0; i < raw.size(); i += 8) {
            b.add({raw[i], raw[i + 1], raw[i + 2]}, {raw[i + 3], raw[i + 4], raw[i + 5]}, raw[i + 6],
                  raw[i + 7]);
        }
        out.push_back({name, b.build()});
    }
    return out;
}

void Renderer::load() {
    static_ = loadProgram("static.fs");
    card_ = loadProgram("card.fs");
    staticMirror_ = loadProgram("static.fs", true);
    cardMirror_ = loadProgram("card.fs", true);
    glass_ = loadProgram("glass.fs");
    glow_ = loadProgram("glow.fs");
    depth_ = loadProgram("depth.fs");

    env_ = loadTexture("env.png");
    rlTextureParameters(env_.id, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_REPEAT);
    cards_ = loadTexture("cards.png");
    rlTextureParameters(cards_.id, RL_TEXTURE_FILTER_ANISOTROPIC, 8);
    icons_ = loadTexture("icons.png");
    for (const char* name : {"felt", "table", "room", "chair"}) {
        baked_[name] = loadTexture(std::string{name} + ".jpg");
        rlTextureParameters(baked_[name].id, RL_TEXTURE_FILTER_ANISOTROPIC, 4);
    }

    const auto surface = [&](const NamedMesh& nm, const char* bakedName) {
        Surface s;
        s.mesh = nm.mesh;
        s.baked = baked_[bakedName];
        const std::string& n = nm.name;
        s.gain = n[0] == 't' ? 0.52f : (n[0] == 'c' ? 0.55f : 0.85f);
        if (endsWith(n, ".felt")) { s.kind = 1; s.rough = 1.0f; s.gain = 0.40f; }
        else if (endsWith(n, ".varnish")) { s.kind = n[0] == 't' ? 2 : 0; s.rough = 0.16f; s.coat = 1.0f; }
        else if (endsWith(n, ".brass")) { s.tint = kGold; s.metal = 1.0f; s.rough = 0.28f; s.coat = 0.85f; s.gain *= 0.6f; }
        else if (endsWith(n, ".marble")) { s.rough = 0.12f; s.coat = 0.9f; }
        else if (endsWith(n, ".mirror")) { s.tint = {0.62f, 0.70f, 0.70f}; s.metal = 1.0f; s.rough = 0.05f; s.coat = 0.8f; }
        else if (endsWith(n, ".window")) { s.rough = 0.02f; s.coat = 0.7f; }
        else if (endsWith(n, ".glow")) { s.kind = 3; }
        else if (endsWith(n, ".leather")) { s.rough = 0.42f; s.coat = 0.9f; }
        else if (endsWith(n, ".enamel")) { s.rough = 0.10f; s.coat = 1.0f; }
        else if (endsWith(n, ".satin")) { s.rough = 0.40f; s.coat = 0.6f; }
        else if (endsWith(n, ".wallpaper")) { s.rough = 0.70f; s.coat = 0.3f; }
        return s;
    };
    for (NamedMesh& nm : loadMeshes("models/salon.blm")) {
        owned_.push_back(nm.mesh);
        if (nm.name.starts_with("felt")) { table_.push_back(surface(nm, "felt")); }
        else if (nm.name.starts_with("table")) { table_.push_back(surface(nm, "table")); }
        else { room_.push_back(surface(nm, "room")); }
    }
    for (NamedMesh& nm : loadMeshes("models/props.blm")) {
        owned_.push_back(nm.mesh);
        if (nm.name.starts_with("chair")) { chair_.push_back(surface(nm, "chair")); continue; }
        if (nm.name == "glass.glass") { glassMesh_ = nm.mesh; continue; }
        if (nm.name == "drink.liquid") { liquidMesh_ = nm.mesh; continue; }
        Surface s = surface(nm, "table");
        s.kind = 4;
        const std::size_t en = nm.name.find("enamel_");
        if (en != std::string::npos) { s.tint = enamel(nm.name[en + 7]); s.rough = 0.12f; s.coat = 1.0f; s.metal = 0.0f; }
        else if (endsWith(nm.name, ".leather")) { s.tint = {0.12f, 0.02f, 0.02f}; }
        else { s.rough = 0.2f; s.coat = 1.0f; }
        std::size_t slot = 5;
        if (nm.name.starts_with("medal_")) { slot = std::string{"CDHS"}.find(nm.name[6]); }
        else if (nm.name.starts_with("dealer")) { slot = 4; }
        props_[slot].push_back(s);
    }

    cardMesh_ = makeCardMesh();
    quad_ = makeQuad(0.5f, 0.5f);
    halo_ = makeQuad(kCardW / 2 + 0.32f, kCardH / 2 + 0.32f);
    owned_.insert(owned_.end(), {cardMesh_, quad_, halo_});

    // Depth-only target. The struct mimics a RenderTexture so BeginTextureMode
    // can bind it and set the viewport.
    shadow_.id = rlLoadFramebuffer(kShadowSize, kShadowSize);
    shadow_.texture.width = kShadowSize;
    shadow_.texture.height = kShadowSize;
    shadow_.depth.id = rlLoadTextureDepth(kShadowSize, kShadowSize, false);
    shadow_.depth.width = kShadowSize;
    shadow_.depth.height = kShadowSize;
    shadow_.depth.mipmaps = 1;
    rlEnableFramebuffer(shadow_.id);
    rlFramebufferAttach(shadow_.id, shadow_.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
    const bool complete = rlFramebufferComplete(shadow_.id);
    rlDisableFramebuffer();
    if (!complete) {
        TraceLog(LOG_WARNING, "ombres : framebuffer incomplet");
    }

    Camera3D light{};
    light.position = kLamp;
    light.up = {0, 0, -1};
    lightVP_ = MatrixMultiply(MatrixLookAt(light.position, light.target, light.up),
                              MatrixPerspective(kShadowFov * DEG2RAD, 1.0, 1.0, 12.0));
}

void Renderer::unload() {
    for (Mesh& m : owned_) {
        UnloadMesh(m);
    }
    owned_.clear();
    for (auto& [name, texture] : baked_) {
        UnloadTexture(texture);
    }
    for (Texture2D* t : {&env_, &cards_, &icons_}) {
        UnloadTexture(*t);
    }
    for (Program* p : {&static_, &card_, &staticMirror_, &cardMirror_, &glass_, &glow_, &depth_}) {
        UnloadShader(p->shader);
    }
    if (mirror_.id != 0) {
        UnloadRenderTexture(mirror_);
    }
    rlUnloadTexture(shadow_.depth.id);
    rlUnloadFramebuffer(shadow_.id);
}

void Renderer::ensureMirror(int width, int height) {
    const int w = std::max(16, width / 2);
    const int h = std::max(16, height / 2);
    if (mirror_.id != 0 && mirror_.texture.width == w && mirror_.texture.height == h) {
        return;
    }
    if (mirror_.id != 0) {
        UnloadRenderTexture(mirror_);
    }
    mirror_ = LoadRenderTexture(w, h);
    SetTextureFilter(mirror_.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(mirror_.texture, TEXTURE_WRAP_CLAMP);
}

// ---------------------------------------------------------------- passes

/// BeginMode3D with a tighter depth range (cards are 1 mm apart), optionally
/// seen through the table's varnish, i.e. mirrored about the rim plane.
void Renderer::beginView(const Camera3D& camera, bool mirrored) {
    BeginMode3D(camera);
    const float aspect = static_cast<float>(GetRenderWidth()) / static_cast<float>(GetRenderHeight());
    rlSetMatrixProjection(MatrixPerspective(camera.fovy * DEG2RAD, aspect, 0.4, 60.0));
    if (mirrored) {
        Matrix flip = MatrixIdentity();
        flip.m5 = -1.0f;
        flip.m13 = 2.0f * kRimY;
        rlSetMatrixModelview(MatrixMultiply(flip, rlGetMatrixModelview()));
        rlDisableBackfaceCulling();
    }
}

void Renderer::beginPass(Program& p, const Camera3D& camera, bool mirrored) {
    Vector3 eye = camera.position;
    if (mirrored) {
        eye.y = 2.0f * kRimY - eye.y;
    }
    p.set("camPos", eye);
    p.set("time", time_);
    p.set("quality", quality == Quality::Full && !mirrored ? 1 : 0);
    p.set("lightVP", lightVP_);
    p.set("bend", 0.0f);
}

void Renderer::drawMesh(const Mesh& mesh, Program& program, const Texture2D& baked, const Matrix& m) {
    MaterialMap maps[12]{};
    maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    maps[MATERIAL_MAP_DIFFUSE].texture = baked;
    maps[MATERIAL_MAP_METALNESS].texture = env_;
    maps[MATERIAL_MAP_NORMAL].texture = shadow_.depth;
    // Never bind the mirror while drawing into it (feedback loop).
    maps[MATERIAL_MAP_ROUGHNESS].texture = drawingMirror_ || mirror_.id == 0 ? env_ : mirror_.texture;
    Material material{};
    material.shader = program.shader;
    material.maps = maps;
    DrawMesh(mesh, material, m);
}

void Renderer::drawSurface(Program& program, const Surface& s, const Matrix& m) {
    program.set("tint", s.tint);
    program.set("rough", s.rough);
    program.set("metal", s.metal);
    program.set("coat", s.coat);
    program.set("gain", s.gain);
    program.set("kind", s.kind);
    drawMesh(s.mesh, program, s.baked, m);
}

void Renderer::drawTable() {
    for (const Surface& s : table_) {
        drawSurface(static_, s, MatrixIdentity());
    }
}

void Renderer::drawRoom(Program& program) {
    for (int i = -1; i <= 1; ++i) { // left, far and right chairs
        const Matrix m = MatrixMultiply(MatrixTranslate(0, 0, -7.4f),
                                        MatrixRotateY(static_cast<float>(-i) * PI / 2));
        for (const Surface& s : chair_) {
            drawSurface(program, s, m);
        }
    }
    for (const Surface& s : room_) {
        drawSurface(program, s, MatrixIdentity());
    }
}

void Renderer::drawProps(Program& program, const FrameScene& scene) {
    for (const PropDraw& p : scene.props) {
        for (const Surface& s : props_[static_cast<std::size_t>(p.prop)]) {
            drawSurface(program, s, p.transform);
        }
    }
}

void Renderer::drawCards(const FrameScene& scene, bool mirrored) {
    Program& program = mirrored ? cardMirror_ : card_;
    beginPass(program, scene.camera, mirrored);
    for (const CardDraw& c : scene.cards) {
        const int face = c.face < 0 ? 32 : c.face; // unknown cards show their back twice
        program.set("faceCell", Vector2{static_cast<float>(face % 8), static_cast<float>(face / 8)});
        program.set("bend", c.bend);
        program.set("cover", c.cover);
        program.set("dim", c.dim);
        program.set("flash", c.flash);
        program.set("held", c.held ? 1.0f : 0.0f);
        drawMesh(cardMesh_, program, cards_, c.transform);
    }
}

void Renderer::drawGlass(const FrameScene& scene) {
    beginPass(glass_, scene.camera, false);
    rlDisableDepthMask();
    for (const PropDraw& p : scene.props) {
        if (p.prop != Prop::Drink) {
            continue;
        }
        // Far wall of the glass, then its content, then the near wall.
        glass_.set("liquid", 0);
        rlSetCullFace(RL_CULL_FACE_FRONT);
        drawMesh(glassMesh_, glass_, env_, p.transform);
        rlSetCullFace(RL_CULL_FACE_BACK);
        glass_.set("liquid", 1);
        drawMesh(liquidMesh_, glass_, env_, p.transform);
        glass_.set("liquid", 0);
        drawMesh(glassMesh_, glass_, env_, p.transform);
    }
    rlEnableDepthMask();
}

void Renderer::drawGlows(const FrameScene& scene) {
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    beginPass(glow_, scene.camera, false);

    glow_.set("shape", 1);
    for (const CardDraw& c : scene.cards) {
        if (c.glow < 0.01f) {
            continue;
        }
        glow_.set("bend", c.bend);
        glow_.set("color", Vector4{1.0f, 0.62f, 0.20f, 0.85f * c.glow});
        const Matrix m = MatrixMultiply(MatrixTranslate(0, -kCardT, 0), c.transform);
        drawMesh(halo_, glow_, env_, m);
    }

    glow_.set("shape", 0);
    glow_.set("bend", 0.0f);
    // Billboards: the quad's +Y axis must point at the camera.
    const Matrix view = MatrixInvert(GetCameraMatrix(scene.camera));
    Matrix face = view;
    face.m12 = face.m13 = face.m14 = 0.0f;
    face = MatrixMultiply(MatrixRotateX(PI / 2), face);
    const auto sprite = [&](Vector3 at, float size, Vector4 color) {
        glow_.set("color", color);
        drawMesh(quad_, glow_, env_,
                 MatrixMultiply(MatrixMultiply(MatrixScale(size, size, size), face),
                                MatrixTranslate(at.x, at.y, at.z)));
    };
    const Vector4 warm{1.0f, 0.62f, 0.30f, 0.34f};
    for (const float side : {-1.0f, 1.0f}) {
        for (const float dx : {-0.95f, 0.95f}) {
            sprite({5.3f * side + dx, 6.4f, -13.7f}, 6.5f, warm);
            sprite({15.7f * side, 6.4f, dx}, 6.5f, warm);
        }
    }
    sprite({0, 8.6f, 0}, 7.0f, {1.0f, 0.70f, 0.40f, 0.30f});
    for (const SpriteDraw& s : scene.sprites) {
        sprite(s.position, s.size, s.color);
    }
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
    EndBlendMode();
}

void Renderer::renderShadow(const FrameScene& scene) {
    BeginTextureMode(shadow_);
    rlClearScreenBuffers();
    Camera3D light{};
    light.position = kLamp;
    light.up = {0, 0, -1};
    light.fovy = kShadowFov;
    BeginMode3D(light);
    rlSetMatrixProjection(MatrixPerspective(kShadowFov * DEG2RAD, 1.0, 1.0, 12.0));
    rlDisableBackfaceCulling();
    for (const CardDraw& c : scene.cards) {
        if (!c.held) {
            depth_.set("bend", c.bend);
            drawMesh(cardMesh_, depth_, env_, c.transform);
        }
    }
    depth_.set("bend", 0.0f);
    for (const PropDraw& p : scene.props) {
        for (const Surface& s : props_[static_cast<std::size_t>(p.prop)]) {
            drawMesh(s.mesh, depth_, env_, p.transform);
        }
        if (p.prop == Prop::Drink) {
            drawMesh(liquidMesh_, depth_, env_, p.transform);
        }
    }
    EndMode3D();
    rlEnableBackfaceCulling();
    EndTextureMode();
}

void Renderer::renderMirror(const FrameScene& scene) {
    ensureMirror(GetRenderWidth(), GetRenderHeight());
    BeginTextureMode(mirror_);
    drawingMirror_ = true;
    ClearBackground(BLACK);
    beginView(scene.camera, true);
    drawCards(scene, true);
    beginPass(staticMirror_, scene.camera, true);
    drawProps(staticMirror_, scene);
    drawRoom(staticMirror_);
    drawingMirror_ = false;
    EndMode3D();
    rlEnableBackfaceCulling();
    EndTextureMode();
}

void Renderer::render(const FrameScene& scene) {
    time_ = std::fmod(static_cast<float>(GetTime()), 1000.0f);
    renderShadow(scene);
    if (quality == Quality::Full) {
        renderMirror(scene);
    }

    ClearBackground(BLACK);
    beginView(scene.camera, false);
    // Front to back: whatever the cards and the table hide is never shaded.
    drawCards(scene, false);
    beginPass(static_, scene.camera, false);
    static_.set("screenSize", Vector2{static_cast<float>(GetRenderWidth()),
                                      static_cast<float>(GetRenderHeight())});
    drawProps(static_, scene);
    drawTable();
    drawRoom(static_);
    drawGlass(scene);
    drawGlows(scene);

    if (!scene.confetti.empty()) {
        rlDisableBackfaceCulling();
        for (const ConfettiDraw& c : scene.confetti) {
            const Vector3 a = Vector3Add(c.position, c.axisA);
            const Vector3 b = Vector3Add(c.position, c.axisB);
            const Vector3 d = Vector3Subtract(c.position, c.axisA);
            const Vector3 e = Vector3Subtract(c.position, c.axisB);
            DrawTriangle3D(a, b, d, c.color);
            DrawTriangle3D(a, d, e, c.color);
        }
        rlDrawRenderBatchActive();
        rlEnableBackfaceCulling();
    }
    EndMode3D();
}

} // namespace cardgame::client::gfx
