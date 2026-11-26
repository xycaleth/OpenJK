#version 460 compatibility

#include "common.glsl"

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) out vec2 out_TexCoord1;
layout(location = 2) out vec4 out_Color;
layout(location = 3) out float out_FogDepth;

void main()
{
	uint v = uint(gl_VertexID);
	vec3 position = LoadVec3(u_PositionOffset, v);
	vec4 eyePos = gl_ModelViewMatrix * vec4(position, 1.0);

	gl_Position = gl_ModelViewProjectionMatrix * vec4(position, 1.0);
	gl_ClipVertex = eyePos;
	
	out_FogDepth = abs(eyePos.z);
	out_Color = UnpackColor(dwords[u_ColorOffset + v * u_ColorStride]);
	out_TexCoord0 = LoadVec2(u_TexCoord0Offset, v);
	out_TexCoord1 = LoadVec2(u_TexCoord1Offset, v);
}
