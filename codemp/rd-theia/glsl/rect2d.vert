#version 460 core

#include "ring.glsl"

// One screen-space rectangle per draw: glDrawArrays(GL_TRIANGLE_STRIP, 0, 4), no vertex streams.
// position is the corner that gets tc0, and position + size the opposite corner, which gets tc1.
// Both are in NDC, so the caller picks the orientation: a negative size flips that axis.
layout(std430, binding = 0) readonly buffer Draw2DParams
{
    vec2 position;
    vec2 size;
    vec2 tc0;
    vec2 tc1;
    vec4 color;
};

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) out vec4 out_Color;

void main()
{
    // Strip order (0,0) (1,0) (0,1) (1,1), the same as R_Splash's glBegin strip.
    uint v = uint(gl_VertexID);
    vec2 corner = vec2(float(v & 1u), float(v >> 1u));

    gl_Position = vec4(position + size * corner, 0.0, 1.0);
    out_TexCoord0 = mix(tc0, tc1, corner);
    out_Color = color;
}
