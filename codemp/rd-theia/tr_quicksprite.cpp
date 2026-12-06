/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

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

// tr_QuickSprite.cpp: implementation of the CQuickSpriteSystem class.
//
//////////////////////////////////////////////////////////////////////
#include "qcommon/qfiles.h"
#include "tr_local.h"

#include "tr_quicksprite.h"

void R_BindAnimatedImage( textureBundle_t *bundle );


//////////////////////////////////////////////////////////////////////
// Singleton System
//////////////////////////////////////////////////////////////////////
CQuickSpriteSystem SQuickSprite;


//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CQuickSpriteSystem::CQuickSpriteSystem() :
	mTexBundle(NULL),
	mGLStateBits(0),
	mFogIndex(-1),
	mUseFog(qfalse),
	mNextVert(0),
	mNumIndexes(0)
{
	memset( mVerts, 0, sizeof( mVerts ) );
	memset( mFogTextureCoords, 0, sizeof( mFogTextureCoords ) );
	memset( mColors, 0, sizeof( mColors ) );

	for (int i=0; i<SHADER_MAX_VERTEXES; i+=4)
	{
		// Bottom right
		mTextureCoords[i+0][0] = 1.0;
		mTextureCoords[i+0][1] = 1.0;
		// Top right
		mTextureCoords[i+1][0] = 1.0;
		mTextureCoords[i+1][1] = 0.0;
		// Top left
		mTextureCoords[i+2][0] = 0.0;
		mTextureCoords[i+2][1] = 0.0;
		// Bottom left
		mTextureCoords[i+3][0] = 0.0;
		mTextureCoords[i+3][1] = 1.0;
	}

    for (int i = 0; i < SHADER_MAX_VERTEXES / 4; ++i) {
        const glIndex_t baseVertex = i * 4;
        mIndexes[i * 6 + 0] = baseVertex;
        mIndexes[i * 6 + 1] = baseVertex + 1;
        mIndexes[i * 6 + 2] = baseVertex + 2;
        mIndexes[i * 6 + 3] = baseVertex;
        mIndexes[i * 6 + 4] = baseVertex + 2;
        mIndexes[i * 6 + 5] = baseVertex + 3;
    }
}

CQuickSpriteSystem::~CQuickSpriteSystem()
{

}


