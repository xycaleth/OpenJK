#version 460 core

layout(std430, binding=0) readonly buffer ResolveParams
{
    bool u_SoftGlow;
    bool u_DebugOutput;
};

layout(binding = 0) uniform sampler2D u_SceneTexture;
layout(binding = 1) uniform sampler2D u_GlowTexture;

layout(location = 0) in vec2 in_TexCoord0;

layout(location = 0) out vec4 out_Color;

void main()
{
    if (u_DebugOutput) {
        out_Color = texture(u_GlowTexture, in_TexCoord0);
    } else {
        vec4 c0 = texture(u_SceneTexture, in_TexCoord0);
        vec4 c1 = texture(u_GlowTexture, in_TexCoord0);

        if (u_SoftGlow) {
            out_Color = vec4((c0.rgb * (vec3(1.0) - c1.rgb)) + c1.rgb, 1.0);
        } else {
            out_Color = vec4(c0.rgb + c1.rgb, 1.0);
        }
    }
}