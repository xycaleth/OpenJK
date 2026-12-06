#version 460 core

#include "ring.glsl"

// stencilVolumeParams_t in tr_shadows.cpp: 16 bytes, so the array stride matches its size.
struct StencilVolumeParams
{
	uint viewParamsOffset;		// ViewParams in dwords[]
	uint entityParamsOffset;	// EntityParams in dwords[]
	uint positionOffset;
	uint pad;
};

layout(std430, binding = 5) readonly buffer StencilVolumeParamsBuffer
{
	StencilVolumeParams stencilVolumeParams[];
};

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

void main()
{
	const StencilVolumeParams draw = stencilVolumeParams[gl_BaseInstance];

	uint v = uint(gl_VertexID);
	vec3 position = LoadVec3(draw.positionOffset, v);
	ViewParams view = LoadViewParams(draw.viewParamsOffset);

	gl_Position = view.projection * LoadModelView(draw.entityParamsOffset) * vec4(position, 1.0);
}
