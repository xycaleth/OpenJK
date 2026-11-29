#version 460 core

layout(location = 0) uniform sampler2D u_Texture0;

layout(location = 0) in vec2 in_TexCoord0;
layout(location = 1) in vec4 in_Color;

layout(location = 0) out vec4 out_Color;

void main()
{
    out_Color = in_Color * texture(u_Texture0, in_TexCoord0);
}