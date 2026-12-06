#version 460 core

#include "ring.glsl"

// One screen-space rectangle per draw: glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, 1, drawIndex),
// no vertex streams. pos0 is the corner that gets tc0 and pos1 the opposite corner, which gets tc1.
// Both are in NDC, so the caller picks the orientation: swap their y to flip vertically.
// draw2DParams_t in tr_local.h: 64 bytes, so the array stride matches sizeof(draw2DParams_t).
struct Draw2DParams
{
    vec2 pos0;
    vec2 pos1;
    vec2 tc0;
    vec2 tc1;
    vec4 color;
    uint pad[4];
};

layout(std430, binding = 5) readonly buffer Draw2DParamsBuffer
{
    Draw2DParams draw2DParams[];
};

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) out vec4 out_Color;

void main()
{
    const Draw2DParams draw = draw2DParams[gl_BaseInstance];

    // Strip order (0,0) (1,0) (0,1) (1,1), the same as R_Splash's glBegin strip.
    uint v = uint(gl_VertexID);
    vec2 corner = vec2(float(v & 1u), float(v >> 1u));

    gl_Position = vec4(mix(draw.pos0, draw.pos1, corner), 0.0, 1.0);
    out_TexCoord0 = mix(draw.tc0, draw.tc1, corner);
    out_Color = draw.color;
}
