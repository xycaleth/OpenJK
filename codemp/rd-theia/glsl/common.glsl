// Shared prelude, included by every rd-theia program.
// Binding layout (UBO/SSBO/texture units) lands here with the layout header task.

#include "ring.glsl"
#include "view.glsl"

struct DrawParams
{
	uint viewParamsOffset; // ViewParams in dwords[]
	uint entityIndex; // index into entities[]
	uint dataBits;
	uint positionOffset;
	uint normalOffset;
	uint texCoordsOffset;
	uint colorOffset;
	uint colorStride;

	// GL fog (fogState_t in tr_local.h)
	uint fogMode;
	uint fogIndex;
	uint fogColorOverride;
	float fogStart;
	float fogEnd;

	uint shaderAndStageIndex;

	float shaderTime; // seconds, from tess.shaderTime

	uint dlightBits;

	float g2SurfaceFade;
};

layout(std430, binding = 5) readonly buffer DrawParamsBuffer
{
	DrawParams drawParams[];
};

struct WorldFog
{
	vec3 color;
	float density;
	vec4 surface;
	float depthForOpaque;
	uint pad[3];
};

layout(std430, binding = 2) readonly buffer WorldFogs
{
	WorldFog fogs[];
};

bool IsShadowDraw(DrawParams draw)
{
	return bitfieldExtract(draw.dataBits, 2, 1) != 0;
}

bool IsDistortionDraw(DrawParams draw)
{
	return bitfieldExtract(draw.dataBits, 3, 1) != 0;
}

bool IsG2SurfaceFadingOut(DrawParams draw)
{
	return bitfieldExtract(draw.dataBits, 4, 1) != 0;
}

bool IsGlowDraw(DrawParams draw)
{
	return bitfieldExtract(draw.dataBits, 5, 1) != 0;
}

float SignedDistanceToPlane(vec3 point, vec4 plane)
{
	return dot(point, plane.xyz) - plane.w;
}

float CalcFogFactor(WorldFog fog, vec3 viewOrigin, vec3 worldPosition, float viewDepth)
{
	// Positive is inside the fog
	const float cameraDist = SignedDistanceToPlane(viewOrigin, fog.surface);
	const float vertexDist = SignedDistanceToPlane(worldPosition, fog.surface);
	const bool vertexOutsideFog = vertexDist < -0.001;

	float fractionInFog;
	if (cameraDist < 0.0) {
		fractionInFog = vertexOutsideFog ? 0.0 : vertexDist / (vertexDist - cameraDist);
	} else {
		fractionInFog = vertexOutsideFog ? 0.0 : 1.0;
	}

	return sqrt(clamp(viewDepth * fractionInFog / fog.depthForOpaque, 0.0, 1.0));
}

// texEnv_t in tr_local.h
#define TEX_ENV_NONE     0
#define TEX_ENV_MODULATE 1
#define TEX_ENV_ADD      2
#define TEX_ENV_REPLACE  3
#define FOG_NONE   0
#define FOG_EXP2   1
#define FOG_LINEAR 2

#define FOG_COLOR_OVERRIDE_NONE  0
#define FOG_COLOR_OVERRIDE_BLACK 1
#define FOG_COLOR_OVERRIDE_WHITE 2

#define GLS_SRCBLEND_ZERO						0x00000001
#define GLS_SRCBLEND_ONE						0x00000002
#define GLS_SRCBLEND_DST_COLOR					0x00000003
#define GLS_SRCBLEND_ONE_MINUS_DST_COLOR		0x00000004
#define GLS_SRCBLEND_SRC_ALPHA					0x00000005
#define GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA		0x00000006
#define GLS_SRCBLEND_DST_ALPHA					0x00000007
#define GLS_SRCBLEND_ONE_MINUS_DST_ALPHA		0x00000008
#define GLS_SRCBLEND_ALPHA_SATURATE				0x00000009

#define GLS_DSTBLEND_ZERO						0x00000010
#define GLS_DSTBLEND_ONE						0x00000020
#define GLS_DSTBLEND_SRC_COLOR					0x00000030
#define GLS_DSTBLEND_ONE_MINUS_SRC_COLOR		0x00000040
#define GLS_DSTBLEND_SRC_ALPHA					0x00000050
#define GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA		0x00000060
#define GLS_DSTBLEND_DST_ALPHA					0x00000070
#define GLS_DSTBLEND_ONE_MINUS_DST_ALPHA		0x00000080

#define CGEN_BAD						0
#define CGEN_IDENTITY_LIGHTING			1
#define CGEN_IDENTITY					2
#define CGEN_ENTITY						3
#define CGEN_ONE_MINUS_ENTITY			4
#define CGEN_EXACT_VERTEX				5
#define CGEN_VERTEX						6
#define CGEN_ONE_MINUS_VERTEX			7
#define CGEN_WAVEFORM					8
#define CGEN_LIGHTING_DIFFUSE			9
#define CGEN_LIGHTING_DIFFUSE_ENTITY	10
#define CGEN_FOG						11
#define CGEN_CONST						12
#define CGEN_LIGHTMAPSTYLE				13

#define AGEN_IDENTITY					0
#define AGEN_SKIP						1
#define AGEN_ENTITY						2
#define AGEN_ONE_MINUS_ENTITY			3
#define AGEN_VERTEX						4
#define AGEN_ONE_MINUS_VERTEX			5
#define AGEN_LIGHTING_SPECULAR			6
#define AGEN_WAVEFORM					7
#define AGEN_PORTAL						8
#define AGEN_BLEND						9
#define AGEN_CONST						10
#define AGEN_DOT						11
#define AGEN_ONE_MINUS_DOT				12

#define RF_MINLIGHT			0x00001
#define RF_THIRD_PERSON		0x00002
#define RF_FIRST_PERSON		0x00004
#define RF_DEPTHHACK		0x00008
#define RF_NODEPTH			0x00010
#define RF_VOLUMETRIC		0x00020
#define RF_NOSHADOW			0x00040
#define RF_LIGHTING_ORIGIN	0x00080
#define RF_SHADOW_PLANE		0x00100
#define RF_WRAP_FRAMES		0x00200
#define RF_FORCE_ENT_ALPHA	0x00400
#define RF_RGB_TINT			0x00800
#define RF_SHADOW_ONLY		0x01000
#define RF_DISTORTION		0x02000
#define RF_FORKED			0x04000
#define RF_TAPERED			0x08000
#define RF_GROW				0x10000
#define RF_DISINTEGRATE1	0x20000
#define RF_DISINTEGRATE2	0x40000
#define RF_SETANIMINDEX		0x80000
#define RF_ALPHA_DEPTH		0x100000
#define RF_FORCEPOST		0x200000
