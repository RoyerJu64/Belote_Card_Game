#include "cardgame/client/scenes/LobbyScene.hpp"

#include "raylib.h"

#include "cardgame/client/Ui.hpp"
#include "cardgame/engine/GameTable.hpp" // GamePhase
#include "cardgame/net/Messages.hpp"

namespace cardgame::client {

void LobbyScene::run(AppContext& ctx) {
    using namespace ui;
    const float cx = ui::width() / 2.0f;
    const ClientState& s = ctx.state;
    constexpr float w = 980.0f;
    const float x = cx - w / 2;
    const float top = 206.0f;

    if (ctx.autoPlay) {
        selectedMode_ = ctx.startMode; // the demo's requested mode drives the toggle
    }

    DrawRectangleGradientV(0, 0, GetScreenWidth(), static_cast<int>(px(240)), {6, 10, 12, 225}, {6, 10, 12, 0});
    text("Le salon", cx, 72, 76, theme::kText, Face::Title, Align::Center);
    text("Les places libres seront tenues par des bots", cx, 154, 25, theme::kTextDim, Face::Book,
         Align::Center);

    panel({x, top, w, 716}, 26);

    // ---- Game-mode chooser ----
    label("LE JEU", x + 46, top + 40, 19);
    struct Mode { const char* name; const char* line; };
    const Mode modes[] = {{"Belote", "Enchère à la retourne"}, {"Coinche", "Enchères chiffrées, contre"}};
    for (int i = 0; i < 2; ++i) {
        const Rectangle r{x + 46 + static_cast<float>(i) * 454, top + 72, 434, 122};
        if (tile(r, selectedMode_ == i)) {
            selectedMode_ = static_cast<std::uint8_t>(i);
        }
        text(modes[i].name, r.x + 28, r.y + 20, 44, selectedMode_ == i ? theme::kGold : theme::kText, Face::Title);
        text(modes[i].line, r.x + 30, r.y + 74, 23, theme::kTextDim);
    }

    // ---- Seats: partners share a column ----
    const int mine = s.yourSeat % 2;
    for (int col = 0; col < 2; ++col) {
        const float px0 = x + 46 + static_cast<float>(col) * 454;
        label(col == 0 ? "VOTRE ÉQUIPE" : "LES ADVERSAIRES", px0, top + 230, 19);
        for (int row = 0; row < 2; ++row) {
            const int seat = (row * 2 + (col == 0 ? mine : 1 - mine)) % 4;
            const auto idx = static_cast<std::size_t>(seat);
            const Rectangle r{px0, top + 262 + static_cast<float>(row) * 104, 434, 88};
            const bool taken = s.occupied[idx];
            const bool you = seat == s.yourSeat;
            DrawRectangleRounded({px(r.x), px(r.y), px(r.width), px(r.height)}, 0.3f, 8,
                                 you ? Color{66, 52, 26, 230} : Color{26, 34, 38, 220});
            const float dot = r.x + 48;
            DrawCircleV({px(dot), px(r.y + 44)}, px(27), taken ? theme::kGold : Color{60, 66, 68, 255});
            const std::string initial = taken && !s.names[idx].empty() ? s.names[idx].substr(0, 1) : "?";
            text(initial, dot, r.y + 24, 38, taken ? theme::kInk : theme::kTextDim, Face::Title, Align::Center);
            text(taken ? s.names[idx] : "Place libre", r.x + 96, r.y + 18, 30, taken ? theme::kText : theme::kTextDim,
                 Face::Medium);
            text(you ? "C'est vous" : (taken ? "Prêt" : "Un bot s'assiéra ici"), r.x + 96, r.y + 51, 20, theme::kTextDim);
        }
    }

    const auto start = [&] {
        ctx.net.send(net::pack(net::StartGameMsg{.mode = selectedMode_}));
        startSent_ = true;
    };
    if (button({cx - 210, top + 520, 420, 76}, "Distribuer les cartes", true, Style::Primary, 32) || input().enter) {
        start();
    }
    if (button({cx - 110, top + 622, 220, 50}, "Quitter la table", true, Style::Secondary, 22)) {
        ctx.net.close();
        ctx.state = ClientState{};
        ctx.table.reset();
        startSent_ = false;
        ctx.next = SceneId::MainMenu;
        return;
    }
    if (!s.status.empty()) {
        text(s.status, cx, top + 684, 21, theme::kWarning, Face::Book, Align::Center);
    }

    // Self-driving demo/test mode: start as soon as we reach the lobby; the
    // server fills the empty seats with bots.
    if (ctx.autoPlay && !startSent_ && s.phase == static_cast<std::uint8_t>(GamePhase::Lobby)) {
        start();
    }

    // The server opens the auction (or deals) -> move to the table.
    if (s.phase != static_cast<std::uint8_t>(GamePhase::Lobby)) {
        startSent_ = false;
        ctx.next = SceneId::Game;
    }
}

} // namespace cardgame::client
