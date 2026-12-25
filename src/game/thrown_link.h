#pragma once

#include <cstdint>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "game/thrown.h"

namespace net { class Client; struct ThrownState; }

namespace game {

// Keeps the thrown things of a session the same in everyone's game (docs/decisions/0026-playing-catch.md). Each game
// flies every one of them; this tells the others what this player's touch did to one, tells them now and then where
// this player's really are, and does what it is told of the rest. Outside a session it does nothing.
class ThrownLink
{
public:
    // After update_thrown, with the same world. `now` is the client's caller's clock.
    void sync(entt::registry& reg, net::Client& client, double now, const ThrownWorld& world);

    size_t count() const { return m_shared.size(); }

private:
    struct Shared
    {
        uint32_t     id = 0;
        uint32_t     rev = 0;           // the last touch heard of
        int          unheard = 0;       // this player's touches that haven't come back yet
        double       told = -1e9;       // the clock when this game last said where it is
        entt::entity entity;
    };

    void take(entt::registry& reg, const net::ThrownState& t, int me, const ThrownWorld& world);
    void leave(entt::registry& reg);

    std::vector<Shared> m_shared;
    bool                m_in = false;
};

} // namespace game
