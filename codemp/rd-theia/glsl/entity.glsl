struct Entity
{
	mat4 modelMatrix;

	uint shaderRgba;
	uint renderfx;

	// To be calculated at runtime in the future
	uint ambientLight;
	uint directionalLight;

	// xyz = direction, w = 1 for models
	vec4 lightDirection;

	vec2 shaderTexCoord;

	uint pad0[2];

	vec3 oldorigin;
	float endTime;
};

bool HasRenderFx(Entity entity, uint renderfx)
{
	return (entity.renderfx & renderfx) != 0;
}

layout(std430, binding = 8) readonly buffer EntityData
{
	Entity entities[];
};
