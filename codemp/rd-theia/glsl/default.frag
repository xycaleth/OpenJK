#version 460 core

#include "common.glsl"

layout(binding = 0) uniform sampler2D u_texture0;
layout(binding = 1) uniform sampler2D u_texture1;

layout(location = 0) in vec2 in_TexCoord0;
layout(location = 1) in vec2 in_TexCoord1;
layout(location = 2) in vec4 in_Color;
layout(location = 3) in float in_FogDepth;
layout(location = 4) flat in uint in_DrawIndex;

layout(location = 0) out vec4 out_Color;

vec4 ApplyFog(DrawParams draw, vec4 color)
{
	if (draw.fogMode == FOG_NONE) {
		return color;
	}

	float f;
	if (draw.fogMode == FOG_EXP2) {
		float d = fogs[draw.fogIndex].density * in_FogDepth;
		f = exp(-d * d);
	} else {
		f = (draw.fogEnd - in_FogDepth) / (draw.fogEnd - draw.fogStart);
	}
	f = clamp(f, 0.0, 1.0);

	vec3 fogColor = fogs[draw.fogIndex].color;
	if (draw.fogColorOverride == FOG_COLOR_OVERRIDE_BLACK) {
		fogColor = vec3(0.0);
	} else if (draw.fogColorOverride == FOG_COLOR_OVERRIDE_WHITE) {
		fogColor = vec3(1.0);
	}

	return vec4(mix(fogColor, color.rgb, f), color.a);
}

void main()
{
	const DrawParams draw = drawParams[in_DrawIndex];
	const uint multitextureEnv = bitfieldExtract(draw.dataBits, 0, 2);

	vec4 color = vec4(0.0);
	switch (multitextureEnv) {
		case TEX_ENV_NONE:
			color = texture(u_texture0, in_TexCoord0);
			break;
		case TEX_ENV_ADD: {
			vec4 c0 = texture(u_texture0, in_TexCoord0);
			vec4 c1 = texture(u_texture1, in_TexCoord1);
			color = vec4(c0.rgb + c1.rgb, c0.a * c1.a);
			break;
		}
		case TEX_ENV_REPLACE:
			color = texture(u_texture1, in_TexCoord1);
			break;
		case TEX_ENV_MODULATE:
			color = texture(u_texture0, in_TexCoord0) * texture(u_texture1, in_TexCoord1);
			break;
	}

	color *= in_Color;

#if defined(ALPHA_TEST_GT0)
	if (color.a <= 0.0) { discard; }
#elif defined(ALPHA_TEST_LT128)
	if (color.a >= 0.5) { discard; }
#elif defined(ALPHA_TEST_GE128)
	if (color.a < 0.5) { discard; }
#elif defined(ALPHA_TEST_GE192)
	if (color.a < 0.75) { discard; }
#endif

	out_Color = ApplyFog(draw, color);
}
