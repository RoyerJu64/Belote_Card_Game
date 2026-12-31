#include "cardgame/client/scenes/MainMenuScene.hpp"

#include "raylib.h"

#include "cardgame/net/Messages.hpp"

namespace cardgame::client {

void MainMenuScene::run(AppContext& ctx) {
    using namespace ui;
    constexpr float x = 96.0f;
    constexpr float w = 470.0f;
    const float top = kHeight / 2 - 330;

    // Self-driving demo/test mode: connect automatically.
    if (ctx.autoPlay && ctx.net.state() == ConnState::Idle) {
        loginSent_ = false;
        ctx.net.connect(host_.text, port_.text);
    }

    panel({x - 46, top - 50, w + 92, 770}, 26);
    text("Belote", x, top - 26, 104, theme::kText, Face::Title);
    text("& Coinche", x + 4, top + 74, 58, theme::kGold, Face::Title);
    for (int i = 0; i < 4; ++i) {
        suit(kOrdinarySuits[static_cast<std::size_t>(i)], x + 314 + static_cast<float>(i) * 42, top + 112, 28);
    }
    line(x, top + 164, x + w);

    label("PSEUDO", x, top + 192, 19);
    textField(name_, {x, top + 220, w, 58}, "votre pseudo");
    label("SERVEUR", x, top + 304, 19);
    textField(host_, {x, top + 332, w - 146, 58}, "adresse");
    label("PORT", x + w - 130, top + 304, 19);
    textField(port_, {x + w - 130, top + 332, 130, 58}, "5555");
    if (input().tab) {
        TextField* fields[] = {&name_, &host_, &port_};
        int next = 0;
        for (int i = 0; i < 3; ++i) {
            if (fields[i]->focused) { next = (i + 1) % 3; }
            fields[i]->focused = false;
        }
        fields[next]->focused = true;
    }

    const ConnState st = ctx.net.state();
    const bool ready = (st == ConnState::Idle || st == ConnState::Failed || st == ConnState::Closed) &&
                       !name_.text.empty();
    if (button({x, top + 424, w, 68}, st == ConnState::Connecting ? "Connexion…" : "S'attabler", ready,
               Style::Primary, 30) ||
        (ready && input().enter)) {
        loginSent_ = false;
        ctx.state.status.clear();
        ctx.net.connect(host_.text, port_.text);
    }

    // Seated nowhere (table full): hang up so another attempt is possible.
    if (st == ConnState::Connected && loginSent_ && !ctx.state.hasWelcome && !ctx.state.status.empty()) {
        ctx.net.close();
    }
    if (st == ConnState::Connected && !loginSent_) {
        ctx.net.send(net::pack(net::LoginMsg{.name = name_.text}));
        loginSent_ = true;
    }
    if (ctx.state.hasWelcome) {
        ctx.next = SceneId::Lobby;
    }

    if (st == ConnState::Failed) {
        text("Connexion impossible. Le serveur est-il lancé ?", x, top + 508, 22, theme::kWarning);
        text(ctx.net.error(), x, top + 536, 18, theme::kTextDim);
    } else if (!ctx.state.status.empty()) {
        text("Table complète, ou partie déjà commencée.", x, top + 508, 22, theme::kWarning);
        text(ctx.state.status, x, top + 536, 18, theme::kTextDim);
    }

    line(x, top + 578, x + w);
    label("RENDU", x, top + 613, 19);
    const bool full = ctx.renderer.quality == gfx::Quality::Full;
    if (button({x + 110, top + 598, 172, 48}, full ? "Complet" : "Léger", true, Style::Secondary, 22)) {
        ctx.renderer.quality = full ? gfx::Quality::Light : gfx::Quality::Full;
    }
    if (button({x + w - 172, top + 598, 172, 48}, "Plein écran", true, Style::Secondary, 22)) {
        ToggleBorderlessWindowed();
    }
}

} // namespace cardgame::client
