// Playing catch (docs/decisions/0026-playing-catch.md): catching and throwing again alone, then two whole games joined
// to a real server over loopback, on a quick link and on a slow one.

#include <chrono>
#include <cmath>
#include <memory>
#include <numbers>
#include <thread>

#include "ecs/components/physics.h"
#include "ecs/components/player.h"
#include "game/thrown.h"
#include "game/thrown_link.h"
#include "net/client.h"
#include "net/server.h"
#include "sim.h"
#include "world/train_shape.h"
#include "world/wrap.h"

namespace {

constexpr uint16_t k_first_port = 47300;     // or one of the next few, if another check is running
constexpr float    k_pi   = std::numbers::pi_v<float>;

double now()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// One player's whole game, as main.cpp runs it: their body, the thrown things, the link to the others.
struct Game
{
    Sim                            sim;
    double                         R;
    game::ThrownWorld              w;
    game::TrainSystem              trains;
    std::unique_ptr<net::Client>   client = std::make_unique<net::Client>();
    game::ThrownLink               link;
    std::vector<game::OtherPlayer> others;
    float                          yaw = 0, pitch = 0, forward = 0;

    Game(const physics::CollisionWorld& cw, const world::Manifest& m, const world::TrainShape& shape) : sim(cw, m), R(m.radius)
    {
        trains.create(m, shape);
        w.collision     = &cw;
        w.frame         = &sim.frame;
        w.map_h         = m.map_h;
        w.column_gap    = m.column_gap;
        w.column_radius = m.column_radius;
        w.trains        = &trains;
        w.others        = &others;
    }

    void frame(double dt, bool alone = false)
    {
        const double t = now();
        trains.advance(dt, alone ? std::nullopt : client->server_time(t));
        game::PlayerInput in;
        in.yaw     = yaw;
        in.forward = forward;
        game::update_player(sim.reg, sim.player, in, sim.world, sim.frame, sim.map_h, dt, &trains);
        others.clear();
        if (!alone) {
            const game::PlayerView v = sim.view();
            net::PlayerState s;
            s.x = v.x, s.y = v.y, s.alt = v.alt, s.yaw = yaw, s.pitch = pitch;
            for (int k = 0; k < 3; ++k) s.vel[k] = v.v[k];
            if (const game::Ride ride = game::player_ride(sim.reg, sim.player); ride.train >= 0) {
                s.train = static_cast<int16_t>(ride.train);
                s.x = ride.s, s.y = ride.t, s.alt = ride.z;
            }
            client->update(t, &s);
            for (int c = 0; c < net::k_max_players; ++c) {
                const auto st = client->remote(static_cast<net::PlayerColor>(c), t);
                if (!st) continue;
                game::OtherPlayer o;
                o.color = static_cast<int8_t>(c);
                o.yaw   = st->yaw;
                if (st->train >= 0) o.feet.pax = {st->train, st->x, st->y, st->alt};
                else o.feet.pos = {R - st->alt, world::wrap_x(st->x) / R, st->y};
                others.push_back(o);
            }
        }
        w.clock = trains.clock;
        w.yaw   = yaw;
        w.pitch = pitch;
        game::update_thrown(sim.reg, sim.player, w, dt);
        if (!alone) link.sync(sim.reg, *client, t, w);
    }

    void throw_it(game::ThrownKind kind, float power)
    {
        if (game::held_thrown(sim.reg) != entt::null) game::throw_held(sim.reg, sim.player, R, yaw, pitch, power);
        else game::throw_one(sim.reg, sim.player, R, kind, yaw, pitch, power);
    }

    // The one thing there is; nothing if there is none, or more than one.
    std::optional<game::ThrownView> thing() const
    {
        std::vector<game::ThrownView> all;
        game::thrown_views(sim.reg, R, all);
        return all.size() == 1 ? std::optional(all[0]) : std::nullopt;
    }
    int8_t holder() const { const auto t = thing(); return t ? t->holder : game::k_nobody; }
    int8_t color() const { return client->color() ? static_cast<int8_t>(*client->color()) : game::k_nobody; }
};

double apart(const game::ThrownView& a, const game::ThrownView& b, double R)
{
    return std::hypot(world::wrap_dx(a.x - b.x) * (R - a.alt) / R, a.y - b.y, a.alt - b.alt);
}

} // namespace

void check_catch(const world::Manifest& m, const physics::CollisionWorld& cw)
{
    char buf[512];
    auto shape = world::load_train_shape(std::string(ASSETS_DIR) + "/models/trains");
    check(shape.has_value(), "the trains' shape loads", "assets/models/trains/index.json");
    if (!shape) return;

    // A stretch of street 10 m long along y with nothing in a ball's way.
    double x = 0, y = 0, alt = 0;
    bool   found = false;
    {
        const physics::RotatingFrame frame = physics::RotatingFrame::for_radius(m.radius, m.spin);
        std::vector<physics::Tri> scratch;
        physics::BallWorld around;
        around.world = &cw;
        for (int k = 0; k < 400 && !found; ++k) {
            x = 0.5 * m.map_w + 37.0 * k, y = 0.5 * m.map_h + 53.0 * (k % 20);
            if (!game::find_spawn(cw, x, y, alt)) continue;
            const auto far = cw.raycast_down(x, y + 10, alt + 1.5);
            if (!far || std::fabs(far->alt - alt) > 0.05) continue;
            found = true;
            for (const double side : {-1.0, -0.5, 0.0, 0.5, 1.0})
                for (const double up : {0.7, 1.2, 1.5, 1.7, 1.9, 2.1, 2.4, 3.0}) {
                    physics::BallBody b;
                    b.x = x + side, b.y = y - 2, b.alt = alt + up, b.v[1] = 100;
                    for (int i = 0; i < 17; ++i) physics::step_ball(b, {}, frame, around, physics::MapBounds::of_habitat(m.map_h), 1.0 / 120.0, scratch);
                    found = found && b.v[1] > 50 && std::fabs(b.v[0]) < 1;      // nor turned aside
                }
        }
    }
    check(found, "a clear stretch of street", "");
    if (!found) return;

    // -- Alone -----------------------------------------------------------------------------------------
    {
        Game g(cw, m, *shape);
        g.sim.place(x, y, alt);
        const auto run = [&](double secs) { for (double t = 0; t < secs; t += 1.0 / 60.0) g.frame(1.0 / 60.0, true); };
        run(1.0);
        // Up, and into the hand again.
        g.pitch = 0.5f * k_pi;
        g.throw_it(game::ThrownKind::stone, 0.3f);      // a ball's backspin would carry it off to one side
        run(0.4);
        const bool   flew = g.holder() == game::k_nobody;
        g.pitch = 0;
        run(1.6);
        const bool   back = g.holder() == game::k_me;
        const auto   in_hand = g.thing();
        const game::PlayerView me = g.sim.view();
        const double reach = in_hand ? std::hypot(world::wrap_dx(in_hand->x - me.x), in_hand->y - me.y, in_hand->alt - me.alt - 1.6) : 99;
        // Thrown again it is the same one, not another.
        g.pitch = 0.2f;
        g.throw_it(game::ThrownKind::paper, 0.7f);
        run(0.3);
        const auto again = g.thing();
        std::snprintf(buf, sizeof buf, "tossed up %s, caught %s, held %.2f m from the eyes; thrown again, a %s %.1f m off",
                      flew ? "yes" : "no", back ? "yes" : "no", reach, again ? game::thrown_spec(again->kind).name : "?", again ? again->y - me.y : 0.0);
        check(flew && back && reach < 0.8 && again && again->kind == game::ThrownKind::stone && again->y - me.y > 3, "catches what they toss up", buf);
        game::clear_thrown(g.sim.reg);

        // Hard, from every side, in the face, the chest and at the feet: caught when faced, and only then.
        int caught = 0, faced = 0, behind = 0, n_behind = 0;
        for (int k = 0; k < 24; ++k)
            for (const double up : {0.25, 0.9, 1.6}) {
                const double a = k * std::numbers::pi / 12;
                g.yaw = 0.7f;
                const float  v[3] = {static_cast<float>(-40 * std::sin(a)), static_cast<float>(-40 * std::cos(a)), 0};
                game::spawn_thrown(g.sim.reg, g.R, game::ThrownKind::ball, me.x + 1.5 * std::sin(a), me.y + 1.5 * std::cos(a), me.alt + up, v);
                run(0.1);
                const double off = std::fabs(std::remainder(a - 0.7, 2 * std::numbers::pi));
                if (off < 1.2) ++faced, caught += g.holder() == game::k_me;
                if (off > 1.4) ++n_behind, behind += g.holder() != game::k_nobody;
                game::clear_thrown(g.sim.reg);
            }
        std::snprintf(buf, sizeof buf, "at 40 m/s: %d of %d caught within 69 degrees of the look, %d of %d beyond 80", caught, faced, behind, n_behind);
        check(caught == faced && behind == 0, "facing it is what catches it", buf);

        // One lying in the way is picked up; with a hand full, the next is only kicked.
        const float still[3] = {0, 0, 0};
        g.yaw = 0;
        for (int k = 0; k < 2; ++k)
            game::spawn_thrown(g.sim.reg, g.R, game::ThrownKind::ball, me.x, me.y + 1.5 + k, me.alt + 0.1, still);
        run(1.0);
        g.forward = 1;
        run(0.8);
        g.forward = 0;
        std::vector<game::ThrownView> all;
        game::thrown_views(g.sim.reg, g.R, all);
        int held = 0;
        double kicked = 0;
        for (const auto& v : all) held += v.holder == game::k_me, kicked = v.holder == game::k_me ? kicked : v.y - g.sim.view().y;
        std::snprintf(buf, sizeof buf, "%d in hand of 2, the other %.1f m ahead", held, kicked);
        check(held == 1 && all.size() == 2 && kicked > 0.3, "picks one up, kicks the other", buf);
    }

    // -- Two games ----------------------------------------------------------------------------------------
    for (const double lag : {0.0, 0.08}) {
        const char* link = lag > 0 ? "slow link" : "quick link";
        const auto  name = [&](const char* what) { static char s[80]; std::snprintf(s, sizeof s, "%s, %s", what, link); return s; };
        net::Server       server;
        const net::Invite invite = net::make_invite();
        uint16_t          port = k_first_port;
        while (port < k_first_port + 8 && !server.start(port, invite, nullptr)) ++port;
        if (port == k_first_port + 8) {
            check(false, "the server listens", "UDP 47300 to 47307 on loopback");
            return;
        }
        Game a(cw, m, *shape), b(cw, m, *shape);
        std::unique_ptr<Game> late;
        a.sim.place(x, y, alt);
        b.sim.place(x, y + 10, alt);
        b.yaw = k_pi;
        a.client->connect("127.0.0.1", port, invite);
        b.client->connect("127.0.0.1", port, invite);
        // In real time, as the network is. The server looks only every `lag`: up to that much each way.
        double served = 0, last = now(), worst = 0, gap_worst = 0;
        game::ThrownView was{};
        bool   flying = false;
        const auto run = [&](double secs, const std::function<bool()>& until = {}) {
            const double end = now() + secs;
            double       next = now();
            while (now() < end) {
                if (now() - served >= lag) server.service(0), served = now();
                if (now() < next) {
                    std::this_thread::sleep_for(std::chrono::microseconds(500));
                    continue;
                }
                next += 1.0 / 60.0;
                const double t = now(), dt = t - last;
                last = t;
                for (Game* g : {&a, &b, late.get()})
                    if (g) g->frame(dt);
                const auto p = a.thing(), q = b.thing();
                if (p && q && p->holder == game::k_nobody && q->holder == game::k_nobody) worst = std::max(worst, apart(*p, *q, a.R));
                // What A sees of it goes no faster than a throw and a hand's reach: it never jumps.
                if (p && flying) gap_worst = std::max(gap_worst, apart(*p, was, a.R) / dt);
                flying = p.has_value();
                if (p) was = *p;
                if (until && until()) return true;
            }
            return false;
        };
        run(1.5);
        const bool in = a.client->in_session() && b.client->in_session() && a.others.size() == 1 && b.others.size() == 1;
        check(in, name("both join"), "");
        if (!in) return;

        // There and back, three times.
        int rounds = 0;
        double longest = 0;
        for (int k = 0; k < 3; ++k) {
            for (Game* from : {&a, &b}) {
                Game* to = from == &a ? &b : &a;
                from->pitch = 0.16f;
                from->throw_it(game::ThrownKind::ball, 0.5f);
                from->pitch = 0;
                run(2.0, [&] { return to->holder() == game::k_me; });
                const double t = now();
                const bool heard = run(1.0, [&] { return from->holder() == to->color(); });
                longest = std::max(longest, now() - t);
                rounds += heard;
                run(0.25);
            }
        }
        std::snprintf(buf, sizeof buf, "%d of 6 throws caught and thrown back; the thrower hears within %.0f ms; %zu thing in the server's book",
                      rounds, 1e3 * longest, server.thrown().size());
        check(rounds == 6 && server.thrown().size() == 1, name("they play catch"), buf);
        std::snprintf(buf, sizeof buf, "at most %.2f m apart in the two games in flight; seen to go at most %.0f m/s", worst, gap_worst);
        check(worst < (lag > 0 ? 2.0 : 0.8) && gap_worst < 90, name("both see the same flight"), buf);

        // B turns away: it bounces off their back, and ends up in the same place for both.
        b.yaw = 0;
        run(0.3);
        a.pitch = 0.16f;
        a.throw_it(game::ThrownKind::ball, 0.5f);
        a.pitch = 0;
        run(6.0, [&] {
            const auto view = a.sim.reg.view<game::Thrown>(), other = b.sim.reg.view<game::Thrown>();
            for (const auto e : view) if (view.get<game::Thrown>(e).still < 0.5) return false;
            for (const auto e : other) if (other.get<game::Thrown>(e).still < 0.5) return false;
            return true;
        });
        run(0.5);
        const auto p = a.thing(), q = b.thing();
        const double differ = p && q ? apart(*p, *q, a.R) : 99;
        const bool nobody = p && q && p->holder == game::k_nobody && q->holder == game::k_nobody;
        std::snprintf(buf, sizeof buf, "nobody has it; it lies %.1f m before B, %.3f m apart in the two games", p ? y + 10 - p->y : 0.0, differ);
        check(nobody && differ < 0.02, name("a turned back doesn't catch"), buf);

        // Both reach for one at once.
        for (Game* g : {&a, &b}) g->sim.place(x, g == &a ? y : y + 0.8, alt);
        game::clear_thrown(a.sim.reg);
        a.yaw = 0, b.yaw = k_pi;
        run(0.6);
        const bool cleared = !a.thing() && !b.thing() && server.thrown().empty();
        int one = 0, tries = 0;
        for (int k = 0; k < 4; ++k) {
            const float down[3] = {0, 0, 0};
            game::spawn_thrown(a.sim.reg, a.R, game::ThrownKind::beach_ball, x, y + 0.4, alt + 2.6, down);
            run(1.2);
            ++tries;
            const int8_t ha = a.holder(), hb = b.holder();
            one += (ha == game::k_me && hb == a.color()) || (hb == game::k_me && ha == b.color());
            game::clear_thrown(a.sim.reg);
            run(0.4);
        }
        std::snprintf(buf, sizeof buf, "%d of %d times one has it and both agree who; clearing in one game clears both: %s", one, tries, cleared ? "yes" : "no");
        check(one == tries && cleared, name("two reach for one"), buf);

        // Someone who joins later sees what is held; when its holder leaves, it goes.
        const float over[3] = {0, 3, 0};
        a.sim.place(x, y - 4, alt);
        run(0.2);
        game::spawn_thrown(b.sim.reg, b.R, game::ThrownKind::ball, x, y + 0.2, alt + 1.5, over);
        run(0.4);
        const bool has = b.holder() == game::k_me;
        late = std::make_unique<Game>(cw, m, *shape);
        late->sim.place(x + 2, y, alt);
        late->client->connect("127.0.0.1", port, invite);
        run(1.0);
        const bool   told = has && late->holder() == b.color();
        const auto   hand = late->thing(), really = b.thing();
        const double off  = hand && really ? apart(*hand, *really, a.R) : 99;
        b.client->disconnect();
        run(0.6);
        const bool gone = !a.thing() && !late->thing() && b.holder() == game::k_me;
        std::snprintf(buf, sizeof buf, "it is in B's hand, %.2f m from where B has it; B leaves and it is gone: %s", off, gone ? "yes" : "no");
        check(told && off < 0.1 && gone, name("a latecomer sees who has it"), buf);
        late.reset();

        // Tossed up in a train at full speed: in the other game it is in the same train, at the same place.
        int express = 0;
        while (a.trains.state(express, 0).service != game::Service::Express) ++express;
        b.client->connect("127.0.0.1", port, invite);
        run(1.0);
        game::board_train(a.sim.reg, a.sim.player, a.R, a.trains, express);
        game::board_train(b.sim.reg, b.sim.player, b.R, b.trains, express);
        // Aside, so as not to be in the way.
        b.sim.reg.get<ecs::Passenger>(b.sim.player).s += 6.0;
        run(0.6);
        game::clear_thrown(a.sim.reg), game::clear_thrown(b.sim.reg);
        run(0.4);
        a.pitch = 1.5f;
        a.throw_it(game::ThrownKind::ball, 0.1f);
        run(0.35);
        const auto ta = a.thing(), tb = b.thing();
        double     s_off = 99;
        if (ta && tb) {
            const auto pa = a.sim.reg.get<ecs::Passenger>(ta->entity), pb = b.sim.reg.get<ecs::Passenger>(tb->entity);
            if (pa.train == express && pb.train == express) s_off = std::hypot(pa.s - pb.s, pa.t - pb.t, pa.z - pb.z);
        }
        a.pitch = 0;
        run(1.2, [&] { return a.holder() == game::k_me && b.holder() == a.color(); });
        std::snprintf(buf, sizeof buf, "in the air %.3f m apart in the car, then in A's hand in both games: %s", s_off,
                      a.holder() == game::k_me && b.holder() == a.color() ? "yes" : "no");
        check(s_off < 0.6 && a.holder() == game::k_me && b.holder() == a.color(), name("catch in a train"), buf);
        a.client->disconnect();
        b.client->disconnect();
        server.stop();
    }
}
