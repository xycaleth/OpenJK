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

#include "tr_local.h"

gpuAlloc_t R_RingAlloc(size_t size, size_t alignAsPowerOfTwo)
{
	assert(alignAsPowerOfTwo != 0 && (alignAsPowerOfTwo & (alignAsPowerOfTwo - 1)) == 0);

	const size_t head = (gpu.ringBufferHead + alignAsPowerOfTwo - 1) & ~(alignAsPowerOfTwo - 1);
	if (head + size > gpu.ringBufferRegionSize)
	{
		Com_Error(ERR_FATAL, "Ring buffer overflow: %zu + %zu > %zu bytes (raise r_ringBufferMbPerFrame)\n",
			head, size, gpu.ringBufferRegionSize);
	}
	gpu.ringBufferHead = head + size;

	const size_t offset = gpu.ringBufferFrame * gpu.ringBufferRegionSize + head;
	return { gpu.ringBufferData + offset, offset };
}

gpuAlloc_t R_RingAllocCopy(const void *data, size_t size, size_t alignAsPowerOfTwo)
{
	gpuAlloc_t alloc = R_RingAlloc(size, alignAsPowerOfTwo);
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

static int uploads = 0;

gpuAlloc_t R_StagingBufferAlloc(size_t size, size_t alignment)
{
	if (size > gpu.stagingBufferSize) {
		Com_Error(ERR_FATAL, "R_StagingBufferAlloc: requested size %zu exceeds staging buffer size %zu\n", size, gpu.stagingBufferSize);
	}

	size_t start = (gpu.stagingBufferHead + alignment - 1) & ~(alignment - 1);
	if ((start + size) > gpu.stagingBufferSize) {
		// wrap around to the beginning of the buffer
		ri.Printf(PRINT_ALL, "Wrapping staging buffer allocation from %zu to 0 after %d uploads\n", start, uploads);

		uploads = 0;
		start = 0;
		glFinish();
	}

	gpu.stagingBufferHead = start + size;

	++uploads;

	return {
		.ptr = gpu.stagingBufferData + start,
		.offset = start,
	};
}

gpuAlloc_t R_StagingBufferAllocCopy(const void *data, size_t size, size_t alignment)
{
	gpuAlloc_t alloc = R_StagingBufferAlloc(size, alignment);
	Com_Memcpy(alloc.ptr, data, size);
	return alloc;
}