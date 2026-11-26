// Shared prelude, included by every rd-theia program.
// Binding layout (UBO/SSBO/texture units) lands here with the layout header task.

layout(std430, binding = 0) readonly buffer DrawParams
{
	uint u_MultitextureEnv;
	uint u_PositionOffset;
	uint u_TexCoord0Offset;
	uint u_TexCoord1Offset;
	uint u_ColorOffset;
	uint u_ColorStride;
};

layout(std430, binding = 1) readonly buffer RingBuffer
{
	uint dwords[];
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

#define TEXENV_NONE     0
#define TEXENV_ADD      0x0104
#define TEXENV_REPLACE  0x1E01
#define TEXENV_MODULATE 0x2100