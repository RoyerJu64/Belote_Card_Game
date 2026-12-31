#include "cardgame/client/TableView.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "raymath.h"

#include "cardgame/engine/Bidding.hpp"
#include "cardgame/engine/GameTable.hpp" // GamePhase
#include "cardgame/games/coinche/CoincheBidding.hpp" // kCoincheCapot

namespace cardgame::client {

namespace {

constexpr float kTableY = 0.022f; ///< resting height of the first card on the felt
constexpr float kStack = gfx::kCardT + 0.001f;
constexpr float kHandDistance = 6.3f;
constexpr float kHandSpacing = 0.64f;

float easeInOut(float t) { return t * t * (3.0f - 2.0f * t); }
float easeOut(float t) { return 1.0f - std::pow(1.0f - t, 3.0f); }
float approach(float from, float to, float speed, float dt) {
    return to + (from - to) * std::exp(-speed * dt);
}

Quaternion yaw(float a) { return QuaternionFromAxisAngle({0, 1, 0}, a); }
Quaternion pitch(float a) { return QuaternionFromAxisAngle({1, 0, 0}, a); }
Quaternion faceDown() { return QuaternionFromAxisAngle({0, 0, 1}, PI); }

/// Orientation of a card whose face looks along `normal` and whose top edge
/// points towards `up`.
Quaternion facing(Vector3 normal, Vector3 up) {
    const Vector3 y = Vector3Normalize(normal);
    const Vector3 x = Vector3Normalize(Vector3CrossProduct(up, y));
    const Vector3 z = Vector3CrossProduct(x, y);
    Matrix m = MatrixIdentity();
    m.m0 = x.x;  m.m1 = x.y;  m.m2 = x.z;
    m.m4 = y.x;  m.m5 = y.y;  m.m6 = y.z;
    m.m8 = z.x;  m.m9 = z.y;  m.m10 = z.z;
    return QuaternionNormalize(QuaternionFromMatrix(m));
}

int faceIndex(const Card& c) {
    static constexpr std::array<int, 15> kColumn{0, 7, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7};
    return static_cast<int>(c.suit()) * 8 + kColumn[std::min<std::size_t>(c.rank(), 14)];
}

/// Unit direction from the table centre towards a player.
Vector3 seatDir(int rel) {
    switch (rel) {
        case 0:  return {0, 0, 1};
        case 1:  return {-1, 0, 0};
        case 2:  return {0, 0, -1};
        default: return {1, 0, 0};
    }
}
Vector3 seatSide(int rel) { // the player's right-hand side
    const Vector3 d = seatDir(rel);
    return {d.z, 0, -d.x};
}
Vector3 on(int rel, float out, float side) {
    const Vector3 d = seatDir(rel);
    const Vector3 s = seatSide(rel);
    return {d.x * out + s.x * side, 0, d.z * out + s.z * side};
}

/// Display order inside a hand: suits alternate colours, strongest on the left,
/// trumps first.
int sortKey(const Card& c, Suit trump) {
    static constexpr std::array<int, 15> kPlain{0, 0, 0, 0, 0, 0, 0, 7, 6, 5, 1, 4, 3, 2, 0};
    static constexpr std::array<int, 15> kTrump{0, 2, 0, 0, 0, 0, 0, 7, 6, 1, 3, 0, 5, 4, 2};
    static constexpr std::array<int, 4> kSuit{2, 3, 1, 0}; // ♠ ♥ ♣ ♦
    const bool t = c.suit() == trump;
    const auto s = std::min<std::size_t>(static_cast<std::size_t>(c.suit()), 3);
    const auto r = std::min<std::size_t>(c.rank(), 14);
    return (t ? 0 : (1 + kSuit[s])) * 10 + (t ? kTrump[r] : kPlain[r]);
}

} // namespace

TableView::TableView() {
    std::uniform_real_distribution<float> u{-1.0f, 1.0f};
    for (int i = 0; i < 70; ++i) {
        motes_.push_back({{u(rng_) * 5.5f, 3.4f + u(rng_) * 3.0f, u(rng_) * 5.5f},
                          {u(rng_) * 0.05f, u(rng_) * 0.03f, u(rng_) * 0.05f},
                          u(rng_) * PI});
    }
    reset();
}

void TableView::reset() {
    queue_.clear();
    later_.clear();
    bubbles_ = {};
    round_.reset();
    playable_.reset();
    hovered_.reset();
    papers_.clear();
    celebrated_ = false;
    busyUntil_ = now_;
    you_ = 0;
    dealer_ = 0;
    trump_ = medal_ = Suit::None;
    trickCount_ = 0;
    pileCount_ = {};

    static const std::array<Card, 5> kShow{Card{Suit::Spades, 1}, Card{Suit::Hearts, 13},
                                           Card{Suit::Clubs, 12}, Card{Suit::Diamonds, 11},
                                           Card{Suit::Hearts, 1}};
    std::uniform_real_distribution<float> u{-1.0f, 1.0f};
    actors_.assign(32, Actor{});
    for (std::size_t i = 0; i < actors_.size(); ++i) {
        Actor& a = actors_[i];
        a.jitter = u(rng_);
        if (i < kShow.size()) {
            a.zone = Zone::Show;
            a.card = kShow[i];
            a.known = true;
            a.order = static_cast<int>(i);
        } else {
            a.order = static_cast<int>(i - kShow.size());
        }
    }
    indexHands();
    for (Actor& a : actors_) {
        a.cur = restPose(a);
    }
    dealerPos_ = on(0, 3.9f, -1.25f);
}

void TableView::enqueue(net::Packet packet) { queue_.push_back(std::move(packet)); }

void TableView::skipPause() {
    if (round_ && roundResultAge() > 0.5) {
        round_.reset();
        busyUntil_ = now_;
    }
}

void TableView::setPlayable(const std::vector<Card>* legal) {
    if (legal != nullptr) {
        playable_ = *legal;
    } else {
        playable_.reset();
    }
}

// ---------------------------------------------------------------- server events

void TableView::process(const net::Packet& packet, ClientState& state) {
    using namespace net;
    const ClientState before = state;
    state.apply(packet);
    you_ = state.yourSeat;

    switch (packet.type) {
        case MessageType::GameState:
            onGameState(before, state);
            break;
        case MessageType::BidMade: {
            const auto msg = unpack<BidMadeMsg>(packet);
            const auto suit = static_cast<Suit>(msg.suit);
            switch (static_cast<BidAction::Kind>(msg.kind)) {
                case BidAction::Kind::Pass: say(msg.seat, "Je passe", Suit::None, true); break;
                case BidAction::Kind::Take:
                    say(msg.seat,
                        msg.value >= kCoincheCapot ? "Capot"
                        : msg.value > 0            ? std::to_string(msg.value)
                                                   : "Je prends",
                        suit);
                    break;
                case BidAction::Kind::Coinche: say(msg.seat, "Coinché !"); break;
                case BidAction::Kind::Surcoinche: say(msg.seat, "Surcoinché !"); break;
            }
            busyUntil_ = now_ + (msg.seat % 4 == you_ ? 0.35 : 0.85);
            break;
        }
        case MessageType::TrickWon: {
            const auto msg = unpack<TrickWonMsg>(packet);
            for (const PlayedCard& play : msg.plays) {
                const bool shown = std::any_of(actors_.begin(), actors_.end(), [&](const Actor& a) {
                    return a.zone == Zone::Trick && a.known && a.card == play.card;
                });
                if (!shown) {
                    playCard(play.player, play.card);
                }
            }
            for (Actor& a : actors_) {
                if (a.zone == Zone::Trick && a.owner == msg.winner) {
                    a.flashAt = now_ + 0.45;
                }
            }
            const int winner = msg.winner;
            later_.emplace_back(now_ + 1.35, [this, winner] { collectTrick(winner); });
            busyUntil_ = now_ + 1.85;
            break;
        }
        case MessageType::RoundResult:
            round_ = unpack<RoundResultMsg>(packet);
            roundSince_ = now_;
            busyUntil_ = now_ + 5.0;
            break;
        default:
            break;
    }
}

void TableView::onGameState(const ClientState& before, const ClientState& after) {
    const auto playing = static_cast<std::uint8_t>(GamePhase::Playing);
    const bool newDeal = after.bidding() && (!before.bidding() || before.dealer != after.dealer);
    const bool playStarts = after.phase == playing && before.phase != playing;

    if (newDeal) {
        startDeal(after);
    } else if (playStarts) {
        completeDeal(after);
    } else if (after.phase == playing) {
        for (std::size_t i = before.trick.size(); i < after.trick.size(); ++i) {
            playCard(after.trick[i].player, after.trick[i].card);
            busyUntil_ = now_ + 0.62;
        }
        // An older server does not announce completed tricks: clear the table anyway.
        const bool stale = after.trick.empty() &&
                           std::any_of(actors_.begin(), actors_.end(),
                                       [](const Actor& a) { return a.zone == Zone::Trick; });
        if (stale) {
            collectTrick(after.currentPlayer);
            busyUntil_ = now_ + 0.5;
        }
    }

    const Suit medal = after.contractTaker != 0xFF ? after.contractSuit : Suit::None;
    if (medal != medal_) {
        medal_ = medal;
        medalSince_ = now_;
    }
}

void TableView::launch(Actor& a, double at, float duration, float arc) {
    a.from = a.cur;
    a.start = at;
    a.duration = duration;
    a.arc = arc;
}

/// Hands `count` cards from the top of the deck to `seat`, in one packet.
void TableView::dealTo(int seat, int count, double& t, const std::vector<Card>& mine,
                       std::size_t& next) {
    for (int k = 0; k < count; ++k) {
        Actor* top = nullptr;
        for (Actor& a : actors_) {
            if (a.zone == Zone::Deck && (top == nullptr || a.order > top->order)) {
                top = &a;
            }
        }
        if (top == nullptr) {
            return;
        }
        top->zone = Zone::Hand;
        top->owner = seat;
        top->order = static_cast<int>(100.0 * t); // later cards sit further right
        top->known = false;
        if (seat == you_ && next < mine.size()) {
            top->card = mine[next++];
            top->known = true;
        }
        launch(*top, t, 0.42f, seat == you_ ? 0.7f : 0.9f);
        t += 0.045;
    }
    t += 0.07;
}

void TableView::startDeal(const ClientState& s) {
    later_.clear();
    bubbles_ = {};
    round_.reset();
    dealer_ = s.dealer;
    trump_ = Suit::None;
    trickCount_ = 0;
    pileCount_ = {};
    papers_.clear();
    celebrated_ = false;

    // Gather whatever is lying around into a fresh deck next to the dealer.
    int order = 0;
    for (Actor& a : actors_) {
        a.zone = Zone::Deck;
        a.order = order++;
        a.flash = 0.0f;
        a.flashAt = -1.0;
        launch(a, now_ + 0.012 * a.order, 0.55f, 0.8f);
    }

    double t = now_ + 1.15;
    std::size_t next = 0;
    const std::vector<int> packets = s.hasUpcard ? std::vector<int>{3, 2} : std::vector<int>{3, 2, 3};
    for (const int n : packets) {
        for (int i = 1; i <= 4; ++i) {
            dealTo((dealer_ + i) % 4, n, t, s.hand, next);
        }
    }
    if (s.hasUpcard) {
        for (auto it = actors_.rbegin(); it != actors_.rend(); ++it) {
            if (it->zone == Zone::Deck) {
                it->zone = Zone::Upcard;
                it->card = s.upcard;
                it->known = true;
                launch(*it, t + 0.1, 0.6f, 1.1f);
                break;
            }
        }
        t += 0.6;
    }
    busyUntil_ = t + 0.35;
}

void TableView::completeDeal(const ClientState& s) {
    double t = now_ + 0.45;
    // The taker pockets the turned-up card first.
    for (Actor& a : actors_) {
        if (a.zone == Zone::Upcard) {
            a.zone = Zone::Hand;
            a.owner = s.contractTaker;
            a.order = 100000;
            a.known = s.contractTaker == you_;
            launch(a, t, 0.5f, 0.8f);
            t += 0.45;
        }
    }
    std::vector<Card> fresh;
    for (const Card& c : s.hand) {
        const bool have = std::any_of(actors_.begin(), actors_.end(), [&](const Actor& a) {
            return a.zone == Zone::Hand && a.owner == you_ && a.known && a.card == c;
        });
        if (!have) {
            fresh.push_back(c);
        }
    }
    std::size_t next = 0;
    for (int i = 1; i <= 4; ++i) {
        const int seat = (dealer_ + i) % 4;
        const auto have = std::count_if(actors_.begin(), actors_.end(), [&](const Actor& a) {
            return a.zone == Zone::Hand && a.owner == seat;
        });
        dealTo(seat, static_cast<int>(s.handCounts[static_cast<std::size_t>(seat)]) - static_cast<int>(have),
               t, fresh, next);
    }
    trickCount_ = 0;
    const Suit trump = s.trump;
    later_.emplace_back(t + 0.2, [this, trump] {
        trump_ = trump;
        bubbles_ = {};
    });
    busyUntil_ = t + 0.65;
}

void TableView::playCard(int seat, const Card& card, float delay) {
    Actor* chosen = nullptr;
    std::vector<Actor*> hidden;
    for (Actor& a : actors_) {
        if (a.zone != Zone::Hand || a.owner != seat) {
            continue;
        }
        if (a.known && a.card == card) {
            chosen = &a;
            break;
        }
        hidden.push_back(&a);
    }
    if (chosen == nullptr) {
        if (hidden.empty()) {
            return;
        }
        chosen = hidden[rng_() % hidden.size()];
    }
    const auto inTrick = std::count_if(actors_.begin(), actors_.end(),
                                       [](const Actor& a) { return a.zone == Zone::Trick; });
    chosen->card = card;
    chosen->known = true;
    chosen->zone = Zone::Trick;
    chosen->order = static_cast<int>(inTrick);
    launch(*chosen, now_ + delay, 0.46f, seat == you_ ? 0.25f : 0.55f);
}

void TableView::collectTrick(int winner) {
    const auto team = static_cast<std::size_t>(winner % 2);
    int k = 0;
    for (Actor& a : actors_) {
        if (a.zone == Zone::Trick) {
            a.zone = Zone::Pile;
            a.owner = static_cast<int>(team);
            a.order = pileCount_[team]++;
            a.jitter = static_cast<float>(trickCount_ % 2 == 0 ? 1 : -1) * 0.3f + a.jitter * 0.25f;
            launch(a, now_ + 0.035 * k++, 0.5f, 0.5f);
        }
    }
    ++trickCount_;
}

void TableView::say(int seat, std::string text, Suit suit, bool pass) {
    bubbles_[static_cast<std::size_t>(seat % 4)] = {std::move(text), suit, pass, now_};
}

// ---------------------------------------------------------------- layout

std::vector<const TableView::Actor*> TableView::sortedHand() const {
    std::vector<const Actor*> hand;
    for (const Actor& a : actors_) {
        if (a.zone == Zone::Hand && a.owner == you_) {
            hand.push_back(&a);
        }
    }
    std::sort(hand.begin(), hand.end(), [this](const Actor* a, const Actor* b) {
        return sortKey(a->card, trump_) < sortKey(b->card, trump_);
    });
    return hand;
}

void TableView::indexHands() {
    slot_.assign(actors_.size(), 0);
    handSize_ = {};
    const auto mine = sortedHand();
    for (std::size_t i = 0; i < mine.size(); ++i) {
        slot_[static_cast<std::size_t>(mine[i] - actors_.data())] = static_cast<int>(i);
    }
    handSize_[static_cast<std::size_t>(you_)] = static_cast<int>(mine.size());
    for (int seat = 0; seat < 4; ++seat) {
        if (seat == you_) {
            continue;
        }
        std::vector<std::size_t> ids;
        for (std::size_t i = 0; i < actors_.size(); ++i) {
            if (actors_[i].zone == Zone::Hand && actors_[i].owner == seat) {
                ids.push_back(i);
            }
        }
        std::stable_sort(ids.begin(), ids.end(), [this](std::size_t a, std::size_t b) {
            return actors_[a].order < actors_[b].order;
        });
        for (std::size_t i = 0; i < ids.size(); ++i) {
            slot_[ids[i]] = static_cast<int>(i);
        }
        handSize_[static_cast<std::size_t>(seat)] = static_cast<int>(ids.size());
    }
}

/// The local hand is laid out in camera space so it always sits at the bottom of
/// the window, whatever its shape, yet remains part of the 3D scene.
TableView::Pose TableView::handPose(int index, int count, float lift) const {
    const Vector3 f = Vector3Normalize(Vector3Subtract(look_, eye_));
    const Vector3 r = Vector3Normalize(Vector3CrossProduct(f, {0, 1, 0}));
    const Vector3 u = Vector3CrossProduct(r, f);
    const float halfH = std::tan(fov_ * 0.5f * DEG2RAD) * kHandDistance;
    const float t = static_cast<float>(index) - static_cast<float>(count - 1) * 0.5f;

    const float x = t * kHandSpacing;
    const float y = -halfH + 0.80f - 0.030f * t * t + lift * 0.34f;
    const float d = kHandDistance - 0.022f * static_cast<float>(index) - 0.42f * std::max(0.0f, lift - 0.4f);
    Pose p;
    p.pos = Vector3Add(eye_, Vector3Add(Vector3Scale(f, d), Vector3Add(Vector3Scale(r, x), Vector3Scale(u, y))));
    p.rot = QuaternionMultiply(facing(Vector3Negate(f), u),
                               QuaternionMultiply(yaw(-t * 0.052f), pitch(-0.10f - lift * 0.08f)));
    return p;
}

TableView::Pose TableView::rivalPose(int r, int index, int count) const {
    const Vector3 back = r == 1   ? Vector3{0.66f, 0.30f, 0.70f}
                         : r == 3 ? Vector3{-0.66f, 0.30f, 0.70f}
                                  : Vector3{0.0f, 0.36f, 1.0f};
    const Vector3 n = Vector3Negate(Vector3Normalize(back));
    const Vector3 up0{0, 1, 0};
    const Vector3 up = Vector3Normalize(Vector3Subtract(up0, Vector3Scale(n, Vector3DotProduct(up0, n))));
    const Vector3 side = Vector3CrossProduct(up, n);
    const float t = static_cast<float>(index) - static_cast<float>(count - 1) * 0.5f;
    Vector3 c = Vector3Scale(seatDir(r), 4.95f);
    c.y = 0.98f + 0.015f * std::sin(static_cast<float>(now_) * 1.3f + static_cast<float>(r) * 2.0f);
    Pose p;
    p.scale = 0.72f;
    p.pos = Vector3Add(c, Vector3Add(Vector3Scale(side, t * 0.235f), Vector3Scale(up, -0.016f * t * t)));
    p.pos = Vector3Add(p.pos, Vector3Scale(n, 0.014f * static_cast<float>(index)));
    p.rot = QuaternionMultiply(facing(n, up), yaw(-t * 0.085f));
    return p;
}

TableView::Pose TableView::restPose(const Actor& a) const {
    const auto id = static_cast<std::size_t>(&a - actors_.data());
    Pose p;
    switch (a.zone) {
        case Zone::Deck: {
            const int r = rel(dealer_);
            p.pos = on(r, 2.75f, r == 0 ? 2.5f : 2.0f);
            p.pos.y = kTableY + kStack * static_cast<float>(a.order);
            p.rot = QuaternionMultiply(yaw(0.35f + static_cast<float>(r) * PI / 2 + a.jitter * 0.03f), faceDown());
            break;
        }
        case Zone::Hand: {
            const int count = handSize_[static_cast<std::size_t>(a.owner)];
            p = a.owner == you_ ? handPose(slot_[id], count, a.lift)
                                : rivalPose(rel(a.owner), slot_[id], count);
            break;
        }
        case Zone::Upcard:
            p.pos = {0, kTableY + 0.01f, -0.55f};
            p.rot = yaw(0.04f);
            p.scale = 1.45f;
            break;
        case Zone::Trick: {
            const int r = rel(a.owner);
            const Vector3 d = seatDir(r);
            p.pos = {d.x * 1.30f, kTableY + 0.004f + kStack * 1.4f * static_cast<float>(a.order), d.z * 1.02f - 0.12f};
            p.rot = yaw(-d.x * -0.16f + a.jitter * 0.09f);
            p.scale = 1.32f;
            break;
        }
        case Zone::Pile: {
            const bool ours = a.owner == you_ % 2;
            p.pos = ours ? Vector3{3.05f, 0, 1.75f} : Vector3{-3.05f, 0, -1.75f};
            p.pos.y = kTableY + kStack * static_cast<float>(a.order);
            p.rot = QuaternionMultiply(yaw((ours ? 0.5f : 0.5f) + a.jitter), faceDown());
            p.scale = 0.86f;
            break;
        }
        case Zone::Show: {
            const float t = static_cast<float>(a.order) - 2.0f;
            const float ang = -t * 0.23f;
            p.pos = {0.2f - std::sin(ang) * 2.6f, kTableY + 0.018f * static_cast<float>(a.order),
                     2.9f - std::cos(ang) * 2.6f};
            p.rot = yaw(ang);
            p.scale = 1.25f;
            break;
        }
    }
    return p;
}

std::optional<Card> TableView::pick(Vector2 mouse) const {
    const Ray ray = GetMouseRay(mouse, scene_.camera);
    const auto hand = sortedHand();
    // Front-most first: cards on the right overlap those on their left.
    for (auto it = hand.rbegin(); it != hand.rend(); ++it) {
        const Actor& a = **it;
        const auto id = static_cast<std::size_t>(&a - actors_.data());
        const Pose p = handPose(slot_[id], static_cast<int>(hand.size()), 0.0f);
        const Vector3 n = Vector3RotateByQuaternion({0, 1, 0}, p.rot);
        const float denom = Vector3DotProduct(ray.direction, n);
        if (std::fabs(denom) < 1e-4f) {
            continue;
        }
        const float t = Vector3DotProduct(Vector3Subtract(p.pos, ray.position), n) / denom;
        const Vector3 hit = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
        const Vector3 q = Vector3RotateByQuaternion(Vector3Subtract(hit, p.pos), QuaternionInvert(p.rot));
        // A raised card keeps its original hit box plus the strip it moved into,
        // otherwise it would flicker when the pointer sits on its lower edge.
        const float top = -gfx::kCardH / 2 - (a.lift > 0.2f ? 0.34f * a.lift : 0.0f);
        if (std::fabs(q.x) <= gfx::kCardW / 2 && q.z >= top && q.z <= gfx::kCardH / 2 + 0.3f) {
            return a.card;
        }
    }
    return std::nullopt;
}

Vector2 TableView::anchor(int r) const {
    Vector3 p = Vector3Scale(seatDir(r), 4.95f);
    p.y = 1.62f;
    return GetWorldToScreen(p, scene_.camera);
}

// ---------------------------------------------------------------- per-frame update

void TableView::updateCamera(float dt, Shot shot) {
    const auto t = static_cast<float>(now_);
    const float aspect = static_cast<float>(GetScreenWidth()) / static_cast<float>(std::max(1, GetScreenHeight()));
    Vector3 eye{};
    Vector3 look{};
    float fov = 44.0f;
    switch (shot) {
        case Shot::Menu: {
            const float a = -0.42f + 0.16f * std::sin(t * 0.13f);
            eye = {std::sin(a) * 10.4f, 4.5f + 0.25f * std::sin(t * 0.17f), std::cos(a) * 10.4f};
            look = {-2.0f, 0.75f, 0.0f};
            fov = 42.0f;
            break;
        }
        case Shot::Lobby: {
            const float a = 0.30f + 0.10f * std::sin(t * 0.12f);
            eye = {std::sin(a) * 11.0f, 5.6f, std::cos(a) * 11.0f};
            look = {0.0f, 1.1f, 0.0f};
            break;
        }
        case Shot::Table:
            eye = {0.0f, 7.75f, 9.35f};
            look = {0.0f, 0.0f, 0.10f};
            break;
    }
    if (aspect < 1.65f) { // keep the side players visible in squarer windows
        const float half = std::tan(fov * 0.5f * DEG2RAD) * 1.65f / std::max(0.9f, aspect);
        fov = 2.0f * std::atan(half) * RAD2DEG;
    }
    const Vector2 m = GetMousePosition();
    const float mx = Clamp(m.x / static_cast<float>(std::max(1, GetScreenWidth())) * 2 - 1, -1, 1) * parallax;
    const float my = Clamp(m.y / static_cast<float>(std::max(1, GetScreenHeight())) * 2 - 1, -1, 1) * parallax;
    eye.x += mx * 0.28f;
    eye.y -= my * 0.16f;

    const float k = 1.0f - std::exp(-(shot == Shot::Table ? 2.6f : 1.8f) * dt);
    const bool first = now_ < 0.1;
    eye_ = first ? eye : Vector3Lerp(eye_, eye, k);
    look_ = first ? look : Vector3Lerp(look_, look, k);
    fov_ = first ? fov : Lerp(fov_, fov, k);

    scene_.camera = {eye_, look_, {0, 1, 0}, fov_, CAMERA_PERSPECTIVE};
}

void TableView::updateAmbience(float dt, const ClientState& state) {
    for (Mote& m : motes_) {
        const float t = static_cast<float>(now_) * 0.4f + m.phase * 3.0f;
        m.pos.x += (m.vel.x + 0.05f * std::sin(t)) * dt;
        m.pos.y += (m.vel.y + 0.04f * std::sin(t * 0.7f + 1.0f)) * dt;
        m.pos.z += (m.vel.z + 0.05f * std::cos(t * 0.9f)) * dt;
        for (float* v : {&m.pos.x, &m.pos.z}) {
            if (*v > 5.5f) { *v -= 11.0f; }
            if (*v < -5.5f) { *v += 11.0f; }
        }
        if (m.pos.y > 6.6f) { m.pos.y = 0.6f; }
        if (m.pos.y < 0.5f) { m.pos.y = 6.5f; }
    }

    if (state.matchOver && !celebrated_ && settled()) {
        celebrated_ = true;
        if (state.winningTeam == you_ % 2) {
            std::uniform_real_distribution<float> u{-1.0f, 1.0f};
            const std::array<Color, 4> palette{Color{235, 190, 90, 255}, Color{190, 50, 58, 255},
                                               Color{245, 236, 214, 255}, Color{40, 120, 95, 255}};
            for (int i = 0; i < 260; ++i) {
                papers_.push_back({{u(rng_) * 5.0f, 8.0f + u(rng_) * 2.4f, u(rng_) * 4.0f + 0.5f},
                                   {u(rng_) * 0.5f, -1.1f + u(rng_) * 0.4f, u(rng_) * 0.5f},
                                   Vector3Normalize({u(rng_), u(rng_), u(rng_)}),
                                   u(rng_) * PI, 3.0f + u(rng_) * 3.0f,
                                   palette[static_cast<std::size_t>(i) % palette.size()]});
            }
        }
    }
    for (Paper& p : papers_) {
        const float floor = 0.03f + 0.02f * std::fabs(p.spinAxis.x);
        if (p.pos.y > floor) {
            p.angle += p.spin * dt;
            p.pos = Vector3Add(p.pos, Vector3Scale(p.vel, dt));
            p.pos.x += std::sin(p.angle) * 0.4f * dt;
        } else {
            p.spinAxis = {0, 1, 0}; // lies flat once it has landed
        }
    }
}

void TableView::update(float dt, ClientState& state, Shot shot) {
    dt = std::min(dt, 0.05f);
    now_ += dt;
    updateCamera(dt, shot);

    while (!later_.empty() && later_.front().first <= now_) {
        const auto action = std::move(later_.front().second);
        later_.pop_front();
        action();
    }
    while (!queue_.empty() && now_ >= busyUntil_) {
        if (round_) {
            round_.reset();
        }
        const net::Packet packet = std::move(queue_.front());
        queue_.pop_front();
        process(packet, state);
    }

    indexHands();
    for (Actor& a : actors_) {
        const bool mine = a.zone == Zone::Hand && a.owner == you_;
        const bool legal = mine && playable_ &&
                           std::find(playable_->begin(), playable_->end(), a.card) != playable_->end();
        const bool hover = mine && hovered_ && *hovered_ == a.card;
        const bool raise = hover && (legal || !playable_); // a forbidden card stays put
        a.lift = approach(a.lift, raise ? 1.0f : (legal ? 0.28f : 0.0f), 14.0f, dt);
        a.glow = approach(a.glow, legal ? (hover ? 1.0f : 0.55f) : 0.0f, 10.0f, dt);
        a.dim = approach(a.dim, mine && playable_ && !legal ? 1.0f : 0.0f, 9.0f, dt);
        a.flash = approach(a.flash, a.flashAt > 0 && now_ > a.flashAt && a.zone == Zone::Trick ? 1.0f : 0.0f,
                           8.0f, dt);

        const Pose goal = restPose(a);
        if (a.start >= 0.0) {
            const auto t = static_cast<float>((now_ - a.start) / a.duration);
            if (t < 0.0f) {
                continue; // still waiting its turn
            }
            if (t < 1.0f) {
                const float e = easeInOut(t);
                a.cur.pos = Vector3Lerp(a.from.pos, goal.pos, e);
                a.cur.pos.y += a.arc * 4.0f * t * (1.0f - t);
                a.cur.rot = QuaternionSlerp(a.from.rot, goal.rot, easeOut(t));
                a.cur.scale = Lerp(a.from.scale, goal.scale, e);
                continue;
            }
            a.start = -1.0;
            a.cur = goal;
        }
        const float k = 1.0f - std::exp(-16.0f * dt);
        a.cur.pos = Vector3Lerp(a.cur.pos, goal.pos, k);
        a.cur.rot = QuaternionSlerp(a.cur.rot, goal.rot, k);
        a.cur.scale = Lerp(a.cur.scale, goal.scale, k);
    }

    updateAmbience(dt, state);
    buildScene(state);
}

void TableView::buildScene(const ClientState& state) {
    scene_.cards.clear();
    scene_.props.clear();
    scene_.sprites.clear();
    scene_.confetti.clear();

    const int mine = handSize_[static_cast<std::size_t>(you_)];
    for (std::size_t i = 0; i < actors_.size(); ++i) {
        const Actor& a = actors_[i];
        gfx::CardDraw d;
        d.face = a.known ? faceIndex(a.card) : -1;
        d.transform = MatrixMultiply(MatrixMultiply(MatrixScale(a.cur.scale, a.cur.scale, a.cur.scale),
                                                    QuaternionToMatrix(a.cur.rot)),
                                     MatrixTranslate(a.cur.pos.x, a.cur.pos.y, a.cur.pos.z));
        d.glow = a.glow;
        d.dim = a.dim;
        d.flash = a.flash;
        const bool flying = a.start >= 0.0 && now_ >= a.start;
        if (flying) {
            const auto t = static_cast<float>((now_ - a.start) / a.duration);
            d.bend = 0.42f * std::sin(PI * Clamp(t, 0, 1));
        }
        if (a.zone == Zone::Hand && a.start < 0.0) {
            d.bend = a.owner == you_ ? 0.10f : 0.16f;
            d.held = a.owner == you_;
            if (d.held && slot_[i] + 1 < mine) {
                d.cover = kHandSpacing + 0.5f * std::max(0.0f, a.lift - 0.4f); // rises out of the shadow
            }
        }
        scene_.cards.push_back(d);
    }

    if (medal_ != Suit::None) {
        const auto age = static_cast<float>(now_ - medalSince_);
        const float t = Clamp(age / 0.9f, 0.0f, 1.0f);
        const float hop = 1.6f * 4.0f * t * (1.0f - t) * (1.0f - 0.3f * t);
        const float s = 0.98f * easeOut(Clamp(age / 0.25f, 0.0f, 1.0f));
        const Matrix m = MatrixMultiply(
            MatrixMultiply(MatrixScale(s, s, s), MatrixRotateX((1.0f - easeOut(t)) * 4.0f * PI)),
            MatrixTranslate(-3.1f, 0.004f + hop, 1.55f));
        scene_.props.push_back({static_cast<gfx::Prop>(static_cast<int>(medal_)), m});
    }

    // On our own side the button would hide behind the hand: move it inwards.
    Vector3 goal = rel(dealer_) == 0 ? Vector3{-1.75f, 0, 2.35f} : on(rel(dealer_), 3.85f, -1.75f);
    if (state.phase == static_cast<std::uint8_t>(GamePhase::Lobby)) {
        goal = {2.4f, 0, 0.6f};
    }
    dealerPos_ = Vector3Lerp(dealerPos_, goal, 0.07f);
    const float slide = Vector3Distance(dealerPos_, goal);
    scene_.props.push_back({gfx::Prop::Dealer,
                            MatrixMultiply(MatrixRotateY(slide * 1.5f),
                                           MatrixTranslate(dealerPos_.x, 0.004f, dealerPos_.z))});

    for (const float deg : {-43.0f, 47.0f, 128.0f}) {
        const float a = deg * DEG2RAD;
        scene_.props.push_back({gfx::Prop::Drink,
                                MatrixTranslate(std::sin(a) * gfx::kRimRadius, gfx::kRimY,
                                                -std::cos(a) * gfx::kRimRadius)});
    }

    for (const Mote& m : motes_) {
        const float tw = 0.5f + 0.5f * std::sin(static_cast<float>(now_) * 0.8f + m.phase * 5.0f);
        scene_.sprites.push_back({m.pos, 0.045f, {1.0f, 0.85f, 0.6f, 0.16f + 0.26f * tw}});
    }
    for (const Paper& p : papers_) {
        const bool flat = p.spinAxis.y == 1.0f && p.spinAxis.x == 0.0f;
        const Quaternion q = QuaternionFromAxisAngle(p.spinAxis, p.angle);
        const Vector3 ax = flat ? Vector3{0.07f, 0, 0} : Vector3RotateByQuaternion({0.07f, 0, 0}, q);
        const Vector3 bx = flat ? Vector3{0, 0, 0.045f} : Vector3RotateByQuaternion({0, 0, 0.045f}, q);
        const float light = 0.55f + 0.45f * std::fabs(std::sin(p.angle));
        scene_.confetti.push_back({p.pos, ax, bx,
                                   {static_cast<unsigned char>(static_cast<float>(p.color.r) * light),
                                    static_cast<unsigned char>(static_cast<float>(p.color.g) * light),
                                    static_cast<unsigned char>(static_cast<float>(p.color.b) * light), 255}});
    }
}

} // namespace cardgame::client
