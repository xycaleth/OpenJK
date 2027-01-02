#version 460 core

#include "common.glsl"
#include "entity.glsl"
#include "q3shader.glsl"

layout(location = 0) out vec4 out_TexCoords[8];
layout(location = 8) out vec4 out_Colors[8];
layout(location = 16) out float out_FogDepth;
layout(location = 17) flat out uint out_DrawIndex;
layout(location = 18) out vec3 out_Position;
layout(location = 19) out vec3 out_Normal;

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

struct DrawContext
{
	DrawParams draw;
	ViewParams view;
	Entity entity;
	Q3Shader shader;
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

uint GetRgbGen(Q3ShaderStage stage, Entity entity)
{
	return HasRenderFx(entity, RF_RGB_TINT)
		? CGEN_ENTITY
		: bitfieldExtract(stage.colorGen, 0, 4);
}

vec4 CalcRgbGen(DrawContext ctx, Q3ShaderStage stage, Vertex v)
{
	const vec4 shaderRgba = unpackUnorm4x8(ctx.entity.shaderRgba);
	const vec4 stageConstantColor = unpackUnorm4x8(stage.packedConstantColor);

	vec4 color = vec4(0.0);
	switch (GetRgbGen(stage, ctx.entity)) {
	case CGEN_IDENTITY:
		color = vec4(1.0);
		break;
	case CGEN_BAD:
	case CGEN_IDENTITY_LIGHTING:
		color = vec4(ctx.view.identityLight);
		break;
	case CGEN_VERTEX:
		color = vec4(v.color.rgb * ctx.view.identityLight, v.color.a);
		break;
	case CGEN_EXACT_VERTEX:
		color = v.color;
		break;
	case CGEN_ONE_MINUS_VERTEX:
		color.rgb = (vec3(1.0) - v.color.rgb) * ctx.view.identityLight;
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
		const float NL = max(0.0, dot(v.worldNormal, DirectionToWorld(ctx.entity.modelMatrix, ctx.entity.lightDirection.xyz)));
		const vec4 ambientLight = unpackUnorm4x8(ctx.entity.ambientLight);
		const vec3 directionalLight = unpackUnorm4x8(ctx.entity.directionalLight).rgb;

		const float alpha = NL > 0.0 ? 1.0 : ambientLight.a;
		color = vec4(min(vec3(1.0), ambientLight.rgb + NL*directionalLight), alpha);
		break;
	}
	case CGEN_LIGHTING_DIFFUSE_ENTITY: {
		const float NL = max(0.0, dot(v.worldNormal, DirectionToWorld(ctx.entity.modelMatrix, ctx.entity.lightDirection.xyz)));
		const vec3 ambientLight = unpackUnorm4x8(ctx.entity.ambientLight).rgb;
		const vec3 directionalLight = unpackUnorm4x8(ctx.entity.directionalLight).rgb;

		color = vec4(min(vec3(1.0), ambientLight + NL*directionalLight), shaderRgba.a);
		color.rgb *= shaderRgba.rgb;
		break;
	}
	case CGEN_WAVEFORM: {
		const WaveForm wf = LoadWaveFormFromStaticBuffer(stage.rgbWaveWordOffset);
		const float f = clamp(EvalWaveForm(wf, ctx.draw.shaderTime, ctx.view.time) * ctx.view.identityLight, 0.0, 1.0);

		color = vec4(vec3(f), 1.0);
		break;
	}
	case CGEN_LIGHTMAPSTYLE:
		color = unpackUnorm4x8(dwords[ctx.view.lightStylesWordOffset + stage.lightmapStyle]);
		break;
	default:
	case CGEN_FOG: // unused
		break;
	}

	return color;
}

