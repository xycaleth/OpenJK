#version 460 core
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 1) uniform vec4 u_color;
layout(binding = 0) uniform sampler2D u_texture;

layout(location = 0) in vec2 v_texCoord;
layout(location = 0) out vec4 out_color;

void main()
{
	out_color = texture(u_texture, v_texCoord) * u_color;
}
