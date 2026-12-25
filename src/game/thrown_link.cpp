#include "game/thrown_link.h"

#include <algorithm>
#include <cmath>
#include <random>

#include <entt/entt.hpp>

#include "ecs/components/physics.h"
#include "game/craft.h"
#include "game/hubs.h"
#include "game/trains.h"
#include "net/client.h"
#include "world/wrap.h"

namespace game {

namespace {

constexpr double k_told_every = 0.25;    // s between corrections of one that moves
constexpr double k_told_rate  = 64.0;    // and at most so many a second of all of them
constexpr double k_told_least = 0.1;     // s, for one that is being pushed

uint32_t new_id()
{
    // Random, not counted: whoever has a colour next would count from the same start.
    static std::mt19937 rng{std::random_device{}()};
    uint32_t id = 0;
    while (id == 0) id = static_cast<uint32_t>(rng());
    return id;
}

net::ThrownState told(const entt::registry& reg, entt::entity e, const ThrownWorld& w)
{
    const Thrown& thrown = reg.get<Thrown>(e);
    const Place   p      = place_of(reg, e);
    net::ThrownState t;
    t.kind = static_cast<uint8_t>(thrown.kind);
    t.age  = static_cast<float>(thrown.age);
    if (thrown.holder != k_nobody) {
        t.flags = net::ThrownState::k_held;
        t.time  = w.clock;
        return t;
    }
    if (thrown.still >= 0.5) t.flags = net::ThrownState::k_resting;
    // Before its first step a throw's state is of now; after it, of what has been stepped.
    t.time = w.clock - reg.get<ecs::PhysicsLOD>(e).owed;
    if (p.pax.train >= 0)         t.train = static_cast<int16_t>(p.pax.train), t.x = p.pax.s, t.y = p.pax.t, t.alt = p.pax.z;
    else if (p.hub.hub >= 0)      t.hub = static_cast<int8_t>(p.hub.hub), t.x = p.hub.x, t.y = p.hub.y, t.alt = p.hub.alt;
    else if (p.aboard.craft >= 0) t.craft = static_cast<int8_t>(p.aboard.craft), t.x = p.aboard.x, t.y = p.aboard.y, t.alt = p.aboard.z;
    else                          t.x = p.pos.theta * w.frame->radius, t.y = p.pos.z, t.alt = w.frame->radius - p.pos.r;
    const auto& v = reg.get<ecs::Velocity>(e);
    const auto& s = reg.get<ecs::AngularVelocity>(e);
    const auto& q = reg.get<ecs::Orientation>(e);
    t.vel[0] = v.x, t.vel[1] = v.y, t.vel[2] = v.z;
    t.spin[0] = s.x, t.spin[1] = s.y, t.spin[2] = s.z;
    std::copy(q.q, q.q + 4, t.turn);
    return t;
}

} // namespace

void ThrownLink::leave(entt::registry& reg)
{
    // What the others hold goes with them; the rest is this game's own again.
    std::vector<entt::entity> gone;
    for (const entt::entity e : reg.view<Thrown>()) {
        Thrown& thrown = reg.get<Thrown>(e);
        if (thrown.holder != k_nobody && thrown.holder != k_me) gone.push_back(e);
        thrown.by   = k_me;
        thrown.news = ThrownNews::touched;
    }
    reg.destroy(gone.begin(), gone.end());
    m_shared.clear();
}

void ThrownLink::take(entt::registry& reg, const net::ThrownState& t, int me, const ThrownWorld& w)
{
    using net::ThrownState;
    auto it = std::find_if(m_shared.begin(), m_shared.end(), [&](const Shared& s) { return s.id == t.id; });
    if (t.is(ThrownState::k_gone)) {
        if (it == m_shared.end()) return;
        if (reg.valid(it->entity)) reg.destroy(it->entity);
        m_shared.erase(it);
        return;
    }
    if (it != m_shared.end()) {
        if (t.is(ThrownState::k_event) && t.owner == me && it->unheard > 0) {
            // This player's own touch, come back: it counted. The thing has moved on since.
            --it->unheard;
            it->rev = std::max(it->rev, t.rev);
            return;
        }
        // Said before this player's touch, which the server has yet to rule on. If somebody else's came first, their
        // event has a later rev than the one that touch was made on.
        const bool later = static_cast<int32_t>(t.rev - it->rev) > 0;
        if (t.is(ThrownState::k_event) ? !later : t.rev != it->rev || it->unheard > 0) return;
    }
    // A correction of one that has gone from here: this game's word of that is on its way.
    if (it == m_shared.end() && !t.is(ThrownState::k_event)) return;
    // From a world with other trains, or a later game with more kinds.
    if (t.kind >= static_cast<uint8_t>(ThrownKind::count) || t.age > k_thrown_life) return;
    if (t.train >= 0 && (!w.trains || t.train >= static_cast<int>(w.trains->count()))) return;
    if (t.hub >= 0 && (!w.hubs || t.hub >= static_cast<int>(w.hubs->count()))) return;
    if (t.craft >= 0 && (!w.craft || t.craft >= static_cast<int>(w.craft->count()))) return;

    entt::entity e;
    if (it == m_shared.end()) {
        e = make_thrown(reg, static_cast<ThrownKind>(t.kind));
        m_shared.push_back({t.id, 0, 0, -1e9, e});
        it = m_shared.end() - 1;
    } else {
        e = it->entity;
        if (!reg.valid(e)) return;      // gone here since: this game is about to say so
        moves_at_a_stroke(reg, e);
    }
    it->rev     = t.rev;
    it->unheard = 0;

    Thrown& thrown = reg.get<Thrown>(e);
    const int8_t owner = t.owner == me ? k_me : static_cast<int8_t>(t.owner);
    thrown.kind   = static_cast<ThrownKind>(t.kind);
    thrown.age    = t.age;
    thrown.by     = owner;
    thrown.news   = ThrownNews::none;
    thrown.holder = t.is(ThrownState::k_held) ? owner : k_nobody;
    thrown.still  = t.is(ThrownState::k_resting) ? 1.0 : 0.0;
    if (t.is(ThrownState::k_event)) {
        thrown.since   = 0;
        thrown.clear   = true;
        thrown.wait    = 0;
        thrown.waiting = k_nobody;
    }
    if (thrown.holder != k_nobody) return;
    thrown.from = t.time;

    auto& pos    = reg.get<ecs::CylindricalPosition>(e);
    auto& pax    = reg.get<ecs::Passenger>(e);
    auto& hub    = reg.get<ecs::InHub>(e);
    auto& aboard = reg.get<ecs::InCraft>(e);
    pax = {}, hub = {}, aboard = {};
    if (t.train >= 0)      pax = {t.train, t.x, t.y, t.alt};
    else if (t.hub >= 0)   hub = {t.hub, t.x, t.y, t.alt};
    else if (t.craft >= 0) aboard = {t.craft, t.x, t.y, t.alt};
    else                   pos = {w.frame->radius - t.alt, world::wrap_x(t.x) / w.frame->radius, t.y};
    reg.get<ecs::Velocity>(e)        = {t.vel[0], t.vel[1], t.vel[2]};
    reg.get<ecs::AngularVelocity>(e) = {t.spin[0], t.spin[1], t.spin[2]};
    std::copy(t.turn, t.turn + 4, reg.get<ecs::Orientation>(e).q);
}

void ThrownLink::sync(entt::registry& reg, net::Client& client, double now, const ThrownWorld& w)
{
    const auto color  = client.color();
    const auto server = client.server_time(now);
    if (!client.in_session() || !color) {
        if (m_in) leave(reg);
        m_in = false;
        return;
    }
    // Until the clock is the server's (TrainSystem::advance), no time that is told means anything here.
    if (!server || std::fabs(*server - w.clock) > 1.5) return;
    m_in = true;
    const int me = static_cast<int>(*color);

    // This player's touches first: they were made on what this game knew before it hears the rest.
    std::vector<entt::entity> fresh;
    size_t moving = 0;
    for (const entt::entity e : reg.view<Thrown>()) {
        const Thrown& thrown = reg.get<Thrown>(e);
        moving += thrown.by == k_me && thrown.holder == k_nobody && thrown.still < 0.5;
        if (std::none_of(m_shared.begin(), m_shared.end(), [&](const Shared& s) { return s.entity == e; })) fresh.push_back(e);
    }
    for (const entt::entity e : fresh) {
        reg.get<Thrown>(e).news = ThrownNews::touched;
        m_shared.push_back({new_id(), 0, 0, -1e9, e});
    }
    const double every = std::max(k_told_every, static_cast<double>(moving) / k_told_rate);
    for (size_t i = 0; i < m_shared.size();) {
        Shared& s = m_shared[i];
        net::ThrownState t;
        if (!reg.valid(s.entity)) {
            t.id = s.id, t.rev = s.rev, t.flags = net::ThrownState::k_gone;
            client.send_thrown(t);
            m_shared.erase(m_shared.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        Thrown& thrown = reg.get<Thrown>(s.entity);
        const bool   mine  = thrown.by == k_me, touched = mine && thrown.news == ThrownNews::touched;
        const double since = w.clock - s.told;
        const bool   moves = thrown.holder == k_nobody && thrown.still < 0.5 && since >= every;
        if (touched || (mine && (moves || (thrown.news == ThrownNews::moved && since >= k_told_least)))) {
            t     = told(reg, s.entity, w);
            t.id  = s.id;
            t.rev = s.rev;
            if (touched) t.flags |= net::ThrownState::k_event, ++s.unheard;
            client.send_thrown(t);
            s.told      = w.clock;
            thrown.news = ThrownNews::none;
        } else if (!mine) {
            thrown.news = ThrownNews::none;     // its owner says when it lies still
        }
        ++i;
    }

    for (const net::ThrownState& t : client.take_thrown()) take(reg, t, me, w);
}

} // namespace game
