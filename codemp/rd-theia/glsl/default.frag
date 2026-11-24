#version 460 compatibility

#include "common.glsl"

layout(std430, binding = 0) readonly buffer DrawParams
{
	uint u_MultitextureEnv;
	uint pad0[3];
};

layout(binding = 0) uniform sampler2D u_texture0;
layout(binding = 1) uniform sampler2D u_texture1;

layout(location = 0) in vec2 in_TexCoord0;
layout(location = 1) in vec2 in_TexCoord1;
layout(location = 2) in vec4 in_Color;

void main()
{
	vec4 color = vec4(0.0);
	switch (u_MultitextureEnv) {
		case TEXENV_NONE:
			color = texture(u_texture0, in_TexCoord0);
			break;
		case TEXENV_ADD:
			color = texture(u_texture0, in_TexCoord0) + texture(u_texture1, in_TexCoord1);
			break;
		case TEXENV_REPLACE:
			color = texture(u_texture1, in_TexCoord1);
			break;
		case TEXENV_MODULATE:
			color = texture(u_texture0, in_TexCoord0) * texture(u_texture1, in_TexCoord1);
			break;
	}

	gl_FragColor = in_Color * color;
}