void CQuickSpriteSystem::Flush(void)
{
	if (mNextVert==0)
	{
		return;
	}

	// Both passes take the surface's GL fog (mFogState, r_drawfog 2), as GL fog stayed on
	// through surface sprites.

	//
	// render the main pass
	//
	R_BindAnimatedImage( mTexBundle );
	GL_BindPipeline(PROGRAM_DEFAULT, mGLStateBits);

	//
	// set buffers
	//
	gpuAlloc_t positionsBuffer = R_RingAllocCopy(mVerts, mNextVert * sizeof(mVerts[0]));
	gpuAlloc_t texCoordsBuffer = R_RingAllocCopy(mTextureCoords, mNextVert * sizeof(mTextureCoords[0]));
	gpuAlloc_t colorsBuffer = R_RingAllocCopy(mColors, mNextVert * sizeof(mColors[0]));
	gpuAlloc_t indexBuffer = R_RingAllocCopy(mIndexes, mNumIndexes * sizeof(mIndexes[0]));

	const uint32_t drawIndex = RB_CopyDrawParams({
		.positionsBufferOffset = RB_ShaderWordOffset(positionsBuffer),
		.texCoord0BufferOffset = RB_ShaderWordOffset(texCoordsBuffer),
		.colorBufferOffset = RB_ShaderWordOffset(colorsBuffer),
		.fog = mFogState,
	});

	glDrawElementsInstancedBaseInstance(
		GL_TRIANGLES,
		mNumIndexes,
		GL_INDEX_TYPE,
		BUFFER_OFFSET(indexBuffer.offset),
		1,
		drawIndex);

	backEnd.pc.c_drawCalls++;
	backEnd.pc.c_vertexes += mNextVert;
	backEnd.pc.c_indexes += mNumIndexes;
	backEnd.pc.c_totalIndexes += mNumIndexes;

	//only for software fog pass (global soft/volumetric) -rww
	if (mUseFog && (r_drawfog->integer != 2 || mFogIndex != tr.world->globalFog))
	{
		fog_t *fog = tr.world->fogs + mFogIndex;

		//
		// render the fog pass
		//
		GL_Bind( tr.fogImage );
		GL_BindPipeline(PROGRAM_DEFAULT, GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHFUNC_EQUAL);

		//
		// set arrays and lock
		//
		gpuAlloc_t fogTexCoordsBuffer = R_RingAllocCopy(mFogTextureCoords, mNextVert * sizeof(mFogTextureCoords[0]));
		gpuAlloc_t colorBuffer = R_RingAllocCopy(&fog->colorInt, sizeof(fog->colorInt));

		const uint32_t drawIndex2 = RB_CopyDrawParams({
			.positionsBufferOffset = RB_ShaderWordOffset(positionsBuffer),
			.texCoord0BufferOffset = RB_ShaderWordOffset(fogTexCoordsBuffer),
			.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
			.colorBufferStride = 0,
			.fog = mFogState,
		});

		glDrawElementsInstancedBaseInstance(
			GL_TRIANGLES,
			mNumIndexes,
			GL_INDEX_TYPE,
			BUFFER_OFFSET(indexBuffer.offset),
			1,
			drawIndex2);

		// Second pass from fog
		backEnd.pc.c_drawCalls++;
		backEnd.pc.c_totalIndexes += mNumIndexes;
	}

	mNextVert=0;
	mNumIndexes = 0;
}


void CQuickSpriteSystem::StartGroup(textureBundle_t *bundle, uint32_t glbits, const fogState_t &fogState, int fogIndex )
{
	mNextVert = 0;
	mNumIndexes = 0;
	mFogState = fogState;

	mTexBundle = bundle;
	mGLStateBits = glbits;
	if (fogIndex != -1)
	{
		mUseFog = qtrue;
		mFogIndex = fogIndex;
	}
	else
	{
		mUseFog = qfalse;
	}

	glDisable(GL_CULL_FACE);
}


void CQuickSpriteSystem::EndGroup(void)
{
	Flush();

	glEnable(GL_CULL_FACE);
}

void CQuickSpriteSystem::Add(float *pointdata, color4ub_t color, vec2_t fog)
{
	float *curcoord;
	float *curfogtexcoord;
	uint32_t *curcolor;

    if ((mNextVert + 4) > SHADER_MAX_VERTEXES || (mNumIndexes + 6) > MAX_INDEXES) {
        Flush();
    }

    curcoord = mVerts[mNextVert];
	// This is 16*sizeof(float) because, pointdata comes from a float[16]
	memcpy(curcoord, pointdata, 16*sizeof(float));

	// Set up color
	curcolor = &mColors[mNextVert];
	*curcolor++ = *(uint32_t *)color;
	*curcolor++ = *(uint32_t *)color;
	*curcolor++ = *(uint32_t *)color;
	*curcolor++ = *(uint32_t *)color;

	if (fog)
	{
		curfogtexcoord = &mFogTextureCoords[mNextVert][0];
		*curfogtexcoord++ = fog[0];
		*curfogtexcoord++ = fog[1];

		*curfogtexcoord++ = fog[0];
		*curfogtexcoord++ = fog[1];

		*curfogtexcoord++ = fog[0];
		*curfogtexcoord++ = fog[1];

		*curfogtexcoord++ = fog[0];
		*curfogtexcoord++ = fog[1];

		mUseFog=qtrue;
	}
	else
	{
		mUseFog=qfalse;
	}

    mNextVert += 4;
    mNumIndexes += 6;
}
