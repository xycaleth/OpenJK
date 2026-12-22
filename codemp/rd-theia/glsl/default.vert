#version 460 core

#include "common.glsl"
#include "q3shader.glsl"

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) out vec2 out_TexCoord1;
layout(location = 2) out vec4 out_Color;
layout(location = 3) out float out_FogDepth;
layout(location = 4) flat out uint out_DrawIndex;

// default and its alpha-test variants each compile this file, and one surface's
// passes can use different variants (D19). GLS_DEPTHFUNC_EQUAL passes need the same depth.
invariant gl_Position;

// pcg, from Jarzynski and Olano, "Hash Functions for GPU Rendering" (JCGT 2020)
uint Hash(uint x)
{
	const uint state = x * 747796405u + 2891336453u;
	const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

// -1..1
float NoiseValue(int i)
{
	return float(Hash(uint(i))) * (2.0 / 4294967295.0) - 1.0;
}

// -1..1. The same input has to give the same output: every vertex of a surface evaluates it.
float GetNoise(float t)
{
	const float i = floor(t);
	return mix(NoiseValue(int(i)), NoiseValue(int(i) + 1), t - i);
}

// 0..2
float GetNoiseTime(int timeMs)
{
	return 1.0 + NoiseValue(timeMs);
}

#define PI 3.14159265

float CalcWaveFunc(WaveForm wf, float shaderTime)
{
	const float t = fract(wf.phase + shaderTime * wf.frequency);

	float f = 0.0;
	switch (wf.func) {
		case GF_SIN:
			f = sin(t * 2.0 * PI);
			break;
		case GF_SQUARE:
			f = t < 0.5 ? 1.0 : -1.0;
			break;
		case GF_TRIANGLE:
			f = t < 0.5 ? 1.0 - abs(4.0 * t - 1.0) : abs(4.0 * t - 3.0) - 1.0;
			break;
		case GF_SAWTOOTH:
			f = t;
			break;
		case GF_INVERSE_SAWTOOTH:
			f = 1.0 - t;
			break;
	}

	return wf.base + f * wf.amplitude;
}

float EvalWaveForm(WaveForm wf, float shaderTime, int viewTime)
{
	switch (wf.func) {
		case GF_NONE:
			return 0.0;
		case GF_SIN:
		case GF_SQUARE:
		case GF_TRIANGLE:
		case GF_SAWTOOTH:
		case GF_INVERSE_SAWTOOTH:
			return CalcWaveFunc(wf, shaderTime);
		case GF_NOISE:
			return wf.base + GetNoise((shaderTime + wf.phase) * wf.frequency) * wf.amplitude;
		case GF_RAND:
			if (GetNoiseTime(int(viewTime + wf.phase)) <= wf.frequency) {
				return wf.base + wf.amplitude;
			} else {
				return wf.base;
			}
	}
	return 0.0;
}

vec4 CalcColor(
	DrawParams draw,
	ViewParams view,
	vec3 eyeToVertex,
	Entity entity,
	vec4 inputColor,
	vec3 modelSpacePosition,
	vec3 normal,
	Q3Shader shader,
	Q3ShaderStage stage)
{
	if (draw.rgbGen == CGEN_BAD) {
		return inputColor;
	}

	const vec4 shaderRgba = unpackUnorm4x8(entity.shaderRgba);
	if ((entity.renderfx & RF_VOLUMETRIC) != 0) {
		const vec3 lookDirection = GetLookDirection(view);

		// This only works if the model isn't rotated because 'normal' is in
		// model space. Easily fixed by rotating the normal into world space once
		// the model matrix is available.
		float f = dot(normal, lookDirection);
		f *= f;
		f *= f;
		f *= step(0.2, f);

		return vec4(shaderRgba.r * (1.0 - f));
	}

	const vec4 stageConstantColor = unpackUnorm4x8(stage.packedConstantColor);
	
	vec4 color;
	switch (draw.rgbGen) {
	case CGEN_IDENTITY:
		color = vec4(1.0);
		break;
	case CGEN_IDENTITY_LIGHTING:
		color = vec4(view.identityLight);
		break;
	case CGEN_VERTEX:
		color = vec4(inputColor.rgb * view.identityLight, inputColor.a);
		break;
	case CGEN_EXACT_VERTEX:
		color = inputColor;
		break;
	case CGEN_ONE_MINUS_VERTEX:
		color.rgb = (vec3(1.0) - inputColor.rgb) * view.identityLight;
		break;
	case CGEN_CONST:
	 	color = stageConstantColor;
		break;
	case CGEN_ENTITY:
		color = shaderRgba;
		break;
	case CGEN_ONE_MINUS_ENTITY:
		color = vec4(1.0) - shaderRgba;
		break;
	case CGEN_LIGHTING_DIFFUSE: {
		const float NL = max(0.0, dot(normal, entity.lightDirection.xyz));
		const vec4 ambientLight = unpackUnorm4x8(entity.ambientLight);
		const vec3 directionalLight = unpackUnorm4x8(entity.directionalLight).rgb;

		const float alpha = NL > 0.0 ? 1.0 : ambientLight.a;
		color = vec4(min(vec3(1.0), ambientLight.rgb + NL*directionalLight), alpha);
		break;
	}
	case CGEN_LIGHTING_DIFFUSE_ENTITY: {
		const float NL = max(0.0, dot(normal, entity.lightDirection.xyz));
		const vec3 ambientLight = unpackUnorm4x8(entity.ambientLight).rgb;
		const vec3 directionalLight = unpackUnorm4x8(entity.directionalLight).rgb;

		color = vec4(min(vec3(1.0), ambientLight + NL*directionalLight), shaderRgba.a);
		color.rgb *= shaderRgba.rgb;
		break;
	}
	case CGEN_WAVEFORM: {
		const WaveForm wf = LoadWaveFormFromStaticBuffer(stage.rgbWaveWordOffset);
		const float f = clamp(EvalWaveForm(wf, draw.shaderTime, view.time) * view.identityLight, 0.0, 1.0);

		color = vec4(vec3(f), 1.0);
		break;
	}
	case CGEN_LIGHTMAPSTYLE:
		color = unpackUnorm4x8(dwords[view.lightStylesWordOffset + stage.lightmapStyle]);
		break;
	default:
	case CGEN_FOG: // unused
		break;
	}

	if ((entity.renderfx & RF_FORCE_ENT_ALPHA) != 0) {
		color.a = shaderRgba.a;
	} else {
		switch (draw.alphaGen) {
		default:
		case AGEN_BLEND: // unused
		case AGEN_SKIP:
			break;
		case AGEN_IDENTITY:
			if (draw.rgbGen != CGEN_IDENTITY) {
				if ((draw.rgbGen == CGEN_VERTEX && view.identityLight != 1.0) || draw.rgbGen != CGEN_VERTEX) {
					color.a = 1.0;
				}
			}
			break;
		case AGEN_VERTEX:
			if (draw.rgbGen != CGEN_VERTEX) {
				color.a = inputColor.a;
			}
			break;
		case AGEN_ONE_MINUS_VERTEX:
			color.a = 1.0 - inputColor.a;
			break;
		case AGEN_CONST:
			if (draw.rgbGen != CGEN_CONST) {
				color.a = stageConstantColor.a;
			}
			break;
		case AGEN_ENTITY:
			color.a = shaderRgba.a;
			break;
		case AGEN_ONE_MINUS_ENTITY:
			color.a = 1.0 - shaderRgba.a;
			break;
		case AGEN_PORTAL:
			color.a = clamp(length(eyeToVertex) / shader.portalRange, 0.0, 1.0);
			break;
		case AGEN_WAVEFORM: {
			const WaveForm wf = LoadWaveFormFromStaticBuffer(stage.alphaWaveWordOffset);
			color.a = clamp(EvalWaveForm(wf, draw.shaderTime, view.time), 0.0, 1.0);
			break;
		}
		case AGEN_LIGHTING_SPECULAR:
			const vec3 lightDir = entity.lightDirection.w == 1.0f
				? entity.lightDirection.xyz
				: normalize(vec3(-960.0, 1980.0, 96.0) - modelSpacePosition);

			const vec3 R = reflect(lightDir, normal);
			const vec3 V = normalize(eyeToVertex);
			const float l = max(dot(R, V), 0.0);
			color.a = min(l * l * l * l, 1.0);
			break;
		}
	}

	return color;
}

vec2 GenTexCoordsForBundle(DrawParams draw, vec3 eyeToVertex, vec3 position, vec3 normal, uint vertexID, Q3Shader shader, uint tcGen, vec3 tcGenVector0, vec3 tcGenVector1)
{
	switch (tcGen) {
		case TCGEN_TEXTURE:
			return LoadVec2(draw.texCoord0Offset, vertexID * shader.numTexCoordSets);
		case TCGEN_LIGHTMAP:
			return LoadVec2(draw.texCoord0Offset, vertexID * shader.numTexCoordSets + 1);
		case TCGEN_LIGHTMAP1:
			return LoadVec2(draw.texCoord0Offset, vertexID * shader.numTexCoordSets + 2);
		case TCGEN_LIGHTMAP2:
			return LoadVec2(draw.texCoord0Offset, vertexID * shader.numTexCoordSets + 3);
		case TCGEN_LIGHTMAP3:
			return LoadVec2(draw.texCoord0Offset, vertexID * shader.numTexCoordSets + 4);
		case TCGEN_IDENTITY:
			return vec2(0.0);
		case TCGEN_VECTOR:
			return vec2(
				dot(position, tcGenVector0),
				dot(position, tcGenVector1)
			);
		case TCGEN_ENVIRONMENT_MAPPED: {
			const vec3 V = normalize(eyeToVertex);
			const vec3 reflected = reflect(V, normal);
			return vec2(reflected.y, -reflected.z) * 0.5 + vec2(0.5);
		}
		case TCGEN_FOG:
		case TCGEN_BAD:
			return LoadVec2(draw.texCoord0Offset, vertexID * shader.numTexCoordSets);
	}
}

vec2 ModifyTexCoords(DrawParams draw, ViewParams view, Entity entity, vec3 position, vec2 tc, uint numTexMods, uint texModsBaseWordOffset)
{
	vec2 modifiedTc = tc;

	for (uint i = 0; i < numTexMods; ++i) {
		const TexMod tm = LoadTexMod(texModsBaseWordOffset, i);
		switch (tm.type) {
		case TMOD_NONE:
			i = numTexMods;
			break;
		case TMOD_TURBULENT: {
			const float now = fract(tm.wave.phase + draw.shaderTime * tm.wave.frequency) * 2.0 * PI;
			modifiedTc += sin(vec2(position.x + position.z, position.y) * (PI / 512.0) + now) * tm.wave.amplitude;
			break;
		}
		case TMOD_ENTITY_TRANSLATE: {
			modifiedTc += fract(entity.shaderTexCoord * draw.shaderTime);
			break;
		}
		case TMOD_SCROLL:
			modifiedTc += fract(tm.transform[2] * draw.shaderTime);
			break;
		case TMOD_TRANSFORM:
			modifiedTc = tm.transform * vec3(modifiedTc, 1.0);
			break;
		case TMOD_SCALE:
			modifiedTc *= tm.transform[2].xy;  // scale is put into last column
			break;
		case TMOD_ROTATE: {
			const float degreesPerSec = tm.transform[2][0];
			const float angle = radians(-degreesPerSec * draw.shaderTime);
			const float cosA  = cos(angle);
			const float sinA = sin(angle);
			const mat3x2 m = mat3x2(
				vec2(cosA, sinA),
				vec2(-sinA, cosA),
				vec2(0.5) + 0.5 * vec2(-cosA, -sinA) + 0.5 * vec2(sinA, -cosA)
			);
			modifiedTc = m * vec3(modifiedTc, 1.0);
			break;
		}
		case TMOD_STRETCH: {
			const float scale = 1.0 / EvalWaveForm(tm.wave, draw.shaderTime, view.time);
			modifiedTc = (modifiedTc - 0.5) * scale + 0.5;
			break;
		}
		default:
			break;
		}
	}

	return modifiedTc;
}

vec4 CalcTexCoords(DrawParams draw, ViewParams view, Entity entity, vec3 eyeToVertex, vec3 position, vec3 normal, uint vertexID, Q3Shader shader, Q3ShaderStage stage)
{
	const bool useTcGen = bitfieldExtract(draw.dataBits, 2, 1) != 0;
	if (!useTcGen) {
		return vec4(
			LoadVec2(draw.texCoord0Offset, vertexID),
			LoadVec2(draw.texCoord1Offset, vertexID)
		);
	} else {
		const bool isMultitexture = bitfieldExtract(stage.packedTcGenModData, 0, 1) != 0;
		const uint tcGen0 = bitfieldExtract(stage.packedTcGenModData, 1, 4);
		const uint numTexMods0 = bitfieldExtract(stage.packedTcGenModData, 9, 3);

		vec4 tc = vec4(0.0);
		tc.st = GenTexCoordsForBundle(
			draw,
			eyeToVertex,
			position,
			normal,
			vertexID,
			shader,
			tcGen0,
			stage.tc0GenVector0.xyz,
			stage.tc0GenVector1.xyz);
	
		tc.st = ModifyTexCoords(draw, view, entity, position, tc.st, numTexMods0, stage.tc0TexModBaseWordOffset);

		if (isMultitexture) {
			const uint tcGen1 = bitfieldExtract(stage.packedTcGenModData, 5, 4);
			const uint numTexMods1 = bitfieldExtract(stage.packedTcGenModData, 12, 3);

			tc.pq = GenTexCoordsForBundle(
				draw,
				eyeToVertex,
				position,
				normal,
				vertexID,
				shader,
				tcGen1,
				stage.tc1GenVector0.xyz,
				stage.tc1GenVector1.xyz);
		
			tc.pq = ModifyTexCoords(draw, view, entity, position, tc.pq, numTexMods1, stage.tc1TexModBaseWordOffset);
		}
		
		return tc;
	}
}

void main()
{
	const uint drawIndex = uint(gl_BaseInstance);
	const DrawParams draw = drawParams[drawIndex];
	const uint shaderIndex = bitfieldExtract(draw.shaderAndStageIndex, 4, 28);
	const uint stageIndex = bitfieldExtract(draw.shaderAndStageIndex, 0, 4);
	const Entity entity = entities[draw.entityIndex];

	uint v = uint(gl_VertexID);
	vec3 position = LoadVec3(draw.positionOffset, v);
	vec4 eyePos = entity.modelViewMatrix * vec4(position, 1.0);
	
	const vec4 color = UnpackColor(dwords[draw.colorOffset + v * draw.colorStride]);
	const vec3 normal = LoadVec3(draw.normalOffset, v);

	ViewParams view = LoadViewParams(draw.viewParamsOffset);

	gl_Position = view.projection * eyePos;
	gl_ClipDistance[0] = dot(view.clipPlane, eyePos);	// portal plane, used while GL_CLIP_DISTANCE0 is on

	if (shaderIndex != 0x0FFFFFFFu ) {
		const Q3Shader shader = shaders[shaderIndex];
		const uint firstStageIndex = bitfieldExtract(shader.stagePackedData, 4, 28);
		const Q3ShaderStage stage = shaderStages[firstStageIndex + stageIndex];

		const vec3 eyeToVertex = transpose(mat3(entity.modelViewMatrix)) * eyePos.xyz;

		out_Color = CalcColor(draw, view, eyeToVertex, entity, color, position, normal, shader, stage);
		
		const vec4 texCoords = CalcTexCoords(draw, view, entity, eyeToVertex, position, normal, v, shader, stage);
		out_TexCoord0 = texCoords.st;
		out_TexCoord1 = texCoords.pq;
	} else {
		out_Color = color;
		out_TexCoord0 = LoadVec2(draw.texCoord0Offset, v);
		out_TexCoord1 = LoadVec2(draw.texCoord1Offset, v);
	}
	
	out_FogDepth = abs(eyePos.z);
	out_DrawIndex = drawIndex;
}
