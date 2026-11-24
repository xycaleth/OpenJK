#version 460 compatibility

layout(location = 0) out vec2 out_TexCoord0;
layout(location = 1) out vec2 out_TexCoord1;
layout(location = 2) out vec4 out_Color;

void main()
{
	vec4 eyePos = gl_ModelViewMatrix * gl_Vertex;

	gl_Position = ftransform();
	gl_ClipVertex = eyePos;
	gl_FogFragCoord = abs(eyePos.z);

	out_Color = gl_Color;
	out_TexCoord0 = (gl_TextureMatrix[0] * gl_MultiTexCoord0).st;
	out_TexCoord1 = (gl_TextureMatrix[1] * gl_MultiTexCoord1).st;
}
