#version 460 core
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// Placeholder until RB_DrawQuad2D exists: a screen-space quad from gl_VertexID,
// drawn as a 4-vertex triangle strip with the global (empty) VAO bound.
layout(location = 0) uniform vec4 u_rect;	// x0, y0, x1, y1 in NDC

layout(location = 0) out vec2 v_texCoord;

void main()
{
	vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
	v_texCoord = vec2(corner.x, 1.0 - corner.y);
	gl_Position = vec4(mix(u_rect.xy, u_rect.zw, corner), 0.0, 1.0);
}
