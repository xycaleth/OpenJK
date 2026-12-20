// Per-shader and per-stage data in the static buffer, written by UploadGPUShaderData

layout(binding = 2) uniform sampler2D u_shaderTextures[16];

struct Q3Shader
{
	// hi 28 bits = index into shaderStages[], lo 4 bits = num stages
	uint stagePackedData;

	uint numTexCoordSets;

	float portalRange;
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
	
	vec4 tc0GenVector0;
	vec4 tc0GenVector1;
	vec4 tc1GenVector0;
	vec4 tc1GenVector1;

	uint rgbWaveWordOffset;
	uint alphaWaveWordOffset;

	uint lightmapStyle;

	uint pad[1];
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

	// xyz = direction, w = 1 for models
	vec4 lightDirection;

	uint pad[8];
};

layout(std430, binding = 8) readonly buffer EntityData
{
	Entity entities[];
};

layout(std430, binding = 3) readonly buffer StaticBufferData
{
	uint staticDwords[];
};

struct WaveForm
{
	uint func;
	float base;
	float amplitude;
	float phase;
	float frequency;
};

WaveForm LoadWaveFormFromStaticBuffer(uint dwordOffset)
{
	WaveForm wf;
	wf.func = staticDwords[dwordOffset];
	wf.base = uintBitsToFloat(staticDwords[dwordOffset + 1]);
	wf.amplitude = uintBitsToFloat(staticDwords[dwordOffset + 2]);
	wf.phase = uintBitsToFloat(staticDwords[dwordOffset + 3]);
	wf.frequency = uintBitsToFloat(staticDwords[dwordOffset + 4]);
	return wf;
}
 
#define TCGEN_BAD 0
#define TCGEN_IDENTITY 1
#define TCGEN_LIGHTMAP 2
#define TCGEN_LIGHTMAP1 3
#define TCGEN_LIGHTMAP2 4
#define TCGEN_LIGHTMAP3 5
#define TCGEN_TEXTURE 6
#define TCGEN_ENVIRONMENT_MAPPED 7
#define TCGEN_FOG 8
#define TCGEN_VECTOR 9
 
#define TMOD_NONE 0
#define TMOD_TRANSFORM 1
#define TMOD_TURBULENT 2
#define TMOD_SCROLL 3
#define TMOD_SCALE 4
#define TMOD_STRETCH 5
#define TMOD_ROTATE 6
#define TMOD_ENTITY_TRANSLATE 7
 
#define GF_NONE				0
#define GF_SIN				1
#define GF_SQUARE			2
#define GF_TRIANGLE			3
#define GF_SAWTOOTH			4
#define GF_INVERSE_SAWTOOTH	5
#define GF_NOISE			6
#define GF_RAND				7