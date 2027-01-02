#version 460 core

#include "common.glsl"
#include "q3shader.glsl"

layout(binding = 0) uniform sampler2D u_texture0;
layout(binding = 1) uniform sampler2D u_texture1;

layout(location = 0) in vec4 in_TexCoords[8];
layout(location = 8) in vec4 in_Colors[8];
layout(location = 16) in float in_FogDepth;
layout(location = 17) flat in uint in_DrawIndex;
layout(location = 18) in vec3 in_Position;
layout(location = 19) in vec3 in_Normal;

layout(location = 0) out vec4 out_Color;

vec4 ApplyFog(DrawParams draw, vec4 color)
{
	if (draw.fogMode == FOG_NONE) {
		return color;
	}

	const float fogDepth = abs(in_FogDepth);
	float f;
	if (draw.fogMode == FOG_EXP2) {
		float d = fogs[draw.fogIndex].density * fogDepth;
		f = exp(-d * d);
	} else {
		f = (draw.fogEnd - fogDepth) / (draw.fogEnd - draw.fogStart);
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

vec4 SampleTextureBundle(Q3Shader shader, Q3ShaderStage stage, uint texCoordIndex, int index)
{
	if ((shader.glslCapabilities & GLSL_CAP_TEXTURE_HANDLES) != 0) {
		const uint handle = bitfieldExtract(stage.textureHandles, 16 * index, 16);
		const vec2 tc = index == 1 ? in_TexCoords[texCoordIndex].pq : in_TexCoords[texCoordIndex].st;

		return texture(u_shaderTextures[handle], tc);
	} else {
		switch (index) {
		default:
		case 0:
			return texture(u_texture0, in_TexCoords[0].st);
		case 1:
			return texture(u_texture1, in_TexCoords[0].pq);
		}
	}
}

vec4 SampleStageTextures(DrawParams draw, Q3Shader shader, Q3ShaderStage stage, uint texCoordIndex)
{
	const uint multitextureEnv = texCoordIndex == 0 ? bitfieldExtract(draw.dataBits, 0, 2) : TEX_ENV_NONE;

	switch (multitextureEnv) {
	default:
	case TEX_ENV_NONE:
		return SampleTextureBundle(shader, stage, texCoordIndex, 0);
	case TEX_ENV_ADD: {
		vec4 c0 = SampleTextureBundle(shader, stage, texCoordIndex, 0);
		vec4 c1 = SampleTextureBundle(shader, stage, texCoordIndex, 1);
		return vec4(c0.rgb + c1.rgb, c0.a * c1.a);
	}
	case TEX_ENV_REPLACE:
		return SampleTextureBundle(shader, stage, texCoordIndex, 1);
	case TEX_ENV_MODULATE:
		return SampleTextureBundle(shader, stage, texCoordIndex, 0) * SampleTextureBundle(shader, stage, texCoordIndex, 1);
	}
}

vec4 Blend(vec4 src, vec4 dst, Q3ShaderStage stage)
{
	const uint srcBlend = bitfieldExtract(stage.blendFunc, 0, 4);
	const uint dstBlend = bitfieldExtract(stage.blendFunc, 4, 4);

	if (stage.blendFunc == 0) {
		return src;
	}

	vec4 srcFactor = vec4(1.0);
	switch (srcBlend) {
	case GLS_SRCBLEND_ZERO:					srcFactor = vec4(0.0);									break;
	case GLS_SRCBLEND_ONE:					srcFactor = vec4(1.0);									break;
	case GLS_SRCBLEND_DST_COLOR:			srcFactor = dst;										break;
	case GLS_SRCBLEND_ONE_MINUS_DST_COLOR:	srcFactor = vec4(1.0) - dst;							break;
	case GLS_SRCBLEND_SRC_ALPHA:			srcFactor = vec4(src.a);								break;
	case GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA:	srcFactor = vec4(1.0 - src.a);							break;
	case GLS_SRCBLEND_DST_ALPHA:			srcFactor = vec4(dst.a);								break;
	case GLS_SRCBLEND_ONE_MINUS_DST_ALPHA:	srcFactor = vec4(1.0 - dst.a);							break;
	case GLS_SRCBLEND_ALPHA_SATURATE:		srcFactor = vec4(vec3(min(src.a, 1.0 - dst.a)), 1.0);	break;
	}

	vec4 dstFactor = vec4(0.0);
	switch (dstBlend) {
	case GLS_DSTBLEND_ZERO:					dstFactor = vec4(0.0);			break;
	case GLS_DSTBLEND_ONE:					dstFactor = vec4(1.0);			break;
	case GLS_DSTBLEND_SRC_COLOR:			dstFactor = src;				break;
	case GLS_DSTBLEND_ONE_MINUS_SRC_COLOR:	dstFactor = vec4(1.0) - src;	break;
	case GLS_DSTBLEND_SRC_ALPHA:			dstFactor = vec4(src.a);		break;
	case GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA:	dstFactor = vec4(1.0 - src.a);	break;
	case GLS_DSTBLEND_DST_ALPHA:			dstFactor = vec4(dst.a);		break;
	case GLS_DSTBLEND_ONE_MINUS_DST_ALPHA:	dstFactor = vec4(1.0 - dst.a);	break;
	}

	return clamp(src * srcFactor + dst * dstFactor, 0.0, 1.0);
}

vec4 CalcSurfaceColor(DrawParams draw)
{
#if defined(PASS_SHADER_STAGES_ALL)
	const Q3Shader shader = LoadQ3Shader(draw);
    const uint numStages = bitfieldExtract(shader.stagePackedData, 0, 4);

	vec4 dst = vec4(0.0);
    for (int i = 0; i < numStages; ++i) {
		const Q3ShaderStage stage = LoadQ3ShaderStageByIndex(shader, i);
		if (stage.used == 0) continue;

		const vec4 src = SampleStageTextures(draw, shader, stage, i) * in_Colors[i];
		dst = Blend(src, dst, stage);
	}

	vec4 color = dst;
#elif defined(PASS_SHADER_STAGES)
	const Q3Shader shader = LoadQ3Shader(draw);
	const Q3ShaderStage stage = LoadQ3ShaderStage(shader, draw);
	vec4 color = SampleStageTextures(draw, shader, stage, 0);
	color *= in_Colors[0];
#else
	vec4 color = texture(u_texture0, in_TexCoords[0].st);
	color *= in_Colors[0];
#endif

#if defined(ALPHA_TEST_GT0)
	if (color.a <= 0.0) { discard; }
#elif defined(ALPHA_TEST_LT128)
	if (color.a >= 0.5) { discard; }
#elif defined(ALPHA_TEST_GE128)
	if (color.a < 0.5) { discard; }
#elif defined(ALPHA_TEST_GE192)
	if (color.a < 0.75) { discard; }
#endif

	return ApplyFog(draw, color);
}

// Calculates light attenuation, but treats the radius as a proxy for the light
// intensity. Two things to note:
//
// 1. The light has a size, so the result stays finite as dist reaches 0. It can
//    still be well above 1 close to the light.
// 2. Returns 0 when dist >= radius
float LightAttenuation(float dist, float radius)
{
	// Matches the original dlights at half the radius, facing the light.
	const float INTENSITY_SCALE = 0.222;
	const float SOURCE_SIZE_SCALE = 0.1;

	const float radius2 = radius * radius;
	const float dist2 = dist * dist;
	const float intensity = INTENSITY_SCALE * radius2;
	const float sourceSize2 = SOURCE_SIZE_SCALE * SOURCE_SIZE_SCALE * radius2;

	const float x2 = dist2 / radius2;
	const float window = clamp(1.0 - x2 * x2, 0.0, 1.0);

	return window * window * intensity / (dist2 + sourceSize2);
}

vec4 CalcLighting(DrawParams draw)
{
	const vec3 N = normalize(in_Normal);
	const ViewParams view = LoadViewParams(draw.viewParamsOffset);

	vec3 lighting = vec3(0.0);

	for (uint dlightBits = draw.dlightBits; dlightBits != 0; dlightBits &= dlightBits - 1u) {
		const uint lightIndex = findLSB(dlightBits);
		const Light light = LoadLight(view, lightIndex);

		const vec3 toLight = light.position - in_Position;
		const float distToLight = length(toLight);
		const vec3 L = toLight / max(distToLight, 1e-4);

		const float NL = max(0.0, dot(N, L));
		lighting += NL * light.color * LightAttenuation(distToLight, light.radius);
	}

	return vec4(lighting, 1.0);
}

vec4 CalcLightingPassColorTranslucent(DrawParams draw)
{
	return CalcLighting(draw);
}

vec4 CalcLightingPassColor(DrawParams draw)
{
	const vec4 albedo = texture(u_texture0, in_TexCoords[0].st);
	const vec4 lighting = CalcLighting(draw);

	return albedo * lighting;
}

vec4 CalcFogPassColor(DrawParams draw)
{
	const WorldFog fog = fogs[draw.fogIndex];
	const ViewParams view = LoadViewParams(draw.viewParamsOffset);

	return vec4(
		fog.color * view.identityLight,
		CalcFogFactor(fog, view.origin, in_Position, in_FogDepth)
	);
}

void main()
{
	const DrawParams draw = drawParams[in_DrawIndex];
#if defined(PASS_FOG)
	out_Color = CalcFogPassColor(draw);
#elif defined(PASS_LIGHTING)
 #if defined(PASS_LIGHTING_TRANSLUCENT)
	out_Color = CalcLightingPassColorTranslucent(draw);
 #else
	out_Color = CalcLightingPassColor(draw);
 #endif
#else
	out_Color = CalcSurfaceColor(draw);
#endif
}
