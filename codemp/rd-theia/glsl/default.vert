#version 460 core

#include "common.glsl"
#include "q3shader.glsl"

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) out vec2 out_TexCoord1;
layout(location = 2) out vec4 out_Color;
layout(location = 3) out float out_FogDepth;
layout(location = 4) flat out uint out_DrawIndex;

// default and its alpha-test variants each compile this file, and one surface's
// passes can use different variants (D19). GLS_DEPTHFUNC_EQUAL passes need the same depth.
invariant gl_Position;

float IDENTITY_LIGHT = 1.0;  // need to pass this in eventually

vec4 CalcColor(DrawParams draw, Entity entity, uint vertexID, uint shaderIndex, uint stageIndex)
{
	const vec4 inputColor = UnpackColor(dwords[draw.colorOffset + vertexID * draw.colorStride]);
	if (draw.rgbGen == CGEN_BAD || shaderIndex == 0x0FFFFFFFu) {
		return inputColor;
	}

	const Q3Shader shader = shaders[shaderIndex];
	const uint firstStageIndex = bitfieldExtract(shader.stagePackedData, 4, 28);
	
	const Q3ShaderStage stage = shaderStages[firstStageIndex + stageIndex];
	const vec4 stageConstantColor = unpackUnorm4x8(stage.packedConstantColor);
	const vec4 shaderRgba = unpackUnorm4x8(entity.shaderRgba);
	
	uint alphaGen = draw.alphaGen;

	vec4 color;
	switch (draw.rgbGen) {
	case CGEN_IDENTITY:
		color = vec4(1.0);
		break;
	case CGEN_IDENTITY_LIGHTING:
		color = vec4(IDENTITY_LIGHT);
		break;
	case CGEN_VERTEX:
		color = vec4(inputColor.rgb * IDENTITY_LIGHT, inputColor.a);
		break;
	case CGEN_EXACT_VERTEX:
		color = inputColor;
		break;
	case CGEN_ONE_MINUS_VERTEX:
		color.rgb = (vec3(1.0) - inputColor.rgb) * IDENTITY_LIGHT;
		break;
	case CGEN_CONST:
	 	color = stageConstantColor;
		break;
	case CGEN_ENTITY:
		color = shaderRgba;
		if (alphaGen == AGEN_IDENTITY && shaderRgba.a == 1.0) {
			alphaGen = AGEN_SKIP;
		}
		break;
	case CGEN_ONE_MINUS_ENTITY:
		color = vec4(1.0) - shaderRgba;
		break;
	case CGEN_LIGHTING_DIFFUSE:
	case CGEN_LIGHTING_DIFFUSE_ENTITY:
	case CGEN_WAVEFORM:
	case CGEN_LIGHTMAPSTYLE:
	default:
	case CGEN_FOG: // unused
		break;
	}

	switch (alphaGen) {
	default:
	case AGEN_SKIP:
		break;
	case AGEN_IDENTITY:
		if (draw.rgbGen != CGEN_IDENTITY) {
			if ((draw.rgbGen == CGEN_VERTEX && IDENTITY_LIGHT != 1.0) || draw.rgbGen != CGEN_VERTEX) {
				color.a = 1.0;
			}
		}
		break;
	case AGEN_VERTEX:
		if (draw.rgbGen != CGEN_VERTEX) {
			color.a = inputColor.a;
		}
		break;
	case AGEN_ONE_MINUS_VERTEX:
		color.a = 1.0 - inputColor.a;
		break;
	case AGEN_CONST:
		if (draw.rgbGen != CGEN_CONST) {
			color.a = stageConstantColor.a;
		}
		break;
	case AGEN_ENTITY:
	 	color.a = shaderRgba.a;
		break;
	case AGEN_ONE_MINUS_ENTITY:
		color.a = 1.0 - shaderRgba.a;
		break;
	case AGEN_LIGHTING_SPECULAR:
	case AGEN_WAVEFORM:
	case AGEN_PORTAL:
	case AGEN_BLEND:
		break;
	}

	return color;
}

void main()
{
	const uint drawIndex = uint(gl_BaseInstance);
	const DrawParams draw = drawParams[drawIndex];
	const uint shaderIndex = bitfieldExtract(draw.shaderAndStageIndex, 4, 28);
	const uint stageIndex = bitfieldExtract(draw.shaderAndStageIndex, 0, 4);
	const Entity entity = entities[draw.entityIndex];

	uint v = uint(gl_VertexID);
	vec3 position = LoadVec3(draw.positionOffset, v);
	vec4 eyePos = entity.modelViewMatrix * vec4(position, 1.0);

	ViewParams view = LoadViewParams(draw.viewParamsOffset);

	gl_Position = view.projection * eyePos;
	gl_ClipDistance[0] = dot(view.clipPlane, eyePos);	// portal plane, used while GL_CLIP_DISTANCE0 is on

	out_FogDepth = abs(eyePos.z);
	out_Color = CalcColor(draw, entity, v, shaderIndex, stageIndex);
	out_TexCoord0 = LoadVec2(draw.texCoord0Offset, v);
	out_TexCoord1 = LoadVec2(draw.texCoord1Offset, v);
	out_DrawIndex = drawIndex;
}
