// Shared prelude, included by every rd-theia program.
// Binding layout (UBO/SSBO/texture units) lands here with the layout header task.

vec4 UnpackColor(uint packedColor)
{
	return unpackUnorm4x8(packedColor);
}
