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

vec2 LoadTexCoord(uint wordOffset, uint numTexCoordSets, uint vertexId, uint texCoordSet)
{
	return LoadVec2(wordOffset, vertexId * numTexCoordSets + texCoordSet);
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

// Column-major, like the C++ side.
mat4 LoadMat4(uint wordOffset)
{
	return mat4(
		LoadVec4(wordOffset, 0),
		LoadVec4(wordOffset, 1),
		LoadVec4(wordOffset, 2),
		LoadVec4(wordOffset, 3));
}