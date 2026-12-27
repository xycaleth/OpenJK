#version 460 core

#include "common.glsl"
#include "q3shader.glsl"

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) out vec2 out_TexCoord1;
layout(location = 2) out vec4 out_Color;
layout(location = 3) out float out_FogDepth;
layout(location = 4) flat out uint out_DrawIndex;

// Ensure different passes of this same shader will produce identical
// position outputs. There can still be differences between say, the
// shader stages passes, and the fog/dlighting passes since they are
// compiled as different shader programs.
invariant gl_Position;

struct Vertex
{
	uint id;
	vec4 color;
	vec3 modelPosition; // after deforms
	vec3 worldPosition;
	vec3 worldNormal;
};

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

float DisintegrateThresholdSq(ViewParams view, Entity entity)
{
	const float threshold = (view.time - entity.endTime) * 0.045;
	return threshold * threshold;
}

float DisintegrateDistanceSq(Entity entity, Vertex v)
{
	const vec3 burnOrigin = entity.oldorigin;
	const vec3 vertexToOrigin = burnOrigin - v.modelPosition;
	return dot(vertexToOrigin, vertexToOrigin);
}

vec4 CalcDisintegrateBodyColor(ViewParams view, Entity entity, Vertex v)
{
	const float d = DisintegrateDistanceSq(entity, v);
	const float thresholdSq = DisintegrateThresholdSq(view, entity);

	if (d < thresholdSq) {
		return vec4(0.0);
	} else if (d < (thresholdSq + 60)) {
		return vec4(0.0, 0.0, 0.0, 1.0);
	} else if (d < (thresholdSq + 150)) {
		return vec4(0.44, 0.44, 0.44, 1.0);
	} else if (d < (thresholdSq + 180)) {
		return vec4(0.69, 0.69, 0.69, 1.0);
	} else {
		return vec4(1.0);
	}
}

vec4 CalcDisintegrateGlowColor(ViewParams view, Entity entity, Vertex v)
{
	const float d = DisintegrateDistanceSq(entity, v);
	return d < DisintegrateThresholdSq(view, entity) ? vec4(0.0) : vec4(1.0);
}

vec4 CalcVolumetricColor(ViewParams view, Entity entity, Vertex v)
{
	const vec4 shaderRgba = unpackUnorm4x8(entity.shaderRgba);
	const vec3 lookDirection = GetLookDirection(view);

	float f = dot(v.worldNormal, lookDirection);
	f *= f;
	f *= f;
	f *= step(0.2, f);

	return vec4(shaderRgba.r * (1.0 - f));
}

float SignedDistanceToPlane(vec3 point, vec4 plane)
{
	return dot(point, plane.xyz) - plane.w;
}

float CalcFogFactor(WorldFog fog, ViewParams view, Vertex v, float viewDepth)
{
	// Positive is inside the fog
	const float cameraDist = SignedDistanceToPlane(view.origin, fog.surface);
	const float vertexDist = SignedDistanceToPlane(v.worldPosition, fog.surface);
	const bool vertexOutsideFog = vertexDist < 0.0;

	float fractionInFog;
	if (cameraDist < 0.0) {
		fractionInFog = vertexOutsideFog ? 0.0 : vertexDist / (vertexDist - cameraDist);
	} else {
		fractionInFog = vertexOutsideFog ? 0.0 : 1.0;
	}

	return 1.0 - sqrt(clamp(viewDepth * fractionInFog / fog.depthForOpaque, 0.0, 1.0));
}

uint GetRgbGen(Q3ShaderStage stage, Entity entity)
{
	return HasRenderFx(entity, RF_RGB_TINT)
		? CGEN_ENTITY
		: bitfieldExtract(stage.colorGen, 0, 4);
}

vec4 CalcRgbGen(DrawParams draw, ViewParams view, Entity entity, Q3ShaderStage stage, Vertex v)
{
	const vec4 shaderRgba = unpackUnorm4x8(entity.shaderRgba);
	const vec4 stageConstantColor = unpackUnorm4x8(stage.packedConstantColor);

	vec4 color = vec4(0.0);
	switch (GetRgbGen(stage, entity)) {
	case CGEN_IDENTITY:
		color = vec4(1.0);
		break;
	case CGEN_BAD:
	case CGEN_IDENTITY_LIGHTING:
		color = vec4(view.identityLight);
		break;
	case CGEN_VERTEX:
		color = vec4(v.color.rgb * view.identityLight, v.color.a);
		break;
	case CGEN_EXACT_VERTEX:
		color = v.color;
		break;
	case CGEN_ONE_MINUS_VERTEX:
		color.rgb = (vec3(1.0) - v.color.rgb) * view.identityLight;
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
		const float NL = max(0.0, dot(v.worldNormal, DirectionToWorld(entity.modelMatrix, entity.lightDirection.xyz)));
		const vec4 ambientLight = unpackUnorm4x8(entity.ambientLight);
		const vec3 directionalLight = unpackUnorm4x8(entity.directionalLight).rgb;

		const float alpha = NL > 0.0 ? 1.0 : ambientLight.a;
		color = vec4(min(vec3(1.0), ambientLight.rgb + NL*directionalLight), alpha);
		break;
	}
	case CGEN_LIGHTING_DIFFUSE_ENTITY: {
		const float NL = max(0.0, dot(v.worldNormal, DirectionToWorld(entity.modelMatrix, entity.lightDirection.xyz)));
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

	return color;
}

// Some rgbGens set alpha too, and some alphaGens keep it: 'alpha' is what the rgbGen left.
float CalcAlphaGen(
	float alpha,
	DrawParams draw,
	ViewParams view,
	Entity entity,
	Q3Shader shader,
	Q3ShaderStage stage,
	Vertex v)
{
	const vec4 shaderRgba = unpackUnorm4x8(entity.shaderRgba);
	const vec4 stageConstantColor = unpackUnorm4x8(stage.packedConstantColor);
	const uint alphaGen = bitfieldExtract(stage.colorGen, 4, 4);
	const uint rgbGen = GetRgbGen(stage, entity);

	switch (alphaGen) {
	default:
	case AGEN_BLEND: // unused
	case AGEN_SKIP:
		break;
	case AGEN_IDENTITY:
		if (rgbGen != CGEN_VERTEX || view.identityLight != 1.0) {
			alpha = 1.0;
		}
		break;
	case AGEN_VERTEX:
		alpha = v.color.a;
		break;
	case AGEN_ONE_MINUS_VERTEX:
		alpha = 1.0 - v.color.a;
		break;
	case AGEN_CONST:
		alpha = stageConstantColor.a;
		break;
	case AGEN_ENTITY:
		alpha = shaderRgba.a;
		break;
	case AGEN_ONE_MINUS_ENTITY:
		alpha = 1.0 - shaderRgba.a;
		break;
	case AGEN_PORTAL:
		alpha = clamp(distance(v.worldPosition, view.origin) / shader.portalRange, 0.0, 1.0);
		break;
	case AGEN_WAVEFORM: {
		const WaveForm wf = LoadWaveFormFromStaticBuffer(stage.alphaWaveWordOffset);
		alpha = clamp(EvalWaveForm(wf, draw.shaderTime, view.time), 0.0, 1.0);
		break;
	}
	case AGEN_LIGHTING_SPECULAR:
		const vec3 lightDir = entity.lightDirection.w == 1.0f
			? DirectionToWorld(entity.modelMatrix, entity.lightDirection.xyz)
			: normalize(vec3(-960.0, 1980.0, 96.0) - v.worldPosition);

		const vec3 R = reflect(lightDir, v.worldNormal);
		const vec3 V = normalize(v.worldPosition - view.origin);
		const float l = max(dot(R, V), 0.0);
		alpha = min(l * l * l * l, 1.0);
		break;
	}

	return alpha;
}

vec4 AdjustColorForFog(vec4 color, DrawParams draw, ViewParams view, Entity entity, Q3ShaderStage stage, Vertex v)
{
	const uint adjustColorsForFog = bitfieldExtract(stage.colorGen, 8, 2);

	if (draw.fogIndex <= 0 || adjustColorsForFog == ACFF_NONE) {
		return color;
	}

	const vec4 eyePos = ModelToViewSpace(view, entity.modelMatrix, v.modelPosition);
	const float fogFactor = CalcFogFactor(fogs[draw.fogIndex], view, v, -eyePos.z);
	switch (adjustColorsForFog) {
	case ACFF_MODULATE_RGB:
		color.rgb *= fogFactor;
		break;
	case ACFF_MODULATE_RGBA:
		color *= fogFactor;
		break;
	case ACFF_MODULATE_ALPHA:
		color.a *= fogFactor;
		break;
	}

	return color;
}

vec4 CalcStageColor(
	DrawParams draw,
	ViewParams view,
	Entity entity,
	Q3Shader shader,
	Q3ShaderStage stage,
	Vertex v)
{
	vec4 color = CalcRgbGen(draw, view, entity, stage, v);
	color.a = CalcAlphaGen(color.a, draw, view, entity, shader, stage, v);
	return color;
}

vec4 CalcColor(
	DrawParams draw,
	ViewParams view,
	Entity entity,
	Q3Shader shader,
	Q3ShaderStage stage,
	Vertex v)
{
	if (IsDistortionDraw(draw)) {
		// Distortion draws have color mask disabled so no point calculating the color.
		return vec4(0.0);
	}

	const bool canDisintegrate = !IsShadowDraw(draw);

	vec4 color;
	if (HasRenderFx(entity, RF_VOLUMETRIC)) {
		color = CalcVolumetricColor(view, entity, v);
	} else if (canDisintegrate && HasRenderFx(entity, RF_DISINTEGRATE1)) {
		color = CalcDisintegrateBodyColor(view, entity, v);
	} else if (canDisintegrate && HasRenderFx(entity, RF_DISINTEGRATE2)) {
		color = CalcDisintegrateGlowColor(view, entity, v);
	} else {
		color = CalcStageColor(draw, view, entity, shader, stage, v);
	}

	if (IsG2SurfaceFadingOut(draw)) {
		color = vec4(
			min(color.rgb, vec3(draw.g2SurfaceFade)),
			draw.g2SurfaceFade
		);
	} else {
		color = AdjustColorForFog(color, draw, view, entity, stage, v);
	}

	if (HasRenderFx(entity, RF_FORCE_ENT_ALPHA)) {
		// This is a bit dumb that we just override any alpha color, even if the alpha
		// was adjusted for fog or it was overriden for a fading G2 surface, but this is
		// how vanilla did it.
		color.a = unpackUnorm4x8(entity.shaderRgba).a;
	}

	return color;
}

vec2 GenTexCoordsForBundle(
	TextureBundle bundle,
	DrawParams draw,
	ViewParams view,
	Q3Shader shader,
	Vertex v)
{
	switch (bundle.tcGen) {
		case TCGEN_TEXTURE:
			return LoadVec2(draw.texCoord0Offset, v.id * shader.numTexCoordSets);
		case TCGEN_LIGHTMAP:
			return LoadVec2(draw.texCoord0Offset, v.id * shader.numTexCoordSets + 1);
		case TCGEN_LIGHTMAP1:
			return LoadVec2(draw.texCoord0Offset, v.id * shader.numTexCoordSets + 2);
		case TCGEN_LIGHTMAP2:
			return LoadVec2(draw.texCoord0Offset, v.id * shader.numTexCoordSets + 3);
		case TCGEN_LIGHTMAP3:
			return LoadVec2(draw.texCoord0Offset, v.id * shader.numTexCoordSets + 4);
		case TCGEN_IDENTITY:
			return vec2(0.0);
		case TCGEN_VECTOR:
			return vec2(
				dot(v.modelPosition, bundle.tcGenVector0),
				dot(v.modelPosition, bundle.tcGenVector1)
			);
		case TCGEN_ENVIRONMENT_MAPPED: {
			const vec3 V = normalize(v.worldPosition - view.origin);
			const vec3 reflected = reflect(V, v.worldNormal);
			return vec2(reflected.y, -reflected.z) * 0.5 + vec2(0.5);
		}
		case TCGEN_FOG: // unused tcgen
		case TCGEN_BAD:
			return LoadVec2(draw.texCoord0Offset, v.id * shader.numTexCoordSets);
	}
}

vec2 ModifyTexCoords(vec2 tc, DrawParams draw, ViewParams view, Entity entity, Vertex v, TextureBundle bundle)
{
	for (uint i = 0; i < bundle.numTexMods; ++i) {
		const TexMod tm = LoadTexMod(bundle.texModBaseWordOffset, i);
		switch (tm.type) {
		case TMOD_NONE:
			i = bundle.numTexMods;
			break;
		case TMOD_TURBULENT: {
			const float now = fract(tm.wave.phase + draw.shaderTime * tm.wave.frequency) * 2.0 * PI;
			tc += sin(vec2(v.modelPosition.x + v.modelPosition.z, v.modelPosition.y) * (PI / 512.0) + now) * tm.wave.amplitude;
			break;
		}
		case TMOD_ENTITY_TRANSLATE: {
			tc += fract(entity.shaderTexCoord * draw.shaderTime);
			break;
		}
		case TMOD_SCROLL:
			tc += fract(tm.transform[2] * draw.shaderTime);
			break;
		case TMOD_TRANSFORM:
			tc = tm.transform * vec3(tc, 1.0);
			break;
		case TMOD_SCALE:
			tc *= tm.transform[2].xy;  // scale is put into last column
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
			tc = m * vec3(tc, 1.0);
			break;
		}
		case TMOD_STRETCH: {
			const float scale = 1.0 / EvalWaveForm(tm.wave, draw.shaderTime, view.time);
			tc = (tc - 0.5) * scale + 0.5;
			break;
		}
		default:
			break;
		}
	}

	return tc;
}

