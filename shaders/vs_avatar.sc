$input a_position, a_normal, i_data0, i_data1, i_data2, i_data3
$output v_color0, v_normal, v_up, v_relPos, v_tangent

#include <bgfx_shader.sh>
#include "cylinder.sh"

// Other players: a capsule mesh standing on its feet at the origin, local +y
// forward, instanced once per player.
// i_data0: xy map position relative to the camera (x wrapped), z altitude of the
//          feet (absolute, as cyl_position expects)
// i_data1: rgb player colour
// i_data2, i_data3: the way they face and from their feet to their head, along the map's axes there
void main()
{
    vec3 tangent, up;
    vec3 base = cyl_position(i_data0.xyz, tangent, up);

    // The map's axes are left-handed (spinward, axial, up), so right is up x forward there turned round.
    vec3 f = normalize(i_data2.xyz);
    vec3 u = normalize(i_data3.xyz);
    vec3 r = cross(f, u);
    vec3 at = vec3(a_position.x * i_data2.w, a_position.yz);      // a canopy opening spreads sideways
    vec3 q = at.x * r + at.y * f + at.z * u;
    vec3 n = a_normal.x * r + a_normal.y * f + a_normal.z * u;

    vec3 p = base + cyl_direction(q, tangent, up);
    v_color0    = vec4(i_data1.rgb, 1.0 - i_data1.w);     // a: has a visor
    v_normal    = cyl_direction(n, tangent, up);
    v_up        = up;
    v_relPos    = p;
    v_tangent   = vec4(a_position, 0.0);   // local position, for the visor
    gl_Position = mul(u_viewProj, vec4(p, 1.0));
}
