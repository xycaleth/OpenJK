#version 460 compatibility

#include "common.glsl"

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) out vec2 out_TexCoord1;
layout(location = 2) out vec4 out_Color;
layout(location = 3) out float out_FogDepth;

// default and its alpha-test variants each compile this file, and one surface's
// passes can use different variants (D19). GLS_DEPTHFUNC_EQUAL passes need the same depth.
invariant gl_Position;

void main()
{
	uint v = uint(gl_VertexID);
	vec3 position = LoadVec3(u_PositionOffset, v);
	vec4 eyePos = LoadModelView() * vec4(position, 1.0);

	gl_Position = LoadProjection() * eyePos;
	gl_ClipVertex = eyePos;
	
	out_FogDepth = abs(eyePos.z);
	out_Color = UnpackColor(dwords[u_ColorOffset + v * u_ColorStride]);
	out_TexCoord0 = LoadVec2(u_TexCoord0Offset, v);
	out_TexCoord1 = LoadVec2(u_TexCoord1Offset, v);
}
