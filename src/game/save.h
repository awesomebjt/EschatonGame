#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "ecs/components/physics.h"
#include "ecs/components/player.h"
#include "ecs/components/spatial.h"
#include "game/opening.h"
#include "game/talk.h"

namespace game {

class TrainSystem;
class HubSystem;
class CraftSystem;

// A game as it was when it was saved (docs/decisions/0049-saved-games.md). The trains, the craft, the traffic and the day are
// functions of the clock, so the clock brings them all back; what is left is the player, the story and the tablet.
struct SaveGame
{
    static constexpr int k_version = 1;     // goes up when an older game could no longer read a newer file

    std::string name;           // what the player called it
    std::string where;          // for the list of them: where they were
    int64_t     saved_at = 0;   // s since 1970
    std::string cylinder;       // whose world it is, and its seed: it fits no other
    int         seed = 0;
    std::string home;           // the cylinder the story is in, when that is the other one; and the addresses it goes by there
    std::string job, flat, diner;

    double clock = 0;           // the trains'
    Story  story;
    std::string task;           // what the player is to do (main.cpp's task_text)
    // The first flight, with Thad Martin, as far as it has got: `boarding` until he is in his seat.
    bool    opening = false, boarding = false, he_left = false;
    Opening flight;

    // The player, as the ECS has them, and the way they look.
    struct Body
    {
        ecs::CylindricalPosition at;
        ecs::Velocity            v;
        ecs::CharacterState      feet;
        ecs::Passenger           train;
        ecs::InHub               hub;
        ecs::InCraft             craft;
        ecs::Floating            floating;
        ecs::Seated              seated;
        ecs::Wingsuit            suit;
        ecs::Injury              injury;
        ecs::Swimming            swimming;
    } body;
    float  yaw = 0, pitch = 0;
    bool   noclip = false;
    double cam[3] = {0, 0, 0};      // map x, y, alt, in noclip

    // The tablet's map.
    bool   marked = false, north = false;
    double mark[2] = {0, 0};
    double across  = 800;

    std::string               write() const;
    // None if it isn't a save this game can read, and why.
    static std::optional<SaveGame> read(std::string_view text, std::string& error);
};

// The player into a save, and back; false, and nothing changed, if what it says they are aboard or sit on isn't there.
void save_body(const entt::registry& reg, entt::entity e, SaveGame& to);
bool restore_body(entt::registry& reg, entt::entity e, const SaveGame& from, const TrainSystem& trains, const HubSystem& hubs, const CraftSystem& craft);

// The files, one to a save, in a folder of the player's. The names are only inside them: any may be used, and as often as
// one likes.
class Saves
{
public:
    struct Entry { std::string path; SaveGame game; };

    void                      open(std::string dir);        // and reads them; the folder is made by the first save
    void                      refresh();
    const std::vector<Entry>& list() const { return m_list; }      // the newest first

    // `wanted`, or if a save is called that already, "wanted (2)" and so on.
    std::string free_name(const std::string& wanted) const;
    bool        add(const SaveGame& game, std::string& error);
    bool        remove(size_t which);
    const Entry* find(std::string_view name) const;         // the newest of that name

private:
    std::string        m_dir;
    std::vector<Entry> m_list;
};

} // namespace game
