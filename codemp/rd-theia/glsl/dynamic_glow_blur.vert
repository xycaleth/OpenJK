#version 460 core

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) flat out uint out_PassNum;

// Draw as a fullscreen triangle
void main()
{
    uint v = uint(gl_VertexID);
    vec2 tc = vec2(float(v & 2u), float((v << 1u) & 2u));

    gl_Position = vec4(tc * 2.0 - 1.0, 0.0, 1.0);
    out_TexCoord0 = tc;
    out_PassNum = gl_BaseInstance;
}
