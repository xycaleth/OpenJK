/*
===========================================================================
Copyright (C) 2026, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// GPU memory allocators: the per-frame ring buffer and the staging buffer.

#include "qcommon/q_shared.h"
#include "tr_local.h"
#include <GL/gl.h>

gpuAlloc_t R_RingAlloc(size_t size, size_t alignment)
{
	assert(alignment != 0);

	const size_t regionStart = gpu.ringBufferFrame * gpu.ringBufferRegionSize;
	const size_t offset = ((regionStart + gpu.ringBufferHead + alignment - 1) / alignment) * alignment;
	const size_t head = offset - regionStart;

	if ((head + size) > gpu.ringBufferRegionSize)
	{
		Com_Error(ERR_FATAL, "Ring buffer overflow: %zu + %zu > %zu bytes (raise r_ringBufferMbPerFrame)\n",
			head, size, gpu.ringBufferRegionSize);
	}
	gpu.ringBufferHead = head + size;

	return { gpu.ringBufferData + offset, offset };
}

gpuAlloc_t R_RingAllocCopy(const void *data, size_t size, size_t alignment)
{
	gpuAlloc_t alloc = R_RingAlloc(size, alignment);
	Com_Memcpy(alloc.ptr, data, size);
	return alloc;
}

void R_RingEndFrame()
{
	// Signalled when the GPU has finished with everything written this frame.
	gpu.ringBufferSyncs[gpu.ringBufferFrame] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);

	gpu.ringBufferLastFrameBytes = gpu.ringBufferHead;
	gpu.ringBufferHighWater = Q_max(gpu.ringBufferHighWater, gpu.ringBufferHead);

	gpu.ringBufferFrame = (gpu.ringBufferFrame + 1) % RING_BUFFER_FRAMES;
	gpu.ringBufferHead = 0;

	// The next region was last written RING_BUFFER_FRAMES - 1 frames ago.
	GLsync &sync = gpu.ringBufferSyncs[gpu.ringBufferFrame];
	if (sync != nullptr)
	{
		while (glClientWaitSync(sync, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000) == GL_TIMEOUT_EXPIRED);
		glDeleteSync(sync);
		sync = nullptr;
	}
}

static const uint64_t STAGING_ALIGNMENT = 4;

gpuAlloc_t R_StagingBufferAlloc(size_t size)
{
	// The term "position" refers to an always increasing number starting from 0,
	// and can be thought of as a virtual offset if the staging buffer wrapped
	// around infinitely, and then "unrolled".
	//
	// This lets us avoid all the logic to deal with wraparounds. We can just keep
	// assuming the head is always larger than the tail.
	//
	// There's no issue of head/tail wrapping around since they are 64-bit integers
	// and it would take a few decades for them to wrap around at the rate we
	// are using them.
	const size_t bufferSize = gpu.stagingBufferSize;

	if (size > bufferSize) {
		Com_Error(ERR_FATAL, "R_StagingBufferAlloc: requested size %zu exceeds staging buffer size %zu\n", size, gpu.stagingBufferSize);
	}

	uint64_t alignedPos = (gpu.stagingBufferHeadPos + STAGING_ALIGNMENT - 1) & ~(STAGING_ALIGNMENT - 1);
	if (((alignedPos % bufferSize) + size) > bufferSize) {

		alignedPos += bufferSize - alignedPos % bufferSize;
	}

	// Add a fence to make sure everything up to this point is done
	gpu.stagingBufferSyncs[gpu.stagingNumFencesIssued++ % MAX_STAGING_FENCES] = {
		.sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0),
		.position = alignedPos,
	};

	// Wait for all fences up to this *offset* to have completed, and also wait for
	// fences to become available.
	//
	// alignedPos + size is the end offset in the current lap
	// tailPos + bufferSize is the end offset in current lap, or the next lap (if tailPos
	//     is already in this lap).
	while (((alignedPos + size) > (gpu.stagingBufferTailPos + bufferSize)) ||
			(gpu.stagingNumFencesIssued - gpu.stagingNumFencesRetired) == MAX_STAGING_FENCES) {
		gpuStagingFence_t& fence = gpu.stagingBufferSyncs[gpu.stagingNumFencesRetired++ % MAX_STAGING_FENCES];
		while (glClientWaitSync(fence.sync, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000) == GL_TIMEOUT_EXPIRED) {
			ri.Printf(PRINT_WARNING, "R_StagingBufferAlloc: staging buffer hitch\n");
		}
		glDeleteSync(fence.sync);
		gpu.stagingBufferTailPos = fence.position;
		fence = {};
	}

	gpu.stagingBufferHeadPos = alignedPos + size;

	const size_t offset = alignedPos % bufferSize;
	return {
		.ptr = gpu.stagingBufferData + offset,
		.offset = offset,
	};
}

gpuAlloc_t R_StagingBufferAllocCopy(const void *data, size_t size)
{
	gpuAlloc_t alloc = R_StagingBufferAlloc(size);
	Com_Memcpy(alloc.ptr, data, size);
	return alloc;
}

size_t R_StaticBufferAlloc(size_t size, size_t alignment)
{
	assert(alignment != 0);

	const size_t offset = ((gpu.staticBufferHead + alignment - 1) / alignment) * alignment;
	if (offset + size > gpu.staticBufferSize)
	{
		Com_Error(ERR_FATAL, "Static buffer overflow: %zu + %zu > %zu bytes (raise r_staticBufferMbSize)\n",
			offset, size, gpu.staticBufferSize);
	}
	gpu.staticBufferHead = offset + size;

	return offset;
}

size_t R_StaticBufferAllocCopy(size_t stagingOffset, size_t size, size_t alignment)
{
	const size_t offset = R_StaticBufferAlloc(size, alignment);
	glCopyNamedBufferSubData(gpu.stagingBuffer, gpu.staticBuffer, stagingOffset, offset, size);
	return offset;
}

// Read-only: fences that have signalled stay unretired until an allocation needs the space.
static uint64_t R_StagingBufferCompletedPos()
{
	uint64_t completedPos = gpu.stagingBufferTailPos;
	for (uint64_t i = gpu.stagingNumFencesRetired; i < gpu.stagingNumFencesIssued; i++)
	{
		const gpuStagingFence_t &fence = gpu.stagingBufferSyncs[i % MAX_STAGING_FENCES];
		GLint status = GL_UNSIGNALED;
		glGetSynciv(fence.sync, GL_SYNC_STATUS, 1, nullptr, &status);
		if (status != GL_SIGNALED)
		{
			break;
		}
		completedPos = fence.position;
	}
	return completedPos;
}

static void R_PrintBufferRow(const char *name, size_t size, size_t used, const char *note = "")
{
	const double toMB = 1.0 / (1024.0 * 1024.0);
	ri.Printf(PRINT_ALL, "%-16s %10.2f %10.2f %10.2f%s%s\n", name, size * toMB, used * toMB, (size - used) * toMB, *note ? "  " : "", note);
}

void R_BufferList_f()
{
	ri.Printf(PRINT_ALL, "%-16s %10s %10s %10s\n", "buffer", "size MB", "used MB", "free MB");

	R_PrintBufferRow("ring", gpu.ringBufferRegionSize, gpu.ringBufferLastFrameBytes,
		va("per frame, x%d frames; last frame used, peak %.2f MB", RING_BUFFER_FRAMES, gpu.ringBufferHighWater / (1024.0 * 1024.0)));

	const size_t stagingInFlight = gpu.stagingBufferHeadPos - R_StagingBufferCompletedPos();
	R_PrintBufferRow("staging", gpu.stagingBufferSize, stagingInFlight, "used = not yet consumed by the GPU");

	R_PrintBufferRow("static", gpu.staticBufferSize, gpu.staticBufferHead);

	GLint64 fogSize = 0;
	if (gpu.fogBuffer != 0)
	{
		glGetNamedBufferParameteri64v(gpu.fogBuffer, GL_BUFFER_SIZE, &fogSize);
	}
	R_PrintBufferRow("fog", fogSize, fogSize);

	const size_t total = gpu.ringBufferRegionSize * RING_BUFFER_FRAMES + gpu.stagingBufferSize + gpu.staticBufferSize + fogSize;
	ri.Printf(PRINT_ALL, "%.2f MB of buffer storage in total\n", total / (1024.0 * 1024.0));
}

static gpuFbo_t CreateFbo(const char *label, const GLuint *colorAttachments, size_t numColorAttachments, GLuint depthStencilAttachment, GLuint depthAttachment)
{
	GLuint name;
	glCreateFramebuffers(1, &name);
	glObjectLabel(GL_FRAMEBUFFER, name, -1, label);

	if (depthStencilAttachment != 0) {
		glNamedFramebufferTexture(name, GL_DEPTH_STENCIL_ATTACHMENT, depthStencilAttachment, 0);
	}

	if (depthAttachment != 0) {
		glNamedFramebufferTexture(name, GL_DEPTH_ATTACHMENT, depthAttachment, 0);
	}

	if (numColorAttachments > 0) {
		for (int i = 0; i < numColorAttachments; ++i) {
			glNamedFramebufferTexture(name, GL_COLOR_ATTACHMENT0 + i, colorAttachments[i], 0);
		}

		const GLenum colorBuffers[] = {
			GL_COLOR_ATTACHMENT0,
			GL_COLOR_ATTACHMENT1,
			GL_COLOR_ATTACHMENT2,
			GL_COLOR_ATTACHMENT3,
		};
		glNamedFramebufferDrawBuffers(name, numColorAttachments, colorBuffers);
	} else {
		glNamedFramebufferDrawBuffers(name, 0, nullptr);
	}

	const GLenum status = glCheckNamedFramebufferStatus(name, GL_FRAMEBUFFER);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		const char *reason = nullptr;
		switch (status) {
			case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT: reason = "GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT"; break;
			case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT: reason = "GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT"; break;
			case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER: reason = "GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER"; break;
			case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS: reason = "GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS"; break;
			case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE: reason = "GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE"; break;
			case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER: reason = "GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER"; break;
		}
		Com_Error(ERR_FATAL, "CreateFbo: failed to create '%s': %s", label, reason);
	}

	gpuFbo_t fbo = {};
	fbo.label = label;
	fbo.name = name;
	Com_Memcpy(fbo.colorAttachments, colorAttachments, sizeof(GLuint) * numColorAttachments);
	fbo.numColorAttachments = numColorAttachments;
	fbo.depthStencilAttachment = depthStencilAttachment;
	fbo.depthAttachment = depthAttachment;

	return fbo;
}

static GLuint R_CreateRenderTarget(const char *name, int width, int height, int numMipLevels, GLenum format)
{
	GLuint texnum;
	glCreateTextures(GL_TEXTURE_2D, 1, &texnum);
	glObjectLabel(GL_TEXTURE, texnum, -1, name);

	glTextureStorage2D(texnum, numMipLevels, format, width, height);
	glTextureParameteri(texnum, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTextureParameteri(texnum, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTextureParameteri(texnum, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTextureParameteri(texnum, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	return texnum;
}

void R_CreateFramebuffers()
{
	//
	// Scene FBO
	//
	GLuint mainColor = R_CreateRenderTarget("scene color", glConfig.vidWidth, glConfig.vidHeight, 1, GL_RGBA8);
	GLuint depthStencil = R_CreateRenderTarget("scene depth-stencil", glConfig.vidWidth, glConfig.vidHeight, 1, GL_DEPTH32F_STENCIL8);

	gpu.sceneFbo = CreateFbo("main", &mainColor, 1, depthStencil, 0);

	//
	// Dynamic glow FBOs
	//
	GLuint glowColor = R_CreateRenderTarget("glow color", glConfig.vidWidth, glConfig.vidHeight, 1, GL_RGBA8);

	gpu.glowFbo = CreateFbo("glow", &glowColor, 1, depthStencil, 0);

	GLuint blurColor1 = R_CreateRenderTarget("glow blur color 1", r_DynamicGlowWidth->integer, r_DynamicGlowHeight->integer, 1, GL_RGBA8);
	GLuint blurColor2 = R_CreateRenderTarget("glow blur color 2", r_DynamicGlowWidth->integer, r_DynamicGlowHeight->integer, 1, GL_RGBA8);

	gpu.glowBlurFbo[0] = CreateFbo("glow blur 1", &blurColor1, 1, 0, 0);
	gpu.glowBlurFbo[1] = CreateFbo("glow blur 2", &blurColor2, 1, 0, 0);
}

void R_DestroyFramebuffers()
{
	glDeleteTextures(1, &gpu.sceneFbo.colorAttachments[0]);
	glDeleteTextures(1, &gpu.sceneFbo.depthStencilAttachment);
	glDeleteFramebuffers(1, &gpu.sceneFbo.name);

	glDeleteTextures(1, &gpu.glowFbo.colorAttachments[0]);
	//glDeleteTextures(1, &gpu.glowFbo.depthStencilAttachment);
	glDeleteFramebuffers(1, &gpu.glowFbo.name);

	for (int i = 0; i < 2; ++i) {
		glDeleteTextures(1, &gpu.glowBlurFbo[i].colorAttachments[0]);
		glDeleteFramebuffers(1, &gpu.glowBlurFbo[i].name);
	}
}

void R_BindFramebuffer(const gpuFbo_t *fbo, int viewportWidth, int viewportHeight)
{
	if (fbo != nullptr) {
		glBindFramebuffer(GL_FRAMEBUFFER, fbo->name);
	} else {
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
	}

	glViewport(0, 0, viewportWidth, viewportHeight);
}
