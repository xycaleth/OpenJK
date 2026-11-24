// Shared prelude, included by every rd-theia program.
// Binding layout (UBO/SSBO/texture units) lands here with the layout header task.

vec4 UnpackColor(uint packedColor)
{
	return unpackUnorm4x8(packedColor);
}

#define TEXENV_NONE     0
#define TEXENV_ADD      0x0104
#define TEXENV_REPLACE  0x1E01
#define TEXENV_MODULATE 0x2100