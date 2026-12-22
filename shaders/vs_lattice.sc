$input a_position, i_data0, i_data1
$output v_color0, v_relPos, v_up

#include <bgfx_shader.sh>
#include "cylinder.sh"

// A module of a scaffold from afar (world::Lattice): a ribbon facing the camera along its middle line.
// Bars a fraction of a pixel thick would break up into dashes and crawl; a ribbon as wide as the
// module looks, and as opaque as its bars cover on average, doesn't.
// a_position: x which end of the line (0, 1), y which side of it (-1, 1)
// i_data0, i_data1: as vs_bridge
uniform vec4 u_camChunk;    // xy: camera's chunk column and row, zw: camera minus that chunk's centre
uniform vec4 u_grid;        // xy: chunk size in metres, z: column count
uniform vec4 u_stone[4];    // [2] the steel's colour
uniform vec4 u_lattice[3];  // the line's ends; xy its size along the axes across it, zw how much of that is steel

void main()
{
    float dcol = i_data1.x - u_camChunk.x;
    dcol -= u_grid.z * floor(dcol / u_grid.z + 0.5);
    vec2  origin = vec2(dcol, i_data1.y - u_camChunk.y) * u_grid.xy + i_data0.xy - u_camChunk.zw;
    float cr = cos(i_data0.w);
    float sr = sin(i_data0.w);

    vec3 q   = mix(u_lattice[0].xyz, u_lattice[1].xyz, a_position.x);
    vec2 off = vec2(cr * q.x - sr * q.y, sr * q.x + cr * q.y);
    vec3 tangent, up;
    vec3 p = cyl_position(vec3(origin.x, origin.y + off.y, i_data0.z + q.z), tangent, up);
    p += tangent * off.x;

    // The module's own axes in render space.
    vec3  ex = cr * tangent + vec3(0.0, 0.0, sr);
    vec3  ey = -sr * tangent + vec3(0.0, 0.0, cr);
    bool  tall  = abs(u_lattice[1].z - u_lattice[0].z) > 0.5;
    vec3  along = tall ? up : ex;
    vec3  e1    = tall ? ex : ey;
    vec3  e2    = tall ? ey : up;
    vec3  side  = cross(along, p);
    side /= max(length(side), 1e-3);
    float c1    = abs(dot(side, e1));
    float c2    = abs(dot(side, e2));
    float wide  = u_lattice[2].x * c1 + u_lattice[2].y * c2;
    float solid = u_lattice[2].z * c1 + u_lattice[2].w * c2;

    // Never thinner than a pixel and a half.
    float metres = 2.0 * length(p) / (u_proj[1][1] * u_viewRect.w);
    float drawn  = max(wide, 1.5 * metres);
    p += side * (0.5 * a_position.y * drawn);

    v_color0    = vec4(u_stone[2].rgb, clamp(solid / drawn, 0.0, 1.0));
    v_relPos    = p;
    v_up        = up;
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
