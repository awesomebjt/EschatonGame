#pragma once

#include <string>

#include <bgfx/bgfx.h>

namespace render {

// Small repeating textures for the terrain. The first two are drawn here at startup rather
// than shipped as files. Both wrap seamlessly; the shaders keep the repeat from showing (grass.sh
// lays rotated patches of it, water.sh slides four layers of different sizes).

// Grass from above, k_grass_tile metres across. r: the blades' tone, g: how dry each
// one is; both average exactly 0.5, so the far mips leave the ground's colour alone.
inline constexpr float k_grass_tile = 2.0f;
bgfx::TextureHandle create_grass_texture();

// Ripples: the slopes of a sum of waves, each slope with a standard deviation of 1.
// rg: slope / k_ripple_range, packed to 0..1; b: |slope|² / (2 k_ripple_range²), whose
// mips keep the roughness the averaged slopes lose (water.sh turns it into blur).
inline constexpr float k_ripple_range = 4.0f;
bgfx::TextureHandle create_ripple_texture();

// A texture from a file that bgfx can read (assets/textures/ground/*.dds, tools/surface_textures.py), filtered as
// the two above. If it can't be read it says so and gives a single 0.5, which changes nothing it multiplies.
// `layers` over 1: an array of so many (assets/textures/walls/walls.dds).
bgfx::TextureHandle load_detail_texture(const std::string& path, uint16_t layers = 1);

// How many layers that has, and the stage fs_building reads it from (shaders/walls.sh).
inline constexpr uint16_t k_wall_layers = 5;
inline constexpr uint8_t  k_wall_stage  = 3;

} // namespace render
