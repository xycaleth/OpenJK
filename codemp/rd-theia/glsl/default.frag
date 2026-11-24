#version 460 compatibility

layout(binding = 0) uniform sampler2D u_texture;

layout(location = 0) in vec2 in_TexCoord0;
layout(location = 1) in vec4 in_Color;

void main()
{
	gl_FragColor = in_Color * texture(u_texture, in_TexCoord0);
}
