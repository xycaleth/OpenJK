#version 460 core

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) flat out uint out_PassNum;

// Draw as a fullscreen triangle
void main()
{
    const vec2 positions[] = { {-1.0, -1.0}, {-1.0, 3.0}, {3.0, -1.0} };
    const vec2 tcs[] = { {0.0, 0.0}, {0.0, 2.0}, {2.0, 0.0} };
    
    uint v = uint(gl_VertexID);
    gl_Position = vec4(positions[v], 0.0, 1.0);
    out_TexCoord0 = tcs[v];
    out_PassNum = gl_BaseInstance;
}
