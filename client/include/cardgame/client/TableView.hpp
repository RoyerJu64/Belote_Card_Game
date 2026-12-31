#pragma once

#include <array>
#include <deque>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "raylib.h"

#include "cardgame/cards/Card.hpp"
#include "cardgame/client/ClientState.hpp"
#include "cardgame/client/gfx/Renderer.hpp"
#include "cardgame/net/Messages.hpp"
#include "cardgame/net/Packet.hpp"

namespace cardgame::client {

/// The stage director. The server answers in bursts (three bots play within a
/// millisecond); this class queues its packets, folds them one by one into the
/// `ClientState`, and turns each change into card movements, waiting for the
/// previous one to be readable before starting the next.
///
/// It owns the 32 card actors and the camera, never any game logic.
class TableView {
public:
    enum class Shot { Menu, Lobby, Table };

    struct Bubble {
        std::string text;
        Suit suit{Suit::None};
        bool pass{false};
        double since{-1.0}; ///< < 0 when hidden
    };

    TableView();

    void enqueue(net::Packet packet);
    void update(float dt, ClientState& state, Shot shot);
    [[nodiscard]] const gfx::FrameScene& scene() const noexcept { return scene_; }

    /// Back to the menu's still life.
    void reset();

    /// True when everything received has been shown: safe to ask for input.
    [[nodiscard]] bool settled() const noexcept { return queue_.empty() && now_ >= busyUntil_; }

    /// Marks which cards of the local hand may be played (null: not our turn).
    void setPlayable(const std::vector<Card>* legal);
    void setHovered(std::optional<Card> card) { hovered_ = card; }
    [[nodiscard]] std::optional<Card> pick(Vector2 mouse) const;

    /// Screen position above a player's cards; `rel` 1 left, 2 across, 3 right.
    [[nodiscard]] Vector2 anchor(int rel) const;
    [[nodiscard]] const Bubble& bubble(int seat) const { return bubbles_[static_cast<std::size_t>(seat)]; }
    [[nodiscard]] const std::optional<net::RoundResultMsg>& roundResult() const noexcept { return round_; }
    [[nodiscard]] double roundResultAge() const noexcept { return now_ - roundSince_; }
    void skipPause();
    [[nodiscard]] double now() const noexcept { return now_; }

    float parallax{1.0f}; ///< mouse-driven camera sway; 0 disables it

private:
    enum class Zone { Deck, Hand, Upcard, Trick, Pile, Show };

    struct Pose {
        Vector3 pos{};
        Quaternion rot{0, 0, 0, 1};
        float scale{1.0f};
    };

    struct Actor {
        Card card{};
        bool known{false};
        Zone zone{Zone::Deck};
        int owner{0};  ///< seat (Hand, Trick) or team (Pile)
        int order{0};  ///< rank inside the zone
        float jitter{0.0f};
        Pose cur{};
        Pose from{};
        double start{-1.0}; ///< flight start; < 0 when resting
        float duration{0.4f};
        float arc{0.0f};
        float lift{0.0f};
        float glow{0.0f};
        float dim{0.0f};
        float flash{0.0f};
        double flashAt{-1.0};
    };

    struct Mote {
        Vector3 pos;
        Vector3 vel;
        float phase;
    };
    struct Paper {
        Vector3 pos, vel, spinAxis;
        float angle, spin;
        Color color;
    };

    void process(const net::Packet& packet, ClientState& state);
    void onGameState(const ClientState& before, const ClientState& after);
    void startDeal(const ClientState& s);
    void completeDeal(const ClientState& s);
    void playCard(int seat, const Card& card, float delay = 0.0f);
    void collectTrick(int winner);
    void say(int seat, std::string text, Suit suit = Suit::None, bool pass = false);
    void launch(Actor& a, double at, float duration, float arc);
    void dealTo(int seat, int count, double& t, const std::vector<Card>& mine, std::size_t& next);

    [[nodiscard]] int rel(int seat) const { return (seat - you_ + 4) % 4; }
    [[nodiscard]] std::vector<const Actor*> sortedHand() const;
    [[nodiscard]] Pose handPose(int index, int count, float lift) const;
    [[nodiscard]] Pose rivalPose(int rel, int index, int count) const;
    [[nodiscard]] Pose restPose(const Actor& a) const;
    void indexHands();
    void updateCamera(float dt, Shot shot);
    void buildScene(const ClientState& state);
    void updateAmbience(float dt, const ClientState& state);

    std::vector<Actor> actors_;
    std::deque<net::Packet> queue_;
    std::deque<std::pair<double, std::function<void()>>> later_;
    std::array<Bubble, 4> bubbles_{};
    std::optional<net::RoundResultMsg> round_;
    double roundSince_{0.0};
    double now_{0.0};
    double busyUntil_{0.0};

    int you_{0};
    int dealer_{0};
    Suit trump_{Suit::None};
    int trickCount_{0};
    std::array<int, 2> pileCount_{};
    std::vector<int> slot_;       ///< fan index of each actor
    std::array<int, 4> handSize_{};
    std::optional<Card> hovered_;
    std::optional<std::vector<Card>> playable_;

    Suit medal_{Suit::None};
    double medalSince_{-10.0};
    Vector3 dealerPos_{};
    Vector3 eye_{0, 5, 12};
    Vector3 look_{};
    float fov_{44.0f};
    std::vector<Mote> motes_;
    std::vector<Paper> papers_;
    bool celebrated_{false};
    std::mt19937 rng_{20240614u};
    gfx::FrameScene scene_;
};

} // namespace cardgame::client