vec4 CalcTexCoords(
	DrawParams draw,
	ViewParams view,
	Entity entity,
	Q3Shader shader,
	Q3ShaderStage stage,
	Vertex v)
{
	const bool isMultitexture = bitfieldExtract(stage.packedTcGenModData, 0, 1) != 0;
	const TextureBundle bundle0 = LoadTextureBundle(stage, 0);

	vec4 tc = vec4(0.0);

	tc.st = GenTexCoordsForBundle(bundle0, draw, view, shader, v);
	tc.st = ModifyTexCoords(tc.st, draw, view, entity, v, bundle0);

	if (isMultitexture) {
		const TextureBundle bundle1 = LoadTextureBundle(stage, 1);

		tc.pq = GenTexCoordsForBundle(bundle1, draw, view, shader, v);
		tc.pq = ModifyTexCoords(tc.pq, draw, view, entity, v, bundle1);
	}

	return tc;
}

void DeformVertex(
	inout vec3 position,
	inout vec3 normal,
	vec2 texcoord,
	DrawParams draw,
	Q3Shader shader,
	ViewParams view)
{
	for (uint i = 0; i < shader.numVertexDeforms; ++i) {
		const VertexDeform d = LoadVertexDeform(shader.vertexDeformWordOffset, i);
		switch (d.type) {
		default:
		case DEFORM_NONE:
			break;
		case DEFORM_BULGE: {
			const float now = view.time * d.bulgeSpeed * 0.001;
			const float scale = (d.bulgeSpeed == 0.0f && d.bulgeWidth == 0.0f)
				? d.bulgeHeight
				: sin(texcoord.x * d.bulgeWidth + now) * d.bulgeHeight;

			position += normal * scale;
			break;
		}
		case DEFORM_MOVE: {
			position += d.moveVector * CalcWaveFunc(d.wave, draw.shaderTime);
			position.z += 30.0;
			break;
		}
		case DEFORM_WAVE: {
			if (d.wave.frequency == 0.0) {
				position += normal * EvalWaveForm(d.wave, draw.shaderTime, view.time);
			} else {
				const float offset = (position.x + position.y + position.z) * d.spread;

				WaveForm wave = d.wave;
				wave.phase += offset;

				position += normal * CalcWaveFunc(wave, draw.shaderTime);
			}
			break;
		}
		}
	}
}

