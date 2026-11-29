// Shared prelude, included by every rd-theia program.
// Binding layout (UBO/SSBO/texture units) lands here with the layout header task.

#include "ring.glsl"

layout(std430, binding = 0) readonly buffer DrawParams
{
	uint u_ViewParamsOffset;	// ViewParams in dwords[]
	uint u_EntityParamsOffset;	// EntityParams in dwords[]
	uint u_MultitextureEnv;
	uint u_PositionOffset;
	uint u_TexCoord0Offset;
	uint u_TexCoord1Offset;
	uint u_ColorOffset;
	uint u_ColorStride;

	// GL fog (fogState_t in tr_local.h)
	uint u_FogMode;
	uint u_FogIndex;
	uint u_FogColorOverride;
	float u_FogStart;
	float u_FogEnd;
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

ViewParams LoadViewParams()
{
	ViewParams view;
	view.projection = LoadMat4(u_ViewParamsOffset);
	view.clipPlane = LoadVec4(u_ViewParamsOffset + 16u, 0);
	return view;
}

// EntityParams (gpuEntityParams_t in tr_local.h): mat4 modelView at word 0.
mat4 LoadModelView()
{
	return LoadMat4(u_EntityParamsOffset);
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
