// Headless multiplayer checks: a server and bot clients in one process, talking
// over loopback. Single-threaded: every loop pumps the server and each client.
//
//   ./build/net_check                          run the checks
//   ./build/net_check --bot host[:port] invite x y [seconds]
//                                              join a real server as a bot that
//                                              stands at (x, y), BOT_WALK=1 round a 3 m
//                                              circle, BOT_HOLD=3 with a beach ball in hand

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <thread>
#include <vector>

#include "net/client.h"
#include "net/protocol.h"
#include "net/server.h"
#include "world/wrap.h"

namespace {

constexpr uint16_t k_port = 47299;

int g_failures = 0;

void check(bool ok, const char* what)
{
    std::printf("%s  %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) ++g_failures;
}

double now()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// Where bot `i` is at time t: a 3 m circle at 1 rad/s (3 m/s), each bot on its own.
net::PlayerState bot_state(int i, double t, double cx = 1000, double cy = 2000)
{
    net::PlayerState s;
    const double a = t + i * 1.7;
    s.x      = world::wrap_x(cx + 10 * i + 3 * std::cos(a));
    s.y      = cy + 3 * std::sin(a);
    s.alt    = 0;
    s.vel[0] = static_cast<float>(-3 * std::sin(a));
    s.vel[1] = static_cast<float>(3 * std::cos(a));
    s.yaw    = static_cast<float>(std::atan2(s.vel[0], s.vel[1]));
    s.flags  = net::k_flag_grounded;
    return s;
}

struct Bot
{
    int                          id;
    std::unique_ptr<net::Client> client = std::make_unique<net::Client>();
};

// Runs everything for `seconds`, bots reporting their circle as they go.
void pump(net::Server& server, std::vector<Bot>& bots, double seconds, double t0,
          const std::function<void(double)>& each = {})
{
    const double end = now() + seconds;
    while (now() < end) {
        server.service(1);
        const double t = now();
        for (Bot& b : bots) {
            const net::PlayerState s = bot_state(b.id, t - t0);
            b.client->update(t, &s);
        }
        if (each) each(t);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

void check_codec()
{
    const net::Invite code = net::make_invite();
    const std::string hex  = net::invite_hex(code);
    check(hex.size() == 32, "invite code is 32 hex digits");
    auto back = net::parse_invite(hex.c_str());
    check(back && net::invite_equal(*back, code), "invite code round-trips");
    std::string dashed = hex.substr(0, 8) + "-" + hex.substr(8, 8) + " " + hex.substr(16);
    for (char& c : dashed) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    back = net::parse_invite(dashed.c_str());
    check(back && net::invite_equal(*back, code), "invite code parses with dashes, spaces, upper case");
    check(!net::parse_invite("abc") && !net::parse_invite((hex + "0").c_str())
              && !net::parse_invite((hex.substr(1) + "g").c_str()),
          "short, long and non-hex invite codes are refused");
    check(net::make_invite() != code, "two invite codes differ");

    std::string host;
    uint16_t    port = 0;
    check(net::parse_endpoint("example.org:1234", host, port) && host == "example.org" && port == 1234
              && net::parse_endpoint("10.0.0.2", host, port) && host == "10.0.0.2" && port == net::k_default_port
              && !net::parse_endpoint("host:0", host, port) && !net::parse_endpoint("host:x", host, port),
          "host[:port] parsing");

    net::PlayerState s = bot_state(2, 0.3);
    s.pitch      = -0.4f;
    s.roll       = 1.1f;
    s.flags      = net::k_flag_floating;
    s.action     = net::Action::Interact;
    s.action_seq = 7;
    const std::vector<uint8_t> bytes = net::encode_state(42, s);
    net::Reader r(bytes.data(), bytes.size());
    const bool type_ok = r.u8() == static_cast<uint8_t>(net::MsgType::State);
    const uint32_t         seq = r.u32();
    const net::PlayerState d   = r.state();
    check(type_ok && seq == 42 && r.done() && d.x == s.x && d.y == s.y && d.yaw == s.yaw && d.pitch == s.pitch && d.roll == s.roll
              && d.vel[1] == s.vel[1] && d.flags == s.flags && d.action == s.action && d.action_seq == 7,
          "state message round-trips (with an action)");
    net::Reader short_r(bytes.data(), bytes.size() - 1);
    short_r.u8();
    short_r.u32();
    short_r.state();
    check(!short_r.ok(), "truncated message is detected");
    net::PlayerState rider = s;
    rider.train = 77;
    rider.x     = -48.25;
    rider.y     = 0.5;
    rider.alt   = 0.45;
    const std::vector<uint8_t> aboard = net::encode_state(43, rider);
    net::Reader                rr(aboard.data(), aboard.size());
    rr.u8();
    rr.u32();
    const net::PlayerState back_aboard = rr.state();
    check(rr.done() && back_aboard.train == 77 && back_aboard.x == rider.x
              && back_aboard.alt == rider.alt && d.train == -1
              && net::state_plausible(back_aboard),
          "a train's passenger round-trips");
    rider.x = 5000;
    check(!net::state_plausible(rider), "a passenger kilometres from their train is implausible");
    rider.x   = 0;
    rider.alt = 3858;      // as it was before a passenger's height was relative too
    check(!net::state_plausible(rider), "a passenger kilometres above their train is implausible");
    net::PlayerState walker = s;
    walker.hub = 0;
    walker.x   = 250.5;
    walker.y   = -120.25;
    walker.alt = 0.02;
    const std::vector<uint8_t> in_drum = net::encode_state(44, walker);
    net::Reader                hr(in_drum.data(), in_drum.size());
    hr.u8();
    hr.u32();
    const net::PlayerState back_in = hr.state();
    check(hr.done() && back_in.hub == 0 && back_in.train == -1 && back_in.x == walker.x && back_in.y == walker.y
              && back_in.alt == walker.alt && d.hub == -1 && net::state_plausible(back_in),
          "a walker in a hub's drum round-trips");
    walker.train = 3;
    check(!net::state_plausible(walker), "in a drum and a train at once is implausible");
    walker.train = -1;
    walker.x     = 12000;
    check(!net::state_plausible(walker), "a place in a drum kilometres round is implausible");
    net::PlayerState flier = s;
    flier.craft = 5;
    flier.x     = 0.4;
    flier.y     = -3.75;
    flier.alt   = 1.2;
    flier.yaw   = 2.5f;
    const std::vector<uint8_t> in_craft = net::encode_state(45, flier);
    net::Reader                cr(in_craft.data(), in_craft.size());
    cr.u8();
    cr.u32();
    const net::PlayerState back_flier = cr.state();
    check(cr.done() && back_flier.craft == 5 && back_flier.hub == -1 && back_flier.train == -1 && back_flier.x == flier.x
              && back_flier.y == flier.y && back_flier.alt == flier.alt && back_flier.yaw == flier.yaw && d.craft == -1
              && net::state_plausible(back_flier),
          "a craft's rider round-trips");
    flier.hub = 0;
    check(!net::state_plausible(flier), "in a craft and a drum at once is implausible");
    flier.hub = -1;
    flier.y   = 400;
    check(!net::state_plausible(flier), "a place in a craft hundreds of metres along is implausible");
    s.x = std::nan("");
    check(!net::state_plausible(s), "NaN state is implausible");

    net::ThrownState t;
    t.id = 0xDEADBEEF, t.rev = 7, t.owner = 2, t.flags = net::ThrownState::k_event, t.kind = 3, t.age = 1.5f, t.time = 1234.5;
    t.x = 40.5, t.y = -100.25, t.alt = 1.75, t.vel[1] = -31.5f, t.spin[2] = 88, t.hub = 0;
    const std::vector<uint8_t> thrown = net::encode_thrown(t);
    net::Reader tr(thrown.data(), thrown.size());
    const bool             kind_ok = tr.u8() == static_cast<uint8_t>(net::MsgType::Thrown);
    const net::ThrownState u = tr.thrown();
    check(kind_ok && tr.done() && u.id == t.id && u.rev == 7 && u.owner == 2 && u.flags == t.flags && u.kind == 3 && u.age == t.age
              && u.time == t.time && u.x == t.x && u.y == t.y && u.alt == t.alt && u.vel[1] == t.vel[1] && u.spin[2] == 88
              && u.turn[3] == 1 && u.hub == 0 && u.train == -1 && u.craft == -1 && net::thrown_plausible(u),
          "a thrown thing round-trips");
    t.vel[0] = std::nanf("");
    check(!net::thrown_plausible(t), "a thrown thing going nowhere sane is implausible");
    t.vel[0] = 0, t.turn[3] = 3;
    check(!net::thrown_plausible(t), "nor may it be turned by no rotation");
}

} // namespace

static int run_bot(int argc, char** argv)
{
    std::string host;
    uint16_t    port;
    if (argc < 6 || !net::parse_endpoint(argv[2], host, port)) return 2;
    const auto code = net::parse_invite(argv[3]);
    if (!code) return 2;
    const double cx = std::atof(argv[4]), cy = std::atof(argv[5]);
    const double secs = argc > 6 ? std::atof(argv[6]) : 60.0;
    // Stand still facing +y unless asked to walk.
    const bool walk = std::getenv("BOT_WALK") != nullptr;
    // Something in hand: BOT_HOLD=3 is a beach ball (game::ThrownKind).
    const char* hold = std::getenv("BOT_HOLD");

    net::Client client;
    if (!client.connect(host, port, *code)) return 1;
    const double t0 = now();
    while (now() - t0 < secs) {
        net::PlayerState s = bot_state(0, now() - t0, cx, cy);
        if (!walk) {
            s = {};
            s.x = cx;
            s.y = cy;
            s.flags = net::k_flag_grounded;
        }
        client.update(now(), &s);
        if (hold && client.in_session()) {
            net::ThrownState t;
            t.id    = 0xB07;
            t.flags = net::ThrownState::k_event | net::ThrownState::k_held;
            t.kind  = static_cast<uint8_t>(std::atoi(hold));
            client.send_thrown(t);
            hold = nullptr;
        }
        if (client.status() == net::Client::Status::Rejected || client.status() == net::Client::Status::Lost) {
            std::printf("bot: %s\n", client.describe().c_str());
            return 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::printf("bot: %s\n", client.describe().c_str());
    return 0;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc > 1 && !std::strcmp(argv[1], "--bot")) return run_bot(argc, argv);

    check_codec();

    net::Server       server;
    const net::Invite invite = net::make_invite();
    std::FILE*        log    = std::getenv("NET_LOG") ? stdout : nullptr;
    if (!server.start(k_port, invite, log)) {
        std::printf("FAIL  server could not listen on %u\n", unsigned(k_port));
        return 1;
    }
    const double t0 = now();
    std::vector<Bot> bots;

    // A wrong code is turned away.
    {
        std::vector<Bot> intruder(1);
        intruder[0].id = 9;
        net::Invite wrong = invite;
        wrong[5] ^= 1;
        intruder[0].client->connect("127.0.0.1", k_port, wrong);
        pump(server, intruder, 0.5, t0);
        check(intruder[0].client->status() == net::Client::Status::Rejected
                  && intruder[0].client->reject_reason() == net::Reject::BadInvite,
              "wrong invite code is refused");
        check(server.player_count() == 0, "refused client takes no seat");
    }

    // Four players fill the server with four different colours.
    for (int i = 0; i < 4; ++i) {
        bots.push_back({i});
        bots.back().client->connect("127.0.0.1", k_port, invite);
    }
    pump(server, bots, 0.5, t0);
    std::set<int> colors;
    bool all_in = true;
    for (Bot& b : bots) {
        all_in = all_in && b.client->in_session();
        if (b.client->color()) colors.insert(static_cast<int>(*b.client->color()));
    }
    check(all_in && server.player_count() == 4, "four players join");
    check(colors.size() == 4, "each player gets a different colour");

    // A fifth is told the server is full.
    {
        std::vector<Bot> fifth(1);
        fifth[0].id = 4;
        fifth[0].client->connect("127.0.0.1", k_port, invite);
        pump(server, fifth, 0.5, t0);
        check(fifth[0].client->status() == net::Client::Status::Rejected
                  && fifth[0].client->reject_reason() == net::Reject::Full,
              "fifth player is told the server is full");
    }

    // Everyone sees everyone else where they were k_interp_delay ago, and the
    // motion between frames is smooth (no step longer than the speed allows).
    double max_err = 0, max_step = 0;
    int    seen_ok = 0, samples = 0;
    std::vector<std::array<double, 2>> last(16, {NAN, NAN});
    const double measure_from = now() + 0.4;   // let the histories fill
    pump(server, bots, 1.5, t0, [&](double t) {
        if (t < measure_from) return;
        for (size_t a = 0; a < bots.size(); ++a) {
            int seen = 0;
            for (size_t b = 0; b < bots.size(); ++b) {
                if (a == b) continue;
                const auto st = bots[a].client->remote(*bots[b].client->color(), t);
                if (!st) continue;
                ++seen;
                const net::PlayerState want = bot_state(bots[b].id, t - t0 - net::k_interp_delay);
                max_err = std::max(max_err, std::hypot(world::wrap_dx(st->x - want.x), st->y - want.y));
                auto& prev = last[a * 4 + b];
                if (!std::isnan(prev[0]))
                    max_step = std::max(max_step, std::hypot(world::wrap_dx(st->x - prev[0]), st->y - prev[1]));
                prev = {st->x, st->y};
            }
            seen_ok += seen == 3;
            ++samples;
        }
    });
    std::printf("      remote error %.3f m, largest per-frame step %.3f m\n", max_err, max_step);
    check(samples > 0 && seen_ok == samples, "every player sees the other three");
    check(max_err < 0.35, "remote positions track the senders (< 0.35 m off)");
    // Frames here are ~3 ms apart at 3 m/s: 1 cm per frame; allow plenty.
    check(max_step < 0.1, "remote motion has no jumps between frames");

    // The clock the trains run on: every client's agrees with the others' and keeps even time.
    {
        double apart = 0, uneven = 0, t_last = 0;
        std::vector<double> was(bots.size(), NAN);
        bool known = true;
        pump(server, bots, 0.8, t0, [&](double t) {
            double lo = 1e300, hi = -1e300;
            for (size_t k = 0; k < bots.size(); ++k) {
                const auto st = bots[k].client->server_time(t);
                known = known && st.has_value();
                if (!st) continue;
                lo = std::min(lo, *st);
                hi = std::max(hi, *st);
                if (!std::isnan(was[k])) uneven = std::max(uneven, std::fabs((*st - was[k]) - (t - t_last)));
                was[k] = *st;
            }
            apart  = std::max(apart, hi - lo);
            t_last = t;
        });
        std::printf("      clients' server clocks at most %.1f ms apart, %.1f ms uneven\n", 1e3 * apart, 1e3 * uneven);
        check(known && apart < 0.03 && uneven < 0.01, "clients agree on the server's time");
    }

    // A passenger's place is relative to the train: passed on as it is, not wrapped or blended
    // with where they stood before they got on.
    {
        Bot& mover = bots[0];
        const net::PlayerColor who = *mover.client->color();
        std::vector<Bot> others;
        for (size_t k = 1; k < bots.size(); ++k) others.push_back(std::move(bots[k]));
        const double from = now();
        bool between = false, rode = false;
        while (now() < from + 1.0) {
            const double t = now();
            net::PlayerState s;
            s.flags = net::k_flag_grounded;
            s.y     = 1.5;
            if (t < from + 0.4) {
                s.x = 9000;
            } else {
                s.x     = -20;
                s.train = 3;
            }
            mover.client->update(t, &s);
            pump(server, others, 0.004, t0);
            if (const auto st = others[0].client->remote(who, now()); st && t > from + 0.15) {
                const bool off = st->train < 0 && std::fabs(st->x - 9000) < 0.01;
                const bool on  = st->train == 3 && std::fabs(st->x + 20) < 0.01;
                between = between || (!on && !off);
                rode    = rode || on;
            }
        }
        for (size_t k = 1; k < bots.size(); ++k) bots[k] = std::move(others[k - 1]);
        check(rode && !between, "a player getting on a train is on it or off it, never in between");
        pump(server, bots, 0.3, t0);
    }

    // A walker in a drum crossing its seam, where x goes from round 301.6 m to round 0: seen on one
    // side or the other, never blended back through the whole drum.
    {
        Bot& mover = bots[0];
        const net::PlayerColor who = *mover.client->color();
        std::vector<Bot> others;
        for (size_t k = 1; k < bots.size(); ++k) others.push_back(std::move(bots[k]));
        constexpr double k_wrap = 2.0 * 3.14159265358979 * 48.0;
        const double from = now();
        bool through = false, before = false, after = false;
        double jump = 0, last = -1;
        others[0].client->drum_wrap = k_wrap;
        while (now() < from + 1.5) {
            const double t = now();
            net::PlayerState s;
            s.flags  = net::k_flag_grounded;
            s.hub    = 0;
            s.x      = std::fmod(300.5 + 2.0 * (t - from), k_wrap);
            s.y      = -120.0;
            s.vel[0] = 2.0f;
            mover.client->update(t, &s);
            pump(server, others, 0.004, t0);
            if (const auto st = others[0].client->remote(who, now()); st && st->hub == 0) {
                through = through || (st->x > 6.0 && st->x < 295.0);
                before  = before || st->x > 295.0;
                after   = after || st->x < 6.0;
                if (last >= 0 && now() > from + 0.4) jump = std::max(jump, std::fabs(std::remainder(st->x - last, k_wrap)));
                last = st->x;
            }
        }
        for (size_t k = 1; k < bots.size(); ++k) bots[k] = std::move(others[k - 1]);
        check(before && after && !through && jump < 0.1, "a walker crossing a drum's seam goes smoothly over it");
        pump(server, bots, 0.3, t0);
    }

    // Thrown things: the server keeps them, the first to touch one has it, and nobody else's stale word counts.
    {
        const auto color = [&](int k) { return static_cast<uint8_t>(*bots[static_cast<size_t>(k)].client->color()); };
        const auto say = [&](int k, uint32_t id, uint32_t rev, uint8_t flags, double x) {
            net::ThrownState t;
            t.id = id, t.rev = rev, t.flags = flags, t.x = x;
            bots[static_cast<size_t>(k)].client->send_thrown(t);
        };
        const auto book = [&](uint32_t id) {
            for (const net::ThrownState& t : server.thrown()) if (t.id == id) return t;
            return net::ThrownState{};
        };
        constexpr uint8_t event = net::ThrownState::k_event, held = net::ThrownState::k_event | net::ThrownState::k_held;
        say(0, 5, 0, event, 10);
        pump(server, bots, 0.1, t0);
        size_t heard = 0;
        for (Bot& b : bots)
            for (const net::ThrownState& t : b.client->take_thrown()) heard += t.id == 5 && t.rev == 1 && t.owner == color(0);
        check(heard == 4 && book(5).rev == 1, "everyone hears of a throw, whoever threw it too");
        say(0, 5, 0, 0, 12);       // its owner's correction, sent before the echo came
        say(1, 5, 1, 0, 99);       // not theirs to correct
        pump(server, bots, 0.1, t0);
        check(book(5).x == 12 && book(5).rev == 1, "only its owner says where it is");
        say(1, 5, 1, held, 0);
        pump(server, bots, 0.05, t0);
        say(2, 5, 1, held, 0);     // too late: they hadn't heard
        say(0, 5, 1, 0, 50);
        pump(server, bots, 0.1, t0);
        check(book(5).owner == color(1) && book(5).rev == 2 && book(5).is(net::ThrownState::k_held), "the first to catch it has it");
        say(1, 5, 1, event, 20);   // caught and thrown again before their catch came back
        pump(server, bots, 0.1, t0);
        check(book(5).rev == 3 && !book(5).is(net::ThrownState::k_held), "they may throw it again at once");
        say(2, 5, 2, net::ThrownState::k_gone, 0);
        pump(server, bots, 0.1, t0);
        const bool kept = book(5).id == 5;
        say(2, 5, 3, net::ThrownState::k_gone, 0);
        pump(server, bots, 0.1, t0);
        check(kept && book(5).id == 0, "it goes when someone who knows of it says so");
        for (uint32_t k = 0; k < net::k_max_thrown + 5; ++k) say(0, 100 + k, 0, k == 0 ? held : event, k);
        pump(server, bots, 0.4, t0);
        check(server.thrown().size() == net::k_max_thrown && book(100).id == 100 && book(101).id == 0 && book(232).id == 232,
              "the oldest makes room, but not out of a hand");
        // Player 1 has one flying and one in hand when they leave, just below.
        say(1, 900, 0, event, 1);
        say(1, 901, 0, held, 1);
        pump(server, bots, 0.2, t0);
        for (Bot& b : bots) b.client->take_thrown();
    }

    // One leaves; the others stop seeing them and the seat frees up.
    const net::PlayerColor gone = *bots[1].client->color();
    bots[1].client->disconnect();
    bots.erase(bots.begin() + 1);
    pump(server, bots, 0.5, t0);
    bool vanished = true;
    for (Bot& b : bots) vanished = vanished && !b.client->remote(gone, now());
    check(server.player_count() == 3 && vanished, "a player who leaves disappears for the others");
    {
        const net::ThrownState* left = nullptr;
        bool in_hand = false;
        for (const net::ThrownState& t : server.thrown()) {
            if (t.id == 900) left = &t;
            in_hand = in_hand || t.id == 901;
        }
        check(left && left->owner != static_cast<uint8_t>(gone) && left->rev == 2 && !in_hand,
              "what they threw passes to another, what they held goes");
    }

    bots.push_back({7});
    bots.back().client->connect("127.0.0.1", k_port, invite);
    pump(server, bots, 0.5, t0);
    check(bots.back().client->in_session() && bots.back().client->color() == gone,
          "a new player takes the free colour");
    check(bots.back().client->take_thrown().size() == server.thrown().size() && !server.thrown().empty(),
          "and hears of everything thrown before");

    // A game that stalls (a load, a window the compositor stops presenting, a
    // debugger) stops calling update(); its network thread keeps the link up past
    // ENet's 8 s worst-case timeout, and the others still see it.
    {
        const net::PlayerColor stalled = *bots[0].client->color();
        std::vector<Bot> others;
        for (size_t i = 1; i < bots.size(); ++i) others.push_back(std::move(bots[i]));
        pump(server, others, 9.0, t0);
        bool still_seen = true;
        for (Bot& b : others) still_seen = still_seen && b.client->remote(stalled, now());
        for (size_t i = 1; i < bots.size(); ++i) bots[i] = std::move(others[i - 1]);
        check(bots[0].client->in_session() && server.player_count() == 4 && still_seen,
              "a client whose game stalls for 9 s keeps its seat");
    }

    // Shutting the server down tells the clients.
    server.stop();
    pump(server, bots, 0.3, t0);
    check(bots[0].client->status() == net::Client::Status::Lost
              && bots[0].client->reject_reason() == net::Reject::ServerQuit,
          "clients hear that the server shut down");

    std::printf(g_failures ? "%d check(s) failed\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
