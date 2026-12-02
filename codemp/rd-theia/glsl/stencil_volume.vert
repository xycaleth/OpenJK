#version 460 core

#include "ring.glsl"

layout(std430, binding = 0) readonly buffer DrawParams
{
	uint u_ViewParamsOffset;	// ViewParams in dwords[]
	uint u_EntityParamsOffset;	// EntityParams in dwords[]
	
	uint u_PositionOffset;
};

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

void main()
{
	uint v = uint(gl_VertexID);
	vec3 position = LoadVec3(u_PositionOffset, v);
	ViewParams view = LoadViewParams();

	gl_Position = view.projection * LoadModelView() * vec4(position, 1.0);
}
