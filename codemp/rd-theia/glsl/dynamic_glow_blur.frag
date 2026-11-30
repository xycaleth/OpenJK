#version 460 core

layout(location = 0) uniform sampler2D u_Texture0;

layout(std430, binding = 0) readonly buffer DynamicGlowParams
{
    vec2 u_TexelBaseOffset;
    vec2 u_TexelOffset;
    float u_BlurWeight;
};

layout(location = 0) in vec2 in_TexCoord0;
layout(location = 1) flat in uint in_PassNum;

layout(location = 0) out vec4 out_Color;

void main()
{
    vec2 texelOffset = u_TexelBaseOffset + u_TexelOffset * in_PassNum;

    vec4 c0 = texture(u_Texture0, in_TexCoord0 + vec2(-texelOffset.x, -texelOffset.y));
    vec4 c1 = texture(u_Texture0, in_TexCoord0 + vec2(-texelOffset.x,  texelOffset.y));
    vec4 c2 = texture(u_Texture0, in_TexCoord0 + vec2( texelOffset.x, -texelOffset.y));
    vec4 c3 = texture(u_Texture0, in_TexCoord0 + vec2( texelOffset.x,  texelOffset.y));

    out_Color = vec4(
        (c0.rgb*u_BlurWeight) + (c1.rgb*u_BlurWeight) + (c2.rgb*u_BlurWeight) + (c3.rgb*u_BlurWeight),
        1.0
    );
}