// Shared prelude, included by every rd-theia program.
// Binding layout (UBO/SSBO/texture units) lands here with the layout header task.

#include "ring.glsl"

// drawParams_t in tr_local.h: 64 bytes, so the array stride matches sizeof(drawParams_t).
struct DrawParams
{
	uint viewParamsOffset;		// ViewParams in dwords[]
	uint entityParamsOffset;	// EntityParams in dwords[]
	uint multitextureEnv;
	uint positionOffset;
	uint texCoord0Offset;
	uint texCoord1Offset;
	uint colorOffset;
	uint colorStride;

	// GL fog (fogState_t in tr_local.h)
	uint fogMode;
	uint fogIndex;
	uint fogColorOverride;
	float fogStart;
	float fogEnd;

	uint pad[3];
};

layout(std430, binding = 5) readonly buffer DrawParamsBuffer
{
	DrawParams drawParams[];
};

struct WorldFog
{
	vec3 color;
	float density;
};

layout(std430, binding = 2) readonly buffer WorldFogs
{
	WorldFog fogs[];
};

// ViewParams (gpuViewParams_t in tr_local.h)
struct ViewParams
{
	mat4 projection;
	vec4 clipPlane;
};

ViewParams LoadViewParams(uint offset)
{
	ViewParams view;
	view.projection = LoadMat4(offset);
	view.clipPlane = LoadVec4(offset + 16u, 0);
	return view;
}

// EntityParams (gpuEntityParams_t in tr_local.h): mat4 modelView at word 0.
mat4 LoadModelView(uint offset)
{
	return LoadMat4(offset);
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
