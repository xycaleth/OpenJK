#version 460 compatibility

#include "common.glsl"

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) out vec2 out_TexCoord1;
layout(location = 2) out vec4 out_Color;

void main()
{
	vec4 eyePos = gl_ModelViewMatrix * gl_Vertex;

	gl_Position = ftransform();
	gl_ClipVertex = eyePos;
	gl_FogFragCoord = abs(eyePos.z);

	uint v = uint(gl_VertexID);
	out_Color = UnpackColor(dwords[u_ColorOffset + v * u_ColorStride]);
	out_TexCoord0 = LoadVec2(u_TexCoord0Offset, v);
	out_TexCoord1 = LoadVec2(u_TexCoord1Offset, v);
}
