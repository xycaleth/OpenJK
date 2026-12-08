#version 460 core

layout(binding = 0) uniform sampler2D u_Texture;
layout(location = 0) in vec2 in_TexCoord0;
layout(location = 0) out vec4 out_Color;

void main()
{
    out_Color = texture(u_Texture, in_TexCoord0);
}