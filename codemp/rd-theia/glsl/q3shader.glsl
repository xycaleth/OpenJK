// Per-shader and per-stage data in the static buffer, written by UploadGPUShaderData

layout(binding = 2) uniform sampler2D u_shaderTextures[16];

struct Q3Shader
{
	uint glslCapabilities;

	// hi 28 bits = index into shaderStages[], lo 4 bits = num stages
	uint stagePackedData;

	uint numTexCoordSets;

	float portalRange;

	uint numVertexDeforms;
	uint vertexDeformWordOffset;
};

layout(std430, binding = 6) readonly buffer ShaderDataBuffer
{
	Q3Shader shaders[];
};

struct Q3ShaderStage
{
	uint used;

	uint blendFunc;
	uint packedConstantColor;

	// bit 0: on - multitexture; off - single texture
	// bit 1-4: tex0 tcgen
	// bit 5-8: tex1 tcgen
	// bit 9-11: tex0 num tex mods;
	// bit 12-14: tex1 num tex mods;
	uint packedTcGenModData;

	vec4 tc0GenVector0;
	vec4 tc0GenVector1;
	vec4 tc1GenVector0;
	vec4 tc1GenVector1;

	uint tc0TexModBaseWordOffset;
	uint tc1TexModBaseWordOffset;

	// bits 0-15 - texture 0 handle
	// bits 16-31 - texture 1 handle
	uint textureHandles;

	uint rgbWaveWordOffset;
	uint alphaWaveWordOffset;

	uint lightmapStyle;

	// bits 0-3: rgbGen
	// bits 4-7: alphaGen
	// bits 8-9: adjust color for fog
	uint colorGen;

	uint pad0[1];
};

layout(std430, binding = 7) readonly buffer ShaderStageDataBuffer
{
	Q3ShaderStage shaderStages[];
};

Q3Shader LoadQ3Shader(DrawParams draw)
{
	const uint shaderIndex = bitfieldExtract(draw.shaderAndStageIndex, 4, 28);
	return shaders[shaderIndex];
}

Q3ShaderStage LoadQ3ShaderStageByIndex(Q3Shader shader, uint stageIndex)
{
	const uint firstStageIndex = bitfieldExtract(shader.stagePackedData, 4, 28);
	return shaderStages[firstStageIndex + stageIndex];
}

Q3ShaderStage LoadQ3ShaderStage(Q3Shader shader, DrawParams draw)
{
	const uint stageIndex = bitfieldExtract(draw.shaderAndStageIndex, 0, 4);
	return LoadQ3ShaderStageByIndex(shader, stageIndex);
}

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

struct TexMod
{
	uint type;
	WaveForm wave;
	mat3x2 transform;
};

TexMod LoadTexMod(uint baseWordOffset, uint index)
{
	// texmod is 12 words in size
	const uint wordOffset = baseWordOffset + 12 * index;

	TexMod tm;
	tm.type = staticDwords[wordOffset];
	tm.wave = LoadWaveFormFromStaticBuffer(wordOffset + 1);
	tm.transform = mat3x2(
		uintBitsToFloat(uvec2(staticDwords[wordOffset + 6], staticDwords[wordOffset + 7])),
		uintBitsToFloat(uvec2(staticDwords[wordOffset + 8], staticDwords[wordOffset + 9])),
		uintBitsToFloat(uvec2(staticDwords[wordOffset + 10], staticDwords[wordOffset + 11]))
	);
	return tm;
}

struct TextureBundle
{
	uint tcGen;
	vec3 tcGenVector0;
	vec3 tcGenVector1;
	uint numTexMods;
	uint texModBaseWordOffset;
};

TextureBundle LoadTextureBundle(Q3ShaderStage stage, uint index)
{
	const int i = int(index);

	TextureBundle bundle;

	bundle.tcGen = bitfieldExtract(stage.packedTcGenModData, 1 + i*4, 4);
	bundle.numTexMods = bitfieldExtract(stage.packedTcGenModData, 9 + i*3, 3);

	if (index == 0) {
		bundle.tcGenVector0 = stage.tc0GenVector0.xyz;
		bundle.tcGenVector1 = stage.tc0GenVector1.xyz;
		bundle.texModBaseWordOffset = stage.tc0TexModBaseWordOffset;
	} else {
		bundle.tcGenVector0 = stage.tc1GenVector0.xyz;
		bundle.tcGenVector1 = stage.tc1GenVector1.xyz;
		bundle.texModBaseWordOffset = stage.tc1TexModBaseWordOffset;
	}

	return bundle;
}

