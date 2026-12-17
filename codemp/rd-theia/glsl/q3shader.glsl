// Per-shader and per-stage data in the static buffer, written by UploadGPUShaderData

layout(binding = 2) uniform sampler2D u_shaderTextures[16];

struct Q3Shader
{
	// hi 28 bits = index into shaderStages[], lo 4 bits = num stages
	uint stagePackedData;

	uint numTexCoordSets;
};

layout(std430, binding = 6) readonly buffer ShaderDataBuffer
{
	Q3Shader shaders[];
};

struct Q3ShaderStage
{
	uint packedConstantColor;

	// bit 0: on - multitexture; off - single texture
	// bit 1-4: tex0 tcgen
	// bit 5-8: tex1 tcgen
	uint packedTcGenData;

	// bit 0-1: tc 0 num tex mods
	// bit 2-3: tc 1 num tex mods
	// bit 4-6: tc 0 texmod 0
	// bit 7-9: tc 0 texmod 1
	// bit 11-13: tc 0 texmod 2
	// bit 14-16: tc 0 texmod 3
	// bit 17-19: tc 1 texmod 0
	// bit 20-22: tc 1 texmod 1
	// bit 23-25: tc 1 texmod 2
	// bit 27-29: tc 1 texmod 3
	uint packedTcModData;

	uint blendFunc; // (hi, lo) = (src, dst) blend funcs
};

layout(std430, binding = 7) readonly buffer ShaderStageDataBuffer
{
	Q3ShaderStage shaderStages[];
};

struct Entity
{
	mat4 modelViewMatrix;
	
	uint shaderRgba;
	uint renderfx;

	// To be calculated at runtime in the future
	uint ambientLight;
	uint directionalLight;
	vec4 lightDirection;

	uint pad[8];
};

layout(std430, binding = 8) readonly buffer EntityData
{
	Entity entities[];
};