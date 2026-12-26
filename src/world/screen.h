#pragma once

namespace world {

// A face of a board that the game writes on (game::SignSystem), in the frame of the module or prop that
// carries it: its middle, its size, and which way it faces, degrees from local +x toward +y. It stands upright.
struct Screen
{
    float x = 0, y = 0, z = 0;
    float width = 0, height = 0;
    float facing = 0;
};

} // namespace world
