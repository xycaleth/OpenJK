// Per-shader and per-stage data in the static buffer, written by UploadGPUShaderData

layout(binding = 2) uniform sampler2D u_shaderTextures[16];

struct Q3Shader
{
	// hi 28 bits = index into shaderStages[], lo 4 bits = num stages
	uint stagePackedData;
};

layout(std430, binding = 6) readonly buffer ShaderDataBuffer
{
	Q3Shader shaders[];
};

struct Q3ShaderStage
{
	uint packedConstantColor;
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