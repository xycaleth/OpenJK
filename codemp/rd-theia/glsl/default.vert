#version 460 core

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

	ViewParams view = LoadViewParams();

	gl_Position = view.projection * eyePos;
	gl_ClipDistance[0] = dot(view.clipPlane, eyePos);	// portal plane, used while GL_CLIP_DISTANCE0 is on

	out_FogDepth = abs(eyePos.z);
	out_Color = UnpackColor(dwords[u_ColorOffset + v * u_ColorStride]);
	out_TexCoord0 = LoadVec2(u_TexCoord0Offset, v);
	out_TexCoord1 = LoadVec2(u_TexCoord1Offset, v);
}
