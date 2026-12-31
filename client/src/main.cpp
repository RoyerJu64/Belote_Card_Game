#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <optional>
#include <string>
#include <string_view>

#include "raylib.h"

#include "cardgame/client/ClientState.hpp"
#include "cardgame/client/DevScript.hpp"
#include "cardgame/client/NetworkClient.hpp"
#include "cardgame/client/Scene.hpp"
#include "cardgame/client/TableView.hpp"
#include "cardgame/client/Ui.hpp"
#include "cardgame/client/gfx/Renderer.hpp"
#include "cardgame/client/scenes/GameScene.hpp"
#include "cardgame/client/scenes/LobbyScene.hpp"
#include "cardgame/client/scenes/MainMenuScene.hpp"
#include "cardgame/net/Packet.hpp"

using namespace cardgame;
using namespace cardgame::client;

namespace {

struct Options {
    bool autoPlay{false};      ///< --auto: connect, start and play with no user input
    std::uint8_t startMode{0}; ///< --belote / --coinche, for --auto
    bool light{false};         ///< --light: cheaper rendering for modest machines
    std::string script;        ///< --script: see DevScript
    int fps{60};               ///< --fps N: frame cap, 0 for none (benchmarks)
    int speed{1};              ///< --speed N: runs the clock N times faster (tests)
    std::string host;          ///< --server host:port, prefilled in the menu
    std::string port{"5555"};
    int width{1280};
    int height{760};
};

Options parse(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg{argv[i]};
        if (arg == "--auto") { o.autoPlay = true; }
        else if (arg == "--coinche") { o.startMode = 1; }
        else if (arg == "--belote") { o.startMode = 0; }
        else if (arg == "--light") { o.light = true; }
        else if (arg == "--script" && i + 1 < argc) { o.script = argv[++i]; }
        else if (arg == "--fps" && i + 1 < argc) {
            o.fps = std::clamp(std::atoi(argv[++i]), 0, 500);
        }
        else if (arg == "--speed" && i + 1 < argc) {
            o.speed = std::clamp(std::atoi(argv[++i]), 1, 20);
        }
        else if (arg == "--server" && i + 1 < argc) {
            const std::string address{argv[++i]};
            const std::size_t colon = address.rfind(':');
            o.host = address.substr(0, colon);
            if (colon != std::string::npos) {
                o.port = address.substr(colon + 1);
            }
        }
        else if (arg == "--size" && i + 1 < argc) {
            int w = 0;
            int h = 0;
            if (std::sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w >= 320 && h >= 240) {
                o.width = w;
                o.height = h;
            }
        }
    }
    return o;
}

void runApp(const Options& options) {
    gfx::Renderer renderer;
    renderer.quality = options.light ? gfx::Quality::Light : gfx::Quality::Full;
    renderer.load();
    ui::load(renderer.suitIcons());

    std::optional<DevScript> script;
    if (!options.script.empty()) {
        script.emplace(options.script);
    }

    {
        NetworkClient net;
        ClientState state;
        TableView table;
        table.parallax = script ? 0.0f : 1.0f;
        MainMenuScene menu;
        if (!options.host.empty()) {
            menu.setServer(options.host, options.port);
        }
        LobbyScene lobby;
        GameScene game;
        SceneId current = SceneId::MainMenu;

        bool running = true;
        double clock = 0.0;
        double renderTime = 0.0;
        int frames = 0;
        while (running && !WindowShouldClose()) {
            const float dt = GetFrameTime();
            if (!script) { // no need to heat the laptop behind another window
                SetTargetFPS(IsWindowFocused() ? options.fps : 24);
            }
            if (IsKeyPressed(KEY_F11)) {
                ToggleBorderlessWindowed();
            }

            ui::Input input{GetMousePosition(), IsMouseButtonPressed(MOUSE_BUTTON_LEFT),
                            IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER), IsKeyPressed(KEY_TAB)};
            if (script) {
                clock += static_cast<double>(dt) * options.speed;
                running = script->update(clock, input);
            }

            // Pump networking in the render thread (non-blocking). Packets go
            // through the table, which folds them into the state at the pace of
            // its animations.
            for (int step = 0; step < options.speed; ++step) {
                net.poll();
                net::Packet packet;
                while (net.pollPacket(packet)) {
                    table.enqueue(std::move(packet));
                }
                table.update(dt, state,
                             current == SceneId::MainMenu ? TableView::Shot::Menu
                             : current == SceneId::Lobby  ? TableView::Shot::Lobby
                                                          : TableView::Shot::Table);
            }

            AppContext ctx{net, state, table, renderer, std::nullopt, false, options.autoPlay, options.startMode};
            ui::beginFrame(input, dt);
            BeginDrawing();
            renderer.render(table.scene());
            switch (current) {
                case SceneId::MainMenu: menu.run(ctx); break;
                case SceneId::Lobby:    lobby.run(ctx); break;
                case SceneId::Game:     game.run(ctx); break;
            }
            if (script) {
                script->capture();
            }
            EndDrawing();
            if (frames++ >= 30) { // the first frames compile shaders
                renderTime += GetFrameTime();
            }

            if (ctx.quit) {
                break;
            }
            if (ctx.next) {
                current = *ctx.next;
            }
        }
        if (script && frames > 31) {
            std::printf("%d images, %.2f ms par image\n", frames, 1000.0 * renderTime / (frames - 30));
        }
    }
    ui::unload();
    renderer.unload();
}

} // namespace

int main(int argc, char** argv) {
    const Options options = parse(argc, argv);

    SetTraceLogLevel(options.script.empty() ? LOG_WARNING : LOG_INFO);
    unsigned flags = FLAG_WINDOW_RESIZABLE;
    flags |= options.light ? 0u : static_cast<unsigned>(FLAG_MSAA_4X_HINT);
    flags |= options.script.empty() ? FLAG_VSYNC_HINT : FLAG_WINDOW_HIDDEN;
    SetConfigFlags(flags);
    InitWindow(options.width, options.height, "Belote & Coinche");
    SetWindowMinSize(800, 520);
    SetExitKey(KEY_NULL); // Esc must not throw a player out of a game
    SetTargetFPS(options.fps);

    int code = 0;
    try {
        runApp(options);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Erreur fatale : %s\n", e.what());
        code = 1;
    }
    CloseWindow();
    return code;
}
