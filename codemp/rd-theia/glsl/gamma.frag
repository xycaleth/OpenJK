#version 460 core

layout(binding = 0) uniform sampler2D u_ScreenTexture;
layout(binding = 1) uniform sampler3D u_LUT;

layout(location = 0) in vec2 in_TexCoord0;

layout(location = 0) out vec4 out_Color;

void main()
{
    vec4 c0 = texture(u_ScreenTexture, in_TexCoord0);
    out_Color = vec4(texture(u_LUT, c0.rgb).rgb, 1.0);
}