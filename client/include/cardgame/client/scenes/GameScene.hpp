#pragma once

#include <array>
#include <vector>

#include "cardgame/cards/Card.hpp"
#include "cardgame/client/Scene.hpp"

namespace cardgame::client {

/// The heads-up display over the 3D table: scores, contract, name plates, the
/// auction panel and the result cards. Legal cards of the local hand are
/// computed with the shared rules for feedback only — the server re-validates.
class GameScene final : public Scene {
public:
    void run(AppContext& ctx) override;

private:
    void playHand(AppContext& ctx);
    void drawScores(const AppContext& ctx);
    void drawContract(const ClientState& s);
    void drawPlayers(const AppContext& ctx);
    void drawAuction(AppContext& ctx);
    void drawRoundResult(AppContext& ctx);
    void drawMatchOver(AppContext& ctx);

    std::vector<Card> legal_;
    double lastNow_{0.0};
    float dt_{0.0f};             ///< time since the previous frame, on the table's clock
    float autoTimer_{0.0f};      ///< throttles auto-play so a demo stays watchable
    float waiting_{0.0f};        ///< > 0 while a click awaits the server's answer
    Suit bidSuit_{Suit::None};   ///< Coinche: suit selected in the bid panel
    int bidValue_{80};           ///< Coinche: value selected in the bid panel
    std::array<float, 2> shownScore_{};
    std::array<float, 4> active_{}; ///< name plate highlight, animated
    float auction_{0.0f};        ///< auction panel opacity
};

} // namespace cardgame::client