Vertex MakeVertex(uint id, vec3 modelPosition, vec3 modelNormal, vec4 color, Entity entity)
{
	Vertex v;
	v.id = id;
	v.color = color;
	v.modelPosition = modelPosition;
	v.worldPosition = (entity.modelMatrix * vec4(modelPosition, 1.0)).xyz;
	v.worldNormal = DirectionToWorld(entity.modelMatrix, modelNormal);
	return v;
}

float LightFalloff(float x)
{
	// x = distance to light / light radius
	//
	// This mimics the original dlight texture, but now it's
	// a smooth falloff instead of being pixellated (and it
	// saves us having to read from a texture).
	const float t = clamp((1.03012 - x) / (1.03012 - 0.20788), 0.0, 1.0);
	return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

vec3 CalcDisintegrateDeform(Vertex v, vec3 modelNormal, DrawParams draw, Entity entity, ViewParams view)
{
	if (IsShadowDraw(draw) || !HasRenderFx(entity, RF_DISINTEGRATE2)) {
		return vec3(0.0);
	}

	const float d = DisintegrateDistanceSq(entity, v);
	const float thresholdSq = DisintegrateThresholdSq(view, entity);

	if (d < thresholdSq) {
		return modelNormal * vec3(2.0, 2.0, 0.5);
	} else if (d < (thresholdSq + 50)) {
		return vec3(modelNormal.xy, 0.0);
	}

	return vec3(0.0);
}

void main()
{
	const uint drawIndex = uint(gl_BaseInstance);
	const DrawParams draw = drawParams[drawIndex];
	const ViewParams view = LoadViewParams(draw.viewParamsOffset);
	const Entity entity = entities[draw.entityIndex];

	const uint id = uint(gl_VertexID);
	const vec4 color = UnpackColor(dwords[draw.colorOffset + id * draw.colorStride]);
	vec3 position = LoadVec3(draw.positionOffset, id);

#if defined(PASS_SHADER_STAGES)
	const uint shaderIndex = bitfieldExtract(draw.shaderAndStageIndex, 4, 28);
	const Q3Shader shader = shaders[shaderIndex];

	const uint firstStageIndex = bitfieldExtract(shader.stagePackedData, 4, 28);
	const uint stageIndex = bitfieldExtract(draw.shaderAndStageIndex, 0, 4);
	const Q3ShaderStage stage = shaderStages[firstStageIndex + stageIndex];

	const vec2 texcoord = LoadVec2(draw.texCoord0Offset, id * shader.numTexCoordSets);

	vec3 normal = LoadVec3(draw.normalOffset, id);
	DeformVertex(position, normal, texcoord, draw, shader, view);

	Vertex vertex = MakeVertex(id, position, normal, color, entity);

	out_Color = CalcColor(draw, view, entity, shader, stage, vertex);

	// This is unfortunate that this can't go in DeformVertex. The
	// disintegration colors depend on the positions before this deform.
	position += CalcDisintegratedDeform(vertex, normal, draw, entity, view);
	vertex = MakeVertex(id, position, normal, color, entity);

	const vec4 texCoords = CalcTexCoords(draw, view, entity, shader, stage, vertex);
	out_TexCoord0 = texCoords.st;
	out_TexCoord1 = texCoords.pq;
#else
	out_Color = color;
	out_TexCoord0 = LoadVec2(draw.texCoord0Offset, id);
	out_TexCoord1 = LoadVec2(draw.texCoord1Offset, id);
#endif

	const vec4 eyePos = ModelToViewSpace(view, entity.modelMatrix, position);
	gl_Position = view.projection * eyePos;
	gl_ClipDistance[0] = dot(view.clipPlane, eyePos);	// portal plane, used while GL_CLIP_DISTANCE0 is on

	out_FogDepth = abs(eyePos.z);
	out_DrawIndex = drawIndex;
}
