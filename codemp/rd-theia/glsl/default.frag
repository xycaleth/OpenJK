#version 460 compatibility

#include "common.glsl"

layout(binding = 0) uniform sampler2D u_texture0;
layout(binding = 1) uniform sampler2D u_texture1;

layout(location = 0) in vec2 in_TexCoord0;
layout(location = 1) in vec2 in_TexCoord1;
layout(location = 2) in vec4 in_Color;
layout(location = 3) in float in_FogDepth;

layout(location = 0) out vec4 out_Color;

vec4 ApplyFog(vec4 color)
{
	if (u_FogMode == FOG_NONE) {
		return color;
	}

	float f;
	if (u_FogMode == FOG_EXP2) {
		float d = fogs[u_FogIndex].density * in_FogDepth;
		f = exp(-d * d);
	} else {
		f = (u_FogEnd - in_FogDepth) / (u_FogEnd - u_FogStart);
	}
	f = clamp(f, 0.0, 1.0);

	vec3 fogColor = fogs[u_FogIndex].color;
	if (u_FogColorOverride == FOG_COLOR_OVERRIDE_BLACK) {
		fogColor = vec3(0.0);
	} else if (u_FogColorOverride == FOG_COLOR_OVERRIDE_WHITE) {
		fogColor = vec3(1.0);
	}

	return vec4(mix(fogColor, color.rgb, f), color.a);
}

void main()
{
	vec4 color = vec4(0.0);
	switch (u_MultitextureEnv) {
		case TEXENV_NONE:
			color = texture(u_texture0, in_TexCoord0);
			break;
		case TEXENV_ADD: {
			vec4 c0 = texture(u_texture0, in_TexCoord0);
			vec4 c1 = texture(u_texture1, in_TexCoord1);
			color = vec4(c0.rgb + c1.rgb, c0.a * c1.a);
			break;
		}
		case TEXENV_REPLACE:
			color = texture(u_texture1, in_TexCoord1);
			break;
		case TEXENV_MODULATE:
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

	out_Color = ApplyFog(color);
}
