// Shared prelude, included by every rd-theia program.
// Binding layout (UBO/SSBO/texture units) lands here with the layout header task.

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

layout(std430, binding = 1) readonly buffer RingBuffer
{
	uint dwords[];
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

vec4 UnpackColor(uint packedColor)
{
	return unpackUnorm4x8(packedColor);
}

vec2 LoadVec2(uint wordOffset, uint index)
{
	return uintBitsToFloat(
		uvec2(
			dwords[wordOffset + index*2],
			dwords[wordOffset + index*2 + 1]));
}

vec3 LoadVec3(uint wordOffset, uint index)
{
	// Intentionally have a stride of 4 words because we use a stride of 16 bytes
	return uintBitsToFloat(
		uvec3(
			dwords[wordOffset + index*4],
			dwords[wordOffset + index*4 + 1],
			dwords[wordOffset + index*4 + 2]));
}

vec4 LoadVec4(uint wordOffset, uint index)
{
	return uintBitsToFloat(
		uvec4(
			dwords[wordOffset + index*4],
			dwords[wordOffset + index*4 + 1],
			dwords[wordOffset + index*4 + 2],
			dwords[wordOffset + index*4 + 3]));
}

// Column-major, like the C++ side.
mat4 LoadMat4(uint wordOffset)
{
	return mat4(
		LoadVec4(wordOffset, 0),
		LoadVec4(wordOffset, 1),
		LoadVec4(wordOffset, 2),
		LoadVec4(wordOffset, 3));
}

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

#define TEXENV_NONE     0
#define TEXENV_ADD      0x0104
#define TEXENV_REPLACE  0x1E01
#define TEXENV_MODULATE 0x2100
#define FOG_NONE   0
#define FOG_EXP2   1
#define FOG_LINEAR 2

#define FOG_COLOR_OVERRIDE_NONE  0
#define FOG_COLOR_OVERRIDE_BLACK 1
#define FOG_COLOR_OVERRIDE_WHITE 2