// Some rgbGens set alpha too, and some alphaGens keep it: 'alpha' is what the rgbGen left.
float CalcAlphaGen(float alpha, DrawContext ctx, Q3ShaderStage stage, Vertex v)
{
	const vec4 shaderRgba = unpackUnorm4x8(ctx.entity.shaderRgba);
	const vec4 stageConstantColor = unpackUnorm4x8(stage.packedConstantColor);
	const uint alphaGen = bitfieldExtract(stage.colorGen, 4, 4);
	const uint rgbGen = GetRgbGen(stage, ctx.entity);

	switch (alphaGen) {
	default:
	case AGEN_BLEND: // unused
	case AGEN_SKIP:
		break;
	case AGEN_IDENTITY:
		if (rgbGen != CGEN_VERTEX || ctx.view.identityLight != 1.0) {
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
		alpha = clamp(distance(v.worldPosition, ctx.view.origin) / ctx.shader.portalRange, 0.0, 1.0);
		break;
	case AGEN_WAVEFORM: {
		const WaveForm wf = LoadWaveFormFromStaticBuffer(stage.alphaWaveWordOffset);
		alpha = clamp(EvalWaveForm(wf, ctx.draw.shaderTime, ctx.view.time), 0.0, 1.0);
		break;
	}
	case AGEN_LIGHTING_SPECULAR:
		const vec3 lightDir = ctx.entity.lightDirection.w == 1.0f
			? DirectionToWorld(ctx.entity.modelMatrix, ctx.entity.lightDirection.xyz)
			: normalize(vec3(-960.0, 1980.0, 96.0) - v.worldPosition);

		const vec3 R = reflect(lightDir, v.worldNormal);
		const vec3 V = normalize(v.worldPosition - ctx.view.origin);
		const float l = max(dot(R, V), 0.0);
		alpha = min(l * l * l * l, 1.0);
		break;
	}

	return alpha;
}

vec4 AdjustColorForFog(vec4 color, DrawContext ctx, Q3ShaderStage stage, Vertex v)
{
	const uint adjustColorsForFog = bitfieldExtract(stage.colorGen, 8, 2);

	if (ctx.draw.fogIndex <= 0 || adjustColorsForFog == ACFF_NONE) {
		return color;
	}

	const vec4 eyePos = ModelToViewSpace(ctx.view, ctx.entity.modelMatrix, v.modelPosition);
	const float fogFactor = 1.0 - CalcFogFactor(fogs[ctx.draw.fogIndex], ctx.view.origin, v.worldPosition, -eyePos.z);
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

vec4 CalcStageColor(DrawContext ctx, Q3ShaderStage stage, Vertex v)
{
	vec4 color = CalcRgbGen(ctx, stage, v);
	color.a = CalcAlphaGen(color.a, ctx, stage, v);
	return color;
}

vec4 CalcColor(DrawContext ctx, Q3ShaderStage stage, Vertex v)
{
	if (IsDistortionDraw(ctx.draw)) {
		// Distortion draws have color mask disabled so no point calculating the color.
		return vec4(0.0);
	}

	const bool canDisintegrate = !IsShadowDraw(ctx.draw);

	vec4 color;
	if (HasRenderFx(ctx.entity, RF_VOLUMETRIC)) {
		color = CalcVolumetricColor(ctx.view, ctx.entity, v);
	} else if (canDisintegrate && HasRenderFx(ctx.entity, RF_DISINTEGRATE1)) {
		color = CalcDisintegrateBodyColor(ctx.view, ctx.entity, v);
	} else if (canDisintegrate && HasRenderFx(ctx.entity, RF_DISINTEGRATE2)) {
		color = CalcDisintegrateGlowColor(ctx.view, ctx.entity, v);
	} else {
		color = CalcStageColor(ctx, stage, v);
	}

	if (IsG2SurfaceFadingOut(ctx.draw)) {
		color = vec4(
			min(color.rgb, vec3(ctx.draw.g2SurfaceFade)),
			ctx.draw.g2SurfaceFade
		);
	} else {
		color = AdjustColorForFog(color, ctx, stage, v);
	}

	if (HasRenderFx(ctx.entity, RF_FORCE_ENT_ALPHA)) {
		// This is a bit dumb that we just override any alpha color, even if the alpha
		// was adjusted for fog or it was overriden for a fading G2 surface, but this is
		// how vanilla did it.
		color.a = unpackUnorm4x8(ctx.entity.shaderRgba).a;
	}

	return color;
}

vec2 GenTexCoordsForBundle(TextureBundle bundle, DrawContext ctx, Vertex v)
{
	switch (bundle.tcGen) {
		case TCGEN_TEXTURE:
			return LoadTexCoord(ctx.draw.texCoordsOffset, ctx.shader.numTexCoordSets, v.id, 0);
		case TCGEN_LIGHTMAP:
			return LoadTexCoord(ctx.draw.texCoordsOffset, ctx.shader.numTexCoordSets, v.id, 1);
		case TCGEN_LIGHTMAP1:
			return LoadTexCoord(ctx.draw.texCoordsOffset, ctx.shader.numTexCoordSets, v.id, 2);
		case TCGEN_LIGHTMAP2:
			return LoadTexCoord(ctx.draw.texCoordsOffset, ctx.shader.numTexCoordSets, v.id, 3);
		case TCGEN_LIGHTMAP3:
			return LoadTexCoord(ctx.draw.texCoordsOffset, ctx.shader.numTexCoordSets, v.id, 4);
		case TCGEN_IDENTITY:
			return vec2(0.0);
		case TCGEN_VECTOR:
			return vec2(
				dot(v.modelPosition, bundle.tcGenVector0),
				dot(v.modelPosition, bundle.tcGenVector1)
			);
		case TCGEN_ENVIRONMENT_MAPPED: {
			const vec3 V = normalize(v.worldPosition - ctx.view.origin);
			const vec3 reflected = reflect(V, v.worldNormal);
			return vec2(reflected.y, -reflected.z) * 0.5 + vec2(0.5);
		}
		case TCGEN_FOG: // unused tcgen
		case TCGEN_BAD:
			return LoadTexCoord(ctx.draw.texCoordsOffset, ctx.shader.numTexCoordSets, v.id, 0);
	}
}

vec2 ModifyTexCoords(vec2 tc, TextureBundle bundle, DrawContext ctx, Vertex v)
{
	for (uint i = 0; i < bundle.numTexMods; ++i) {
		const TexMod tm = LoadTexMod(bundle.texModBaseWordOffset, i);
		switch (tm.type) {
		case TMOD_NONE:
			i = bundle.numTexMods;
			break;
		case TMOD_TURBULENT: {
			const float now = fract(tm.wave.phase + ctx.draw.shaderTime * tm.wave.frequency) * 2.0 * PI;
			tc += sin(vec2(v.modelPosition.x + v.modelPosition.z, v.modelPosition.y) * (PI / 512.0) + now) * tm.wave.amplitude;
			break;
		}
		case TMOD_ENTITY_TRANSLATE: {
			tc += fract(ctx.entity.shaderTexCoord * ctx.draw.shaderTime);
			break;
		}
		case TMOD_SCROLL:
			tc += fract(tm.transform[2] * ctx.draw.shaderTime);
			break;
		case TMOD_TRANSFORM:
			tc = tm.transform * vec3(tc, 1.0);
			break;
		case TMOD_SCALE:
			tc *= tm.transform[2].xy;  // scale is put into last column
			break;
		case TMOD_ROTATE: {
			const float degreesPerSec = tm.transform[2][0];
			const float angle = radians(-degreesPerSec * ctx.draw.shaderTime);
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
			const float scale = 1.0 / EvalWaveForm(tm.wave, ctx.draw.shaderTime, ctx.view.time);
			tc = (tc - 0.5) * scale + 0.5;
			break;
		}
		default:
			break;
		}
	}

	return tc;
}

vec4 CalcTexCoords(DrawContext ctx, Q3ShaderStage stage, Vertex v)
{
	const bool isMultitexture = bitfieldExtract(stage.packedTcGenModData, 0, 1) != 0;
	const TextureBundle bundle0 = LoadTextureBundle(stage, 0);

	vec4 tc = vec4(0.0);

	tc.st = GenTexCoordsForBundle(bundle0, ctx, v);
	tc.st = ModifyTexCoords(tc.st, bundle0, ctx, v);

	if (isMultitexture) {
		const TextureBundle bundle1 = LoadTextureBundle(stage, 1);

		tc.pq = GenTexCoordsForBundle(bundle1, ctx, v);
		tc.pq = ModifyTexCoords(tc.pq, bundle1, ctx, v);
	}

	return tc;
}

void DeformVertex(
	inout vec3 position,
	inout vec3 normal,
	vec2 texcoord,
	Q3Shader shader,
	float shaderTime,
	int viewTime)
{
	for (uint i = 0; i < shader.numVertexDeforms; ++i) {
		const VertexDeform d = LoadVertexDeform(shader.vertexDeformWordOffset, i);
		switch (d.type) {
		default:
		case DEFORM_NONE:
			break;
		case DEFORM_BULGE: {
			const float now = viewTime * d.bulgeSpeed * 0.001;
			const float scale = (d.bulgeSpeed == 0.0f && d.bulgeWidth == 0.0f)
				? d.bulgeHeight
				: sin(texcoord.x * d.bulgeWidth + now) * d.bulgeHeight;

			position += normal * scale;
			break;
		}
		case DEFORM_MOVE: {
			position += d.moveVector * CalcWaveFunc(d.wave, shaderTime);
			break;
		}
		case DEFORM_WAVE: {
			if (d.wave.frequency == 0.0) {
				position += normal * EvalWaveForm(d.wave, shaderTime, viewTime);
			} else {
				const float offset = (position.x + position.y + position.z) * d.spread;

				WaveForm wave = d.wave;
				wave.phase += offset;

				position += normal * CalcWaveFunc(wave, shaderTime);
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

#if defined(PASS_SHADER_STAGES) || defined(PASS_SHADER_STAGES_ALL) || defined(PASS_FOG) || defined(PASS_LIGHTING)
	const Q3Shader shader = LoadQ3Shader(draw);
	const DrawContext ctx = DrawContext(draw, view, entity, shader);

	const vec2 texcoord = LoadTexCoord(draw.texCoordsOffset, ctx.shader.numTexCoordSets, id, 0);
	vec3 normal = LoadVec3(draw.normalOffset, id);
	DeformVertex(position, normal, texcoord, ctx.shader, draw.shaderTime, view.time);

	Vertex vertex = MakeVertex(id, position, normal, color, entity);

 #if defined(PASS_SHADER_STAGES_ALL)
	const Q3ShaderStage stage = LoadQ3ShaderStage(shader, draw);
    const uint numStages = bitfieldExtract(shader.stagePackedData, 0, 4);
	for (int i = 0; i < numStages; ++i) {
		const Q3ShaderStage stage = LoadQ3ShaderStageByIndex(shader, i);
		if (stage.used == 0) continue;

		out_Colors[i] = CalcColor(ctx, stage, vertex);
	}
 #elif defined(PASS_SHADER_STAGES)
	const Q3ShaderStage stage = LoadQ3ShaderStage(shader, draw);
	out_Colors[0] = CalcColor(ctx, stage, vertex);
 #endif

	// This is unfortunate that this can't go in DeformVertex. The
	// disintegration colors depend on the positions before this deform.
	position += CalcDisintegrateDeform(vertex, normal, draw, entity, view);
	vertex = MakeVertex(id, position, normal, color, entity);

 #if defined(PASS_SHADER_STAGES_ALL)
    for (int i = 0; i < numStages; ++i) {
		const Q3ShaderStage stage = LoadQ3ShaderStageByIndex(shader, i);
		if (stage.used == 0) continue;

		out_TexCoords[i] = CalcTexCoords(ctx, stage, vertex);
	}
 #elif defined(PASS_SHADER_STAGES)
	out_TexCoords[0] = CalcTexCoords(ctx, stage, vertex);
 #else
	out_Position = vertex.worldPosition;

  #if defined(PASS_LIGHTING)
	out_Normal = vertex.worldNormal;

   #if !defined(PASS_LIGHTING_TRANSLUCENT)
	out_TexCoords[0].st = texcoord;
   #endif
  #endif
 #endif
#else
	out_Colors[0] = color;
	out_TexCoords[0].st = LoadTexCoord(draw.texCoordsOffset, 1, id, 0);
#endif

	const vec4 eyePos = ModelToViewSpace(view, entity.modelMatrix, position);
	gl_Position = view.projection * eyePos;
	gl_ClipDistance[0] = dot(view.clipPlane, eyePos);	// portal plane, used while GL_CLIP_DISTANCE0 is on

	out_FogDepth = -eyePos.z;
	out_DrawIndex = drawIndex;
}
