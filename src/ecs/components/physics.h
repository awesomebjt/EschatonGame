#pragma once

namespace ecs {

// Upright capsule; the bottom sits at the entity's position.
struct CapsuleCollider
{
    float radius = 0.3f;
    float height = 1.8f;
};

struct CharacterState
{
    bool  grounded         = false;
    float ground_normal[3] = {0, 0, 1};
};

struct AngularVelocity
{
    float x = 0, y = 0, z = 0;   // rad/s, about the same axes as Velocity
};

struct Orientation
{
    float q[4] = {0, 0, 0, 1};   // a quaternion, in the same axes
};

// How often a body is stepped, by its distance from the player (game::PhysicsTier).
struct PhysicsLOD
{
    int    tier = 0;
    double owed = 0;             // seconds not yet simulated
};

struct GravityAffected {};   // tag: subject to centrifugal/Coriolis

} // namespace ecs
