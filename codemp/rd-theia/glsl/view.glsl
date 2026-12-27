#include "ring.glsl"

// ViewParams (gpuViewParams_t in tr_local.h)
struct ViewParams
{
	mat4 projection;
	mat4 viewMatrix;
	vec4 clipPlane;
	vec3 origin; // world space
	int time; // milliseconds
	float identityLight;
	uint dlightsWordOffset;
	uint lightStylesWordOffset;
};

// size = 7 words
#define LIGHT_WORD_SIZE 7
#define MAX_LIGHTS 32
struct Light
{
	vec3 position;
	vec3 color;
	float radius;
};

ViewParams LoadViewParams(uint offset)
{
	ViewParams view;
	view.projection = LoadMat4(offset);
	view.viewMatrix = LoadMat4(offset + 16u);
	view.clipPlane = LoadVec4(offset + 32u, 0);
	view.origin = LoadVec3(offset + 36u, 0);
	view.time = int(dwords[offset + 39u]);
	view.identityLight = uintBitsToFloat(dwords[offset + 40u]);
	view.dlightsWordOffset = dwords[offset + 41u];
	view.lightStylesWordOffset = dwords[offset + 42u];
	return view;
}

Light LoadLight(ViewParams view, uint index)
{
	const uint baseOffset = view.dlightsWordOffset + index*7;

	Light light;
	light.position = LoadVec3(baseOffset, 0);
	light.color = LoadVec3(baseOffset + 3, 0);
	light.radius = uintBitsToFloat(dwords[baseOffset + 6]);
	return light;
}

vec3 GetLookDirection(ViewParams view)
{
	return -vec3(view.viewMatrix[0].z, view.viewMatrix[1].z, view.viewMatrix[2].z);
}

vec4 ModelToViewSpace(ViewParams view, mat4 modelMatrix, vec3 position)
{
	return (view.viewMatrix * modelMatrix) * vec4(position, 1.0);
}

// The inverse transpose keeps normals perpendicular to the surface when a model is scaled
// differently per axis. Also right for Entity.lightDirection: the CPU takes it to model space with the transpose.
vec3 DirectionToWorld(mat4 modelMatrix, vec3 direction)
{
	const vec3 world = transpose(inverse(mat3(modelMatrix))) * direction;

	// Not normalize(), so zero stays zero: some surfaces have no normal, and unlit entities no light direction.
	return world * inversesqrt(max(dot(world, world), 1e-12));
}
