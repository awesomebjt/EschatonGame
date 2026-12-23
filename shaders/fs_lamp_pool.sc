$input v_color0

#include <bgfx_shader.sh>

// g: the pool's light, (1 - (d/r)^2)^2, bright under the lamp and falling smoothly to nothing at its
// edge; b: the lantern's altitude, over which it lights nothing (both blended max; tree_shadow.sh's
// lamp_light reads them).
void main()
{
    float q = dot(v_color0.xy, v_color0.xy);
    if (q >= 1.0)
        discard;
    float f = (1.0 - q) * (1.0 - q);
    gl_FragColor = vec4(0.0, v_color0.z * f, v_color0.w, 0.0);
}
