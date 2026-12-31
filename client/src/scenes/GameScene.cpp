#include "cardgame/client/scenes/GameScene.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

#include "raylib.h"

#include "cardgame/client/Ui.hpp"
#include "cardgame/engine/Bidding.hpp" // BidAction::Kind
#include "cardgame/engine/GameTable.hpp" // GamePhase
#include "cardgame/engine/Player.hpp"
#include "cardgame/engine/Trick.hpp"
#include "cardgame/games/belote/BeloteRules.hpp"
#include "cardgame/games/coinche/CoincheBidding.hpp" // kCoincheCapot
#include "cardgame/net/Messages.hpp"

namespace cardgame::client {

using namespace ui;

namespace {

// Recomputes the legal cards in the local hand using the SHARED rules, exactly
// like the server would. Purely for UI feedback — the server remains the source
// of truth and re-validates every move.
std::vector<Card> computeLegal(const ClientState& s) {
    const BeloteRules rules;
    std::vector<Player> players;
    players.reserve(4);
    for (PlayerId seat = 0; seat < 4; ++seat) {
        players.emplace_back(seat, "");
    }
    players[s.yourSeat].receive(s.hand);

    Trick trick;
    for (const PlayedCard& pc : s.trick) {
        trick.add(pc.player, pc.card);
    }

    const GameView view{players, trick, s.trump, s.yourSeat};
    std::vector<Card> legal;
    for (const Card& c : s.hand) {
        if (rules.isLegalPlay(view, c)) {
            legal.push_back(c);
        }
    }
    return legal;
}

std::string nameOf(const ClientState& s, int seat) {
    if (seat == s.yourSeat) {
        return "Vous";
    }
    const std::string& n = s.names[static_cast<std::size_t>(seat % 4)];
    return n.empty() ? "Joueur " + std::to_string(seat + 1) : n;
}

std::string valueName(int value) { return value >= kCoincheCapot ? "Capot" : std::to_string(value); }

void sendBid(AppContext& ctx, BidAction::Kind kind, Suit suit = Suit::None, int value = 0) {
    ctx.net.send(net::pack(net::BidMsg{.kind = static_cast<std::uint8_t>(kind),
                                       .suit = static_cast<std::uint8_t>(suit),
                                       .value = value}));
}

float smooth(float from, float to, float speed) {
    return to + (from - to) * std::exp(-speed * std::min(GetFrameTime(), 0.05f));
}

/// Suit button for the auction: a big pip over its name.
bool suitTile(Suit s, Rectangle r, bool selected) {
    const bool hit = tile(r, selected);
    ui::suit(s, r.x + r.width / 2, r.y + r.height * 0.40f, r.height * 0.50f);
    text(suitName(s), r.x + r.width / 2, r.y + r.height - 31, 21, theme::kTextDim, Face::Medium, Align::Center);
    return hit;
}

} // namespace

void GameScene::run(AppContext& ctx) {
    ClientState& s = ctx.state;
    dt_ = static_cast<float>(ctx.table.now() - lastNow_);
    lastNow_ = ctx.table.now();
    waiting_ = std::max(0.0f, waiting_ - dt_);

    playHand(ctx);
    drawPlayers(ctx);
    drawContract(s);
    drawScores(ctx);
    drawAuction(ctx);

    if (!s.status.empty()) {
        const float w = textWidth(s.status, 24) + 60;
        panel({ui::width() / 2 - w / 2, 640, w, 54}, 14);
        text(s.status, ui::width() / 2, 654, 24, theme::kWarning, Face::Book, Align::Center);
    }
    drawRoundResult(ctx);
    drawMatchOver(ctx);

    if (ctx.net.state() == ConnState::Failed) {
        panel({ui::width() / 2 - 300, 420, 600, 210}, 24, 1.0f, true);
        text("Connexion perdue", ui::width() / 2, 448, 44, theme::kText, Face::Title, Align::Center);
        if (button({ui::width() / 2 - 150, 536, 300, 60}, "Retour au menu", true, Style::Primary)) {
            s = ClientState{};
            ctx.table.reset();
            ctx.next = SceneId::MainMenu;
        }
    }
}

void GameScene::playHand(AppContext& ctx) {
    ClientState& s = ctx.state;
    const bool turn = s.myTurn() && ctx.table.settled() && waiting_ <= 0.0f && !s.matchOver;
    if (!turn) {
        ctx.table.setPlayable(nullptr);
        ctx.table.setHovered(pointerBusy() ? std::nullopt : ctx.table.pick(input().mouse));
        autoTimer_ = s.myBidTurn() ? autoTimer_ : 0.0f;
        return;
    }
    legal_ = computeLegal(s);
    ctx.table.setPlayable(&legal_);

    const auto play = [&](const Card& card) {
        ctx.net.send(net::pack(net::PlayCardMsg{.card = card}));
        waiting_ = 1.5f; // re-enabled earlier by the next snapshot's animation
    };
    const auto picked = pointerBusy() ? std::nullopt : ctx.table.pick(input().mouse);
    ctx.table.setHovered(picked);
    if (picked && input().pressed && std::find(legal_.begin(), legal_.end(), *picked) != legal_.end()) {
        play(*picked);
        return;
    }
    if (ctx.autoPlay && !legal_.empty()) {
        autoTimer_ += dt_;
        if (autoTimer_ >= 0.6f) {
            autoTimer_ = 0.0f;
            play(legal_.front());
        }
    }
}

void GameScene::drawScores(const AppContext& ctx) {
    const ClientState& s = ctx.state;
    const int us = s.yourSeat % 2;
    const float goal[2] = {static_cast<float>(us == 0 ? s.scoreA : s.scoreB),
                           static_cast<float>(us == 0 ? s.scoreB : s.scoreA)};
    // The snapshot already holds the new total while the last trick is still on
    // the table: do not spoil it.
    const bool reveal = ctx.table.settled() || ctx.table.roundResult() || s.bidding();
    for (std::size_t i = 0; i < 2; ++i) {
        if (reveal) {
            shownScore_[i] = std::fabs(shownScore_[i] - goal[i]) < 0.6f ? goal[i] : smooth(shownScore_[i], goal[i], 4.0f);
        }
    }
    const float x = ui::width() - 330;
    panel({x, 28, 300, 128});
    DrawRectangleRec({px(x + 150), px(50), std::max(1.0f, px(1.4f)), px(84)}, theme::kGoldDim);
    const char* names[2] = {"NOUS", "EUX"};
    for (int i = 0; i < 2; ++i) {
        const float cx = x + 75 + 150 * static_cast<float>(i);
        label(names[i], cx, 48, 18, i == 0 ? theme::kGold : theme::kTextDim, Align::Center);
        text(std::to_string(static_cast<int>(std::lround(shownScore_[static_cast<std::size_t>(i)]))), cx, 72, 54,
             theme::kText, Face::Title, Align::Center);
    }
}

void GameScene::drawContract(const ClientState& s) {
    if (s.contractTaker == 0xFF) {
        return;
    }
    panel({30, 28, 330, 128});
    ui::suit(s.contractSuit, 92, 92, 66);
    const std::string head = s.mode == 1 ? valueName(s.contractValue) + " " + suitName(s.contractSuit)
                                         : suitName(s.contractSuit);
    text(head, 142, 50, 36, theme::kText, Face::Title);
    std::string sub = s.contractTaker == s.yourSeat ? "Vous avez pris" : "Pris par " + nameOf(s, s.contractTaker);
    if (s.mode == 1) {
        sub = s.contractTaker == s.yourSeat ? "Votre contrat" : "Contrat de " + nameOf(s, s.contractTaker);
    }
    text(sub, 143, 98, 22, theme::kTextDim);
    if (s.contractMult > 1) {
        const char* tag = s.contractMult == 4 ? "SURCOINCHÉ ×4" : "COINCHÉ ×2";
        const float w = s.contractMult == 4 ? 200.0f : 160.0f;
        DrawRectangleRounded({px(30), px(166), px(w), px(38)}, 0.5f, 8, {150, 36, 42, 240});
        label(tag, 30 + w / 2, 175, 18, theme::kText, Align::Center);
    }
}

void GameScene::drawPlayers(const AppContext& ctx) {
    const ClientState& s = ctx.state;
    const bool playing = s.phase == static_cast<std::uint8_t>(GamePhase::Playing);
    for (int r = 0; r < 4; ++r) {
        const int seat = (s.yourSeat + r) % 4;
        const auto idx = static_cast<std::size_t>(seat);
        const bool active = !s.matchOver && ((playing && s.currentPlayer == seat) || (s.bidding() && s.bidder == seat));
        active_[idx] = smooth(active_[idx], active ? 1.0f : 0.0f, 10.0f);

        float cx = 0;
        float y = 0;
        if (r == 0) {
            cx = ui::width() / 2;
            y = 752;
        } else {
            const Vector2 a = ctx.table.anchor(r);
            cx = std::clamp(a.x / scale(), 120.0f, ui::width() - 120.0f);
            y = std::max(14.0f, a.y / scale() - 56);
        }

        const auto& bubble = ctx.table.bubble(seat);
        if (r > 0) {
            const std::string name = nameOf(s, seat);
            const float w = std::max(120.0f, textWidth(name, 25, Face::Medium) + 48);
            const Rectangle plate{cx - w / 2, y, w, 44};
            if (active_[idx] > 0.02f) {
                const float pulse = 0.75f + 0.25f * std::sin(static_cast<float>(ctx.table.now()) * 5.0f);
                for (int k = 1; k <= 4; ++k) {
                    const auto e = static_cast<float>(k) * 4.0f;
                    DrawRectangleRounded({px(plate.x - e), px(plate.y - e), px(w + 2 * e), px(44 + 2 * e)}, 1.0f, 10,
                                         fade(theme::kGold, 0.10f * active_[idx] * pulse));
                }
            }
            DrawRectangleRounded({px(plate.x), px(plate.y), px(w), px(44)}, 1.0f, 10, theme::kPanel);
            DrawRectangleRoundedLines({px(plate.x), px(plate.y), px(w), px(44)}, 1.0f, 10, std::max(1.0f, px(1.6f)),
                                      fade(theme::kGold, 0.3f + 0.7f * active_[idx]));
            text(name, cx, y + 8, 25, theme::kText, Face::Medium, Align::Center);
        } else if (active && ctx.table.settled() && playing) {
            const float o = active_[idx];
            DrawRectangleRounded({px(cx - 124), px(692), px(248), px(48)}, 1.0f, 10, fade(theme::kPanel, o));
            text("À vous de jouer", cx, 700, 28, fade(theme::kGold, o), Face::Medium, Align::Center);
        }

        if (bubble.since >= 0.0) {
            const auto age = static_cast<float>(ctx.table.now() - bubble.since);
            const float in = std::clamp(age * 6.0f, 0.0f, 1.0f);
            const float size = bubble.pass ? 25.0f : 34.0f;
            const float opacity = bubble.pass ? in * std::clamp(4.0f - age, 0.72f, 0.95f) : in;
            const bool pip = bubble.suit != Suit::None;
            const Face face = bubble.pass ? Face::Book : Face::Title;
            const float tw = textWidth(bubble.text, size, face);
            const float w = tw + (pip ? 46.0f : 0.0f) + 44;
            const float h = size + 26;
            const float by = (r == 0 ? 690.0f : y + 52) + 10.0f * (1.0f - in);
            const float bx = r == 0 ? cx - 420 : cx;
            DrawRectangleRounded({px(bx - w / 2), px(by), px(w), px(h)}, 0.55f, 10, fade({247, 241, 227, 255}, opacity));
            const Color ink = fade({34, 26, 22, 255}, opacity);
            text(bubble.text, bx - w / 2 + 22, by + 12, size, ink, face);
            if (pip) {
                const float ix = bx + w / 2 - 38;
                const bool red = bubble.suit == Suit::Hearts || bubble.suit == Suit::Diamonds;
                DrawTexturePro(ctx.renderer.suitIcons(), {256.0f * static_cast<float>(bubble.suit), 0, 256, 256},
                               {px(ix - 15), px(by + h / 2 - 15), px(30), px(30)}, {0, 0}, 0,
                               fade(red ? Color{182, 32, 44, 255} : Color{26, 26, 32, 255}, opacity));
            }
        }
    }
}

void GameScene::drawAuction(AppContext& ctx) {
    ClientState& s = ctx.state;
    const bool open = s.myBidTurn() && ctx.table.settled() && waiting_ <= 0.0f;
    auction_ = open ? smooth(auction_, 1.0f, 12.0f) : 0.0f;
    if (!open) {
        return;
    }

    // ---- Auto mode: pass after a short pause (bots take on strong hands) ----
    if (ctx.autoPlay) {
        autoTimer_ += dt_;
        if (autoTimer_ >= 0.6f) {
            autoTimer_ = 0.0f;
            waiting_ = 1.5f;
            sendBid(ctx, BidAction::Kind::Pass);
        }
        return;
    }

    const auto bid = [&](BidAction::Kind kind, Suit suit = Suit::None, int value = 0) {
        waiting_ = 1.5f;
        sendBid(ctx, kind, suit, value);
    };
    const float cx = ui::width() / 2;
    const float slide = 26.0f * (1.0f - auction_);

    if (s.mode == 0) {
        const Suit up = s.upcard.suit();
        if (s.auctionRound == 0) {
            const float y = 566 + slide;
            panel({cx - 310, y, 620, 150}, 22, auction_, true);
            label("PRENEZ-VOUS À LA RETOURNE ?", cx, y + 24, 19, theme::kTextDim, Align::Center);
            if (button({cx - 282, y + 62, 330, 62}, std::string{"Prendre à "} + suitName(up), true, Style::Primary, 28)) {
                bid(BidAction::Kind::Take, up);
            }
            if (button({cx + 66, y + 62, 216, 62}, "Passer", true, Style::Secondary, 28)) {
                bid(BidAction::Kind::Pass);
            }
        } else {
            const float y = 540 + slide;
            panel({cx - 350, y, 700, 190}, 22, auction_, true);
            label("DEUXIÈME TOUR : UNE AUTRE COULEUR ?", cx, y + 22, 19, theme::kTextDim, Align::Center);
            int slot = 0;
            for (const Suit suit : kOrdinarySuits) {
                if (suit == up) {
                    continue;
                }
                if (suitTile(suit, {cx - 322 + static_cast<float>(slot) * 144, y + 54, 132, 112}, false)) {
                    bid(BidAction::Kind::Take, suit);
                }
                ++slot;
            }
            if (button({cx + 122, y + 54, 200, 112}, "Passer", true, Style::Secondary, 28)) {
                bid(BidAction::Kind::Pass);
            }
        }
        return;
    }

    // ---- Coinche: pick suit + value, then announce / pass / coincher ----
    const bool taken = s.contractTaker != 0xFF;
    const bool ours = taken && (s.contractTaker % 2) == (s.yourSeat % 2);
    const int floor = taken ? std::min(s.contractValue + 10, kCoincheCapot) : 80;
    if (bidValue_ < floor) {
        bidValue_ = floor > 160 ? kCoincheCapot : floor;
    }
    const float y = 452 + slide;
    panel({cx - 400, y, 800, 282}, 22, auction_, true);
    int slot = 0;
    for (const Suit suit : kOrdinarySuits) {
        if (suitTile(suit, {cx - 372 + static_cast<float>(slot) * 106, y + 28, 96, 112}, bidSuit_ == suit)) {
            bidSuit_ = suit;
        }
        ++slot;
    }
    const float vx = cx + 72;
    if (button({vx, y + 28, 60, 112}, "−", bidValue_ > floor, Style::Secondary, 40)) {
        bidValue_ = bidValue_ >= kCoincheCapot ? 160 : bidValue_ - 10;
    }
    text(valueName(bidValue_), vx + 150, y + 50, bidValue_ >= kCoincheCapot ? 50.0f : 62.0f, theme::kGold, Face::Title,
         Align::Center);
    if (button({vx + 240, y + 28, 60, 112}, "+", bidValue_ < kCoincheCapot, Style::Secondary, 40)) {
        bidValue_ = bidValue_ >= 160 ? kCoincheCapot : bidValue_ + 10;
    }

    const bool higher = !taken || bidValue_ > s.contractValue;
    const bool canAnnounce = bidSuit_ != Suit::None && s.contractMult == 1 && higher;
    const std::string call = canAnnounce ? "Annoncer " + valueName(bidValue_) + " " + suitName(bidSuit_)
                             : bidSuit_ == Suit::None ? "Choisissez une couleur" : "Annonce impossible";
    const bool canCoinche = taken && s.contractMult == 1 && !ours;
    const bool canSur = taken && s.contractMult == 2 && ours;
    const bool third = canCoinche || canSur;
    const float mainW = third ? 372.0f : 500.0f;
    if (button({cx - 372, y + 168, mainW, 82}, call, canAnnounce, Style::Primary, 28)) {
        bid(BidAction::Kind::Take, bidSuit_, bidValue_);
        bidSuit_ = Suit::None;
        bidValue_ = 80;
    }
    if (button({cx - 372 + mainW + 14, y + 168, third ? 150.0f : 230.0f, 82}, "Passer", true, Style::Secondary, 28)) {
        bid(BidAction::Kind::Pass);
    }
    if (third && button({cx - 372 + mainW + 178, y + 168, 194, 82}, canSur ? "Surcoincher" : "Coincher", true,
                        Style::Danger, 28)) {
        bid(canSur ? BidAction::Kind::Surcoinche : BidAction::Kind::Coinche);
    }
}

void GameScene::drawRoundResult(AppContext& ctx) {
    const auto& round = ctx.table.roundResult();
    if (!round) {
        return;
    }
    const ClientState& s = ctx.state;
    const auto age = static_cast<float>(ctx.table.roundResultAge());
    const float in = std::clamp(age * 4.0f, 0.0f, 1.0f);
    const float cx = ui::width() / 2;
    const float y = 300 + 30 * (1 - in) * (1 - in);
    const bool a = s.yourSeat % 2 == 0;
    const int us = a ? round->deltaA : round->deltaB;
    const int them = a ? round->deltaB : round->deltaA;

    panel({cx - 330, y, 660, 330}, 28, in, true);
    text(us > them ? "Donne gagnée" : (us < them ? "Donne perdue" : "Donne nulle"), cx, y + 34, 56, theme::kText,
         Face::Title, Align::Center);
    line(cx - 200, y + 112, cx + 200);
    const float count = std::clamp((age - 0.25f) / 0.8f, 0.0f, 1.0f);
    const int deltas[2] = {us, them};
    const int totals[2] = {a ? round->totalA : round->totalB, a ? round->totalB : round->totalA};
    const char* names[2] = {"NOUS", "EUX"};
    for (int i = 0; i < 2; ++i) {
        const float px0 = cx - 150 + 300 * static_cast<float>(i);
        label(names[i], px0, y + 134, 20, i == 0 ? theme::kGold : theme::kTextDim, Align::Center);
        text("+" + std::to_string(static_cast<int>(std::lround(static_cast<float>(deltas[i]) * count))), px0, y + 158, 72,
             theme::kText, Face::Title, Align::Center);
        text("Total " + std::to_string(totals[i]), px0, y + 240, 24, theme::kTextDim, Face::Book, Align::Center);
    }
    if (age > 1.2f && !s.matchOver) {
        text("Cliquez pour continuer", cx, y + 284, 21, fade(theme::kTextDim, 0.8f), Face::Book, Align::Center);
    }
    if (input().pressed && age > 0.5f) {
        ctx.table.skipPause();
    }
}

void GameScene::drawMatchOver(AppContext& ctx) {
    ClientState& s = ctx.state;
    if (!s.matchOver || !ctx.table.settled()) {
        return;
    }
    const bool won = s.winningTeam == s.yourSeat % 2;
    const float cx = ui::width() / 2;
    panel({cx - 390, 270, 780, 400}, 30, 1.0f, true);
    text(won ? "Victoire !" : "Défaite", cx, 300, 104, won ? theme::kGold : theme::kText, Face::Title, Align::Center);
    text(won ? "La table est à vous." : "La revanche vous attend.", cx, 420, 28, theme::kTextDim, Face::Book, Align::Center);
    const bool a = s.yourSeat % 2 == 0;
    text(std::to_string(a ? s.scoreA : s.scoreB) + " – " + std::to_string(a ? s.scoreB : s.scoreA), cx, 464, 64,
         theme::kText, Face::Title, Align::Center);
    if (button({cx - 330, 570, 320, 66}, "Rejouer", waiting_ <= 0.0f, Style::Primary, 30)) {
        waiting_ = 2.0f;
        ctx.net.send(net::pack(net::StartGameMsg{.mode = s.mode}));
    }
    if (button({cx + 10, 570, 320, 66}, "Quitter la table", true, Style::Secondary, 28)) {
        ctx.net.close();
        s = ClientState{}; // forget this match before reconnecting
        ctx.table.reset();
        ctx.next = SceneId::MainMenu;
    }
}

} // namespace cardgame::client