// size = 13 words
struct VertexDeform
{
	uint type;

	vec3 moveVector;
	WaveForm wave;
	float spread;

	float bulgeWidth;
	float bulgeHeight;
	float bulgeSpeed;
};

VertexDeform LoadVertexDeform(uint baseWordOffset, uint index)
{
	const uint wordOffset = baseWordOffset + index * 13;

	VertexDeform deform;
	deform.type = staticDwords[wordOffset];
	deform.moveVector = uintBitsToFloat(
		uvec3(
			staticDwords[wordOffset + 1],
			staticDwords[wordOffset + 2],
			staticDwords[wordOffset + 3]));
	deform.wave = LoadWaveFormFromStaticBuffer(wordOffset + 4);
	deform.spread = uintBitsToFloat(staticDwords[wordOffset + 9]);
	deform.bulgeWidth = uintBitsToFloat(staticDwords[wordOffset + 10]);
	deform.bulgeHeight = uintBitsToFloat(staticDwords[wordOffset + 11]);
	deform.bulgeSpeed = uintBitsToFloat(staticDwords[wordOffset + 12]);

	return deform;
}

#define GLSL_CAP_VERTEX_DEFORM		0x001
#define GLSL_CAP_TEXTURE_HANDLES	0x002

#define GLS_SRCBLEND_ZERO						1
#define GLS_SRCBLEND_ONE						2
#define GLS_SRCBLEND_DST_COLOR					3
#define GLS_SRCBLEND_ONE_MINUS_DST_COLOR		4
#define GLS_SRCBLEND_SRC_ALPHA					5
#define GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA		6
#define GLS_SRCBLEND_DST_ALPHA					7
#define GLS_SRCBLEND_ONE_MINUS_DST_ALPHA		8
#define GLS_SRCBLEND_ALPHA_SATURATE				9

#define GLS_DSTBLEND_ZERO						1
#define GLS_DSTBLEND_ONE						2
#define GLS_DSTBLEND_SRC_COLOR					3
#define GLS_DSTBLEND_ONE_MINUS_SRC_COLOR		4
#define GLS_DSTBLEND_SRC_ALPHA					5
#define GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA		6
#define GLS_DSTBLEND_DST_ALPHA					7
#define GLS_DSTBLEND_ONE_MINUS_DST_ALPHA		8

#define TCGEN_BAD					0
#define TCGEN_IDENTITY				1
#define TCGEN_LIGHTMAP				2
#define TCGEN_LIGHTMAP1				3
#define TCGEN_LIGHTMAP2				4
#define TCGEN_LIGHTMAP3				5
#define TCGEN_TEXTURE				6
#define TCGEN_ENVIRONMENT_MAPPED	7
#define TCGEN_FOG					8
#define TCGEN_VECTOR				9

#define TMOD_NONE				0
#define TMOD_TRANSFORM			1
#define TMOD_TURBULENT			2
#define TMOD_SCROLL				3
#define TMOD_SCALE				4
#define TMOD_STRETCH			5
#define TMOD_ROTATE				6
#define TMOD_ENTITY_TRANSLATE	7

#define GF_NONE				0
#define GF_SIN				1
#define GF_SQUARE			2
#define GF_TRIANGLE			3
#define GF_SAWTOOTH			4
#define GF_INVERSE_SAWTOOTH	5
#define GF_NOISE			6
#define GF_RAND				7

#define DEFORM_NONE					0
#define DEFORM_WAVE					1
#define DEFORM_NORMALS				2
#define DEFORM_BULGE				3
#define DEFORM_MOVE					4
#define DEFORM_PROJECTION_SHADOW	5
#define DEFORM_AUTOSPRITE			6
#define DEFORM_AUTOSPRITE2			7
#define DEFORM_TEXT0				8
#define DEFORM_TEXT1				9
#define DEFORM_TEXT2				10
#define DEFORM_TEXT3				11
#define DEFORM_TEXT4				12
#define DEFORM_TEXT5				13
#define DEFORM_TEXT6				14
#define DEFORM_TEXT7				15

#define ACFF_NONE			0
#define ACFF_MODULATE_RGB	1
#define ACFF_MODULATE_RGBA	2
#define ACFF_MODULATE_ALPHA	3
