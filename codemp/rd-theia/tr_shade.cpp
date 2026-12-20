/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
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

// tr_shade.c

#include "tr_local.h"
#include "tr_quicksprite.h"

/*

  THIS ENTIRE FILE IS BACK END

  This file deals with applying shaders to surface data in the tess struct.
*/

shaderCommands_t	tess;

color4ub_t	styleColors[MAX_LIGHT_STYLES];

extern bool g_bRenderGlowingObjects;

/*
=============================================================

SURFACE SHADERS

=============================================================
*/

// Offset into the shader's RingBuffer dwords[] array.
uint32_t RB_ShaderWordOffset(const gpuAlloc_t &alloc)
{
	return (uint32_t)(alloc.offset / sizeof(uint32_t));
}

void RB_SetViewParams(const gpuViewParams_t &params)
{
	gpuViewParams_t finalParams = params;
	Com_Memcpy(finalParams.lightStyles, styleColors, sizeof(finalParams.lightStyles));
	finalParams.identityLight = tr.identityLight;
	backEnd.viewParamsOffset = RB_ShaderWordOffset(R_RingAllocCopy(&finalParams, sizeof(finalParams)));
}

// A plane that keeps everything, for views without a portal plane.
void RB_SetNoClipPlane(gpuViewParams_t &params)
{
	params.clipPlane[0] = 0.0f;
	params.clipPlane[1] = 0.0f;
	params.clipPlane[2] = 0.0f;
	params.clipPlane[3] = 1.0f;
}

void RB_ClearViewAndEntityParams()
{
	backEnd.viewParamsOffset = RB_NO_PARAMS;
	backEnd.gpuEntityIndex = RB_NO_PARAMS;
}

uint32_t RB_CopyDrawParams(const drawParams_t &params)
{
	assert(backEnd.viewParamsOffset != RB_NO_PARAMS && backEnd.gpuEntityIndex != RB_NO_PARAMS);
	drawParams_t drawParams = params;
	drawParams.viewParamsOffset = backEnd.viewParamsOffset;
	drawParams.entityIndex = backEnd.gpuEntityIndex;
	drawParams.shaderTime = tess.shaderTime;

	// one store: the ring is write-combined, see gpuAlloc_t
	gpuAlloc_t alloc = R_RingAllocCopy(&drawParams, sizeof(drawParams), sizeof(params));
	return alloc.offset / sizeof(params);
}

void RB_DrawRect2D(const draw2DParams_t &params, uint32_t stateBits)
{
	GL_BindPipeline(PROGRAM_RECT2D, stateBits);

	gpuAlloc_t alloc = R_RingAllocCopy(&params, sizeof(params), sizeof(params));
	const uint32_t drawIndex = alloc.offset / sizeof(params);
	glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, 1, drawIndex);
	backEnd.pc.c_drawCalls++;
}

/*
=================
R_BindAnimatedImage

=================
*/

// de-static'd because tr_quicksprite wants it
void R_BindAnimatedImage( textureBundle_t *bundle ) {
	int		index;

	if ( bundle->isVideoMap ) {
		ri.CIN_RunCinematic(bundle->videoMapHandle);
		ri.CIN_UploadCinematic(bundle->videoMapHandle);
		return;
	}

	if ((r_fullbright->value /*|| tr.refdef.doFullbright */) && bundle->isLightmap)
	{
		GL_Bind( tr.whiteImage );
		return;
	}

	if ( bundle->numImageAnimations <= 1 ) {
		GL_Bind( bundle->image );
		return;
	}

	if (backEnd.currentEntity->e.renderfx & RF_SETANIMINDEX )
	{
		index = backEnd.currentEntity->e.skinNum;
	}
	else
	{
		// it is necessary to do this messy calc to make sure animations line up
		// exactly with waveforms of the same frequency
		index = Q_ftol( tess.shaderTime * bundle->imageAnimationSpeed * FUNCTABLE_SIZE );
		index >>= FUNCTABLE_SIZE2;

		if ( index < 0 ) {
			index = 0;	// may happen with shader time offsets
		}
	}

	if ( bundle->oneShotAnimMap )
	{
		if ( index >= bundle->numImageAnimations )
		{
			// stick on last frame
			index = bundle->numImageAnimations - 1;
		}
	}
	else
	{
		// loop
		index %= bundle->numImageAnimations;
	}

	GL_Bind( *((image_t**)bundle->image + index) );
}

/*
================
DrawTris

Draws triangle outlines for debugging
================
*/
static void DrawTris (shaderCommands_t *input) {
    if (input->numVertexes <= 0) {
        return;
    }

	GL_Bind( tr.whiteImage );
	GL_BindPipeline(PROGRAM_DEFAULT, GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE);
	glDepthRange( 0, 0 );

	const uint8_t white[4] = {255, 255, 255, 255};
	gpuAlloc_t colorBuffer = R_RingAllocCopy(white, sizeof(white));
	gpuAlloc_t pb = R_RingAllocCopy(tess.xyz, tess.numVertexes * sizeof(tess.xyz[0]));
	gpuAlloc_t ib = R_RingAllocCopy(tess.indexes, tess.numIndexes * sizeof(tess.indexes[0]));

	const uint32_t drawIndex = RB_CopyDrawParams({
		.positionsBufferOffset = RB_ShaderWordOffset(pb),
		.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
		.colorBufferStride = 0,
	});

	glDrawElementsInstancedBaseInstance(
		GL_TRIANGLES,
		input->numIndexes,
		GL_INDEX_TYPE,
		BUFFER_OFFSET(ib.offset),
		1,
		drawIndex);

	backEnd.pc.c_drawCalls++;

	glDepthRange( 0, 1 );
}


/*
================
DrawNormals

Draws vertex normals for debugging
================
*/
static void DrawNormals (shaderCommands_t *input) {
	if (input->numVertexes <= 0) {
		return;
	}

	GL_Bind( tr.whiteImage );

	glDepthRange( 0, 0 );	// never occluded
	GL_BindPipeline(PROGRAM_DEFAULT, GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE);

	const uint8_t white[4] = {255, 255, 255, 255};
	gpuAlloc_t colorBuffer = R_RingAllocCopy(white, sizeof(white));
	gpuAlloc_t pb = R_RingAlloc(input->numVertexes * 2 * sizeof(input->xyz[0]), 16);

	vec4_t *positions = (vec4_t *)pb.ptr;
	for (int i = 0 ; i < input->numVertexes ; i++) {
		VectorCopy(input->xyz[i], positions[i * 2]);
		VectorMA (input->xyz[i], 2, input->normal[i], positions[i * 2 + 1]);
	}

	const uint32_t drawIndex = RB_CopyDrawParams({
		.positionsBufferOffset = RB_ShaderWordOffset(pb),
		.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
		.colorBufferStride = 0,
	});

	glDrawArraysInstancedBaseInstance(
		GL_LINES,
		0,
		input->numVertexes * 2,
		1,
		drawIndex);
	backEnd.pc.c_drawCalls++;

	glDepthRange( 0, 1 );
}

/*
==============
RB_BeginSurface

We must set some things up before beginning any tesselation,
because a surface may be forced to perform a RB_End due
to overflow.
==============
*/
void RB_BeginSurface( shader_t *shader, int fogNum ) {
	shader_t *state = (shader->remappedShader) ? shader->remappedShader : shader;

	tess.numIndexes = 0;
	tess.numVertexes = 0;
	tess.shader = state;
	tess.fogNum = fogNum;
	tess.dlightBits = 0;		// will be OR'd in by surface functions
	tess.xstages = state->stages;
	tess.numPasses = state->numUnfoggedPasses;
	tess.currentStageIteratorFunc = shader->sky ? RB_StageIteratorSky : RB_StageIteratorGeneric;

	tess.shaderTime = backEnd.refdef.floatTime - tess.shader->timeOffset;
	if (tess.shader->clampTime && tess.shaderTime >= tess.shader->clampTime) {
		tess.shaderTime = tess.shader->clampTime;
	}

	tess.fading = false;

	tess.registration++;
}

static uint32_t RB_PackShaderAndStageIndex(uint32_t gpuShaderIndex, uint32_t stageIndex)
{
	return ((gpuShaderIndex & 0x0FFFFFFF) << 4) | (stageIndex & 0xf);
}

/*
===================
DrawMultitextured

output = t0 * t1 or t0 + t1

t0 = most upstream according to spec
t1 = most downstream according to spec
===================
*/
static void DrawMultitextured(
	shaderCommands_t *input,
	int stage,
	const gpuAlloc_t& positionsBuffer,
	const gpuAlloc_t& indexBuffer,
	const gpuAlloc_t& normalBuffer,
	const gpuAlloc_t& surfaceTexCoordsBuffer,
	const gpuAlloc_t& colorBuffer,
	const fogState_t &fogState,
	int glslRgbGen,
	bool glslTcGen )
{
	shaderStage_t	*pStage;

	pStage = &tess.xstages[stage];

	GL_BindPipeline(PROGRAM_DEFAULT, pStage->stateBits);

	// this is an ugly hack to work around a GeForce driver
	// bug with multitexture and clip planes
	if ( backEnd.viewParms.isPortal ) {
		glPolygonMode( GL_FRONT_AND_BACK, GL_FILL );
	}

	//
	// base
	//
	GL_SelectTexture( 0 );
	R_BindAnimatedImage( &pStage->bundle[0] );

	//
	// lightmap/secondary pass
	//
	GL_SelectTexture( 1 );
	R_BindAnimatedImage( &pStage->bundle[1] );

	uint32_t tc0BufferOffset = 0;
	uint32_t tc1BufferOffset = 0;
	if (glslTcGen) {
		tc0BufferOffset = RB_ShaderWordOffset(surfaceTexCoordsBuffer);
	} else {
		gpuAlloc_t texCoords0Buffer = R_RingAllocCopy(tess.svars.texcoords[0], tess.numVertexes * sizeof(tess.svars.texcoords[0][0]));
		gpuAlloc_t texCoords1Buffer = R_RingAllocCopy(tess.svars.texcoords[1], tess.numVertexes * sizeof(tess.svars.texcoords[1][0]));
		tc0BufferOffset = RB_ShaderWordOffset(texCoords0Buffer);
		tc1BufferOffset = RB_ShaderWordOffset(texCoords1Buffer);
	}

	const uint32_t drawIndex = RB_CopyDrawParams({
		.dataBits = ((r_lightmap->integer ? TEX_ENV_REPLACE : tess.shader->multitextureEnv) & 0x3) | (glslTcGen ? 4 : 0),
		.positionsBufferOffset = RB_ShaderWordOffset(positionsBuffer),
		.normalsBufferOffset = RB_ShaderWordOffset(normalBuffer),
		.texCoord0BufferOffset = tc0BufferOffset,
		.texCoord1BufferOffset = tc1BufferOffset,
		.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
		.fog = fogState,
		.shaderAndStageIndex = RB_PackShaderAndStageIndex(input->shader->gpuShaderIndex, stage),
		.rgbGen = (uint32_t)glslRgbGen,
		.alphaGen = pStage->alphaGen,
	});

	glDrawElementsInstancedBaseInstance(
		GL_TRIANGLES,
		input->numIndexes,
		GL_INDEX_TYPE,
		BUFFER_OFFSET(indexBuffer.offset),
		1,
		drawIndex);
	backEnd.pc.c_drawCalls++;

	GL_SelectTexture( 0 );
}

/*
===================
ProjectDlightTexture

Perform dynamic lighting with another rendering pass
===================
*/
static void ProjectDlightTexture2(const gpuAlloc_t& positionsBuffer) {
	int		i, l;
	vec3_t	origin;
	byte	clipBits[SHADER_MAX_VERTEXES];
	float	texCoordsArray[SHADER_MAX_VERTEXES][2];
	float	oldTexCoordsArray[SHADER_MAX_VERTEXES][2];
	float	vertCoordsArray[SHADER_MAX_VERTEXES][4];
	unsigned int		colorArray[SHADER_MAX_VERTEXES];
	int		numVertexes;
	float	radius;
	shaderStage_t *dStage;
	vec3_t	posa;
	vec3_t	posb;
	vec3_t	posc;
	vec3_t	dist;
	vec3_t	e1;
	vec3_t	e2;
	vec3_t	normal;
	float	fac,modulate;
	vec3_t	floatColor;
	byte colorTemp[4];

	bool needResetVerts = false;

	if ( !backEnd.refdef.num_dlights )
	{
		return;
	}

	for ( l = 0 ; l < backEnd.refdef.num_dlights ; l++ )
	{
		dlight_t	*dl;

		if ( !( tess.dlightBits & ( 1 << l ) ) ) {
			continue;	// this surface definately doesn't have any of this light
		}

		dl = &backEnd.refdef.dlights[l];
		VectorCopy( dl->transformed, origin );
		radius = dl->radius;

		int		clipall = 63;
		for ( i = 0 ; i < tess.numVertexes ; i++)
		{
			int		clip;
			VectorSubtract( origin, tess.xyz[i], dist );

			clip = 0;
			if (  dist[0] < -radius )
			{
				clip |= 1;
			}
			else if ( dist[0] > radius )
			{
				clip |= 2;
			}
			if (  dist[1] < -radius )
			{
				clip |= 4;
			}
			else if ( dist[1] > radius )
			{
				clip |= 8;
			}
			if (  dist[2] < -radius )
			{
				clip |= 16;
			}
			else if ( dist[2] > radius )
			{
				clip |= 32;
			}

			clipBits[i] = clip;
			clipall &= clip;
		}
		if ( clipall )
		{
			continue;	// this surface doesn't have any of this light
		}
		floatColor[0] = dl->color[0] * 255.0f;
		floatColor[1] = dl->color[1] * 255.0f;
		floatColor[2] = dl->color[2] * 255.0f;

		// build a list of triangles that need light
		numVertexes = 0;
		for ( i = 0 ; i < tess.numIndexes ; i += 3 )
		{
			int		a, b, c;

			a = tess.indexes[i];
			b = tess.indexes[i+1];
			c = tess.indexes[i+2];
			if ( clipBits[a] & clipBits[b] & clipBits[c] )
			{
				continue;	// not lighted
			}

			// copy the vertex positions
			VectorCopy(tess.xyz[a],posa);
			VectorCopy(tess.xyz[b],posb);
			VectorCopy(tess.xyz[c],posc);

			VectorSubtract( posa, posb,e1);
			VectorSubtract( posc, posb,e2);
			CrossProduct(e1,e2,normal);
// rjr - removed for hacking 			if ( (!r_dlightBacks->integer && DotProduct(normal,origin)-DotProduct(normal,posa) <= 0.0f) || // backface
			if ( DotProduct(normal,origin)-DotProduct(normal,posa) <= 0.0f || // backface
				DotProduct(normal,normal) < 1E-8f) // junk triangle
			{
				continue;
			}
			VectorNormalize(normal);
			fac=DotProduct(normal,origin)-DotProduct(normal,posa);
			if (fac >= radius)  // out of range
			{
				continue;
			}
			modulate = 1.0f-((fac*fac) / (radius*radius));
			fac = 0.5f/sqrtf(radius*radius - fac*fac);

			// save the verts
			VectorCopy(posa,vertCoordsArray[numVertexes]);
			VectorCopy(posb,vertCoordsArray[numVertexes+1]);
			VectorCopy(posc,vertCoordsArray[numVertexes+2]);

			// now we need e1 and e2 to be an orthonormal basis
			if (DotProduct(e1,e1) > DotProduct(e2,e2))
			{
				VectorNormalize(e1);
				CrossProduct(e1,normal,e2);
			}
			else
			{
				VectorNormalize(e2);
				CrossProduct(normal,e2,e1);
			}
			VectorScale(e1,fac,e1);
			VectorScale(e2,fac,e2);

			VectorSubtract( posa, origin,dist);
			texCoordsArray[numVertexes][0]=DotProduct(dist,e1)+0.5f;
			texCoordsArray[numVertexes][1]=DotProduct(dist,e2)+0.5f;

			VectorSubtract( posb, origin,dist);
			texCoordsArray[numVertexes+1][0]=DotProduct(dist,e1)+0.5f;
			texCoordsArray[numVertexes+1][1]=DotProduct(dist,e2)+0.5f;

			VectorSubtract( posc, origin,dist);
			texCoordsArray[numVertexes+2][0]=DotProduct(dist,e1)+0.5f;
			texCoordsArray[numVertexes+2][1]=DotProduct(dist,e2)+0.5f;

			if ((texCoordsArray[numVertexes][0] < 0.0f && texCoordsArray[numVertexes+1][0] < 0.0f && texCoordsArray[numVertexes+2][0] < 0.0f) ||
				(texCoordsArray[numVertexes][0] > 1.0f && texCoordsArray[numVertexes+1][0] > 1.0f && texCoordsArray[numVertexes+2][0] > 1.0f) ||
				(texCoordsArray[numVertexes][1] < 0.0f && texCoordsArray[numVertexes+1][1] < 0.0f && texCoordsArray[numVertexes+2][1] < 0.0f) ||
				(texCoordsArray[numVertexes][1] > 1.0f && texCoordsArray[numVertexes+1][1] > 1.0f && texCoordsArray[numVertexes+2][1] > 1.0f) )
			{
				continue; // didn't end up hitting this tri
			}
			/* old code, get from the svars = wrong
			oldTexCoordsArray[numIndexes][0]=tess.svars.texcoords[0][a][0];
			oldTexCoordsArray[numIndexes][1]=tess.svars.texcoords[0][a][1];
			oldTexCoordsArray[numIndexes+1][0]=tess.svars.texcoords[0][b][0];
			oldTexCoordsArray[numIndexes+1][1]=tess.svars.texcoords[0][b][1];
			oldTexCoordsArray[numIndexes+2][0]=tess.svars.texcoords[0][c][0];
			oldTexCoordsArray[numIndexes+2][1]=tess.svars.texcoords[0][c][1];
			*/
			oldTexCoordsArray[numVertexes][0]=tess.texCoords[a][0][0];
			oldTexCoordsArray[numVertexes][1]=tess.texCoords[a][0][1];
			oldTexCoordsArray[numVertexes+1][0]=tess.texCoords[b][0][0];
			oldTexCoordsArray[numVertexes+1][1]=tess.texCoords[b][0][1];
			oldTexCoordsArray[numVertexes+2][0]=tess.texCoords[c][0][0];
			oldTexCoordsArray[numVertexes+2][1]=tess.texCoords[c][0][1];

			colorTemp[0] = Q_ftol(floatColor[0] * modulate);
			colorTemp[1] = Q_ftol(floatColor[1] * modulate);
			colorTemp[2] = Q_ftol(floatColor[2] * modulate);
			colorTemp[3] = 255;

			byteAlias_t *ba = (byteAlias_t *)&colorTemp;
			colorArray[numVertexes + 0] = ba->ui;
			colorArray[numVertexes + 1] = ba->ui;
			colorArray[numVertexes + 2] = ba->ui;

			numVertexes += 3;

			if (numVertexes>=SHADER_MAX_VERTEXES-3)
			{
				break; // we are out of space, so we are done :)
			}
		}

		if ( !numVertexes ) {
			continue;
		}

		// No GL fog on dlight passes: it would double over the fogged surface (vanilla
		// disabled GL_FOG here). Their draw params leave fog off.


		dStage = NULL;
		if (tess.shader)
		{
			int i = 0;
			while (i < tess.shader->numUnfoggedPasses)
			{
				const int blendBits = (GLS_SRCBLEND_BITS+GLS_DSTBLEND_BITS);
				if (((tess.shader->stages[i].bundle[0].image && !tess.shader->stages[i].bundle[0].isLightmap && !tess.shader->stages[i].bundle[0].numTexMods && tess.shader->stages[i].bundle[0].tcGen != TCGEN_ENVIRONMENT_MAPPED && tess.shader->stages[i].bundle[0].tcGen != TCGEN_FOG) ||
					 (tess.shader->stages[i].bundle[1].image && !tess.shader->stages[i].bundle[1].isLightmap && !tess.shader->stages[i].bundle[1].numTexMods && tess.shader->stages[i].bundle[1].tcGen != TCGEN_ENVIRONMENT_MAPPED && tess.shader->stages[i].bundle[1].tcGen != TCGEN_FOG)) &&
					(tess.shader->stages[i].stateBits & blendBits) == 0 )
				{ //only use non-lightmap opaque stages
                    dStage = &tess.shader->stages[i];
					break;
				}
				i++;
			}
		}

		needResetVerts = true;

		gpuAlloc_t vertCoordsBuffer = R_RingAllocCopy(vertCoordsArray, numVertexes * sizeof(vertCoordsArray[0]));
		gpuAlloc_t texCoordsBuffer = R_RingAllocCopy(texCoordsArray, numVertexes * sizeof(texCoordsArray[0]));
		gpuAlloc_t colorBuffer = R_RingAllocCopy(colorArray, numVertexes * sizeof(colorArray[0]));

		if (dStage)
		{
			GL_SelectTexture( 0 );

			if (dStage->bundle[0].image && !dStage->bundle[0].isLightmap && !dStage->bundle[0].numTexMods && dStage->bundle[0].tcGen != TCGEN_ENVIRONMENT_MAPPED && dStage->bundle[0].tcGen != TCGEN_FOG)
			{
				R_BindAnimatedImage( &dStage->bundle[0] );
			}
			else
			{
				R_BindAnimatedImage( &dStage->bundle[1] );
			}

			GL_SelectTexture( 1 );
			GL_Bind( tr.dlightImage );

			GL_BindPipeline(PROGRAM_DEFAULT, GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL);

			gpuAlloc_t oldTexCoordsBuffer = R_RingAllocCopy(oldTexCoordsArray, numVertexes * sizeof(oldTexCoordsArray[0]));

			const uint32_t drawIndex = RB_CopyDrawParams({
				.dataBits = TEX_ENV_MODULATE,
				.positionsBufferOffset = RB_ShaderWordOffset(vertCoordsBuffer),
				.texCoord0BufferOffset = RB_ShaderWordOffset(oldTexCoordsBuffer),
				.texCoord1BufferOffset = RB_ShaderWordOffset(texCoordsBuffer),
				.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
			});

			glDrawArraysInstancedBaseInstance(
				GL_TRIANGLES,
				0,
				numVertexes,
				1,
				drawIndex);

			backEnd.pc.c_drawCalls++;

			GL_SelectTexture(0);
		}
		else
		{
			GL_Bind( tr.dlightImage );

			// include GLS_DEPTHFUNC_EQUAL so alpha tested surfaces don't add light
			// where they aren't rendered
            const uint32_t stateBits =
                dl->additive ? GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL
                             : GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL;

            GL_BindPipeline(PROGRAM_DEFAULT, stateBits);

			const uint32_t drawIndex = RB_CopyDrawParams({
				.positionsBufferOffset = RB_ShaderWordOffset(vertCoordsBuffer),
				.texCoord0BufferOffset = RB_ShaderWordOffset(texCoordsBuffer),
				.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
			});

			glDrawArraysInstancedBaseInstance(
				GL_TRIANGLES,
				0,
				numVertexes,
				1,
				drawIndex);
			backEnd.pc.c_drawCalls++;
		}


		backEnd.pc.c_totalIndexes += numVertexes;
		backEnd.pc.c_dlightIndexes += numVertexes;
	}
}

static void ProjectDlightTexture(const gpuAlloc_t& positionsBuffer) {
	int		i, l;
	vec3_t	origin;
	float	*texCoords;
	byte	*colors;
	byte	clipBits[SHADER_MAX_VERTEXES];
	float	texCoordsArray[SHADER_MAX_VERTEXES][2];
	byte	colorArray[SHADER_MAX_VERTEXES][4];
	glIndex_t	hitIndexes[SHADER_MAX_INDEXES];
	int		numIndexes;
	float	scale;
	float	radius;
	vec3_t	floatColor;
	shaderStage_t *dStage;

	if ( !backEnd.refdef.num_dlights ) {
		return;
	}

	for ( l = 0 ; l < backEnd.refdef.num_dlights ; l++ ) {
		dlight_t	*dl;

		if ( !( tess.dlightBits & ( 1 << l ) ) ) {
			continue;	// this surface definately doesn't have any of this light
		}

		texCoords = texCoordsArray[0];
		colors = colorArray[0];

		dl = &backEnd.refdef.dlights[l];
		VectorCopy( dl->transformed, origin );
		radius = dl->radius;
		scale = 1.0f / radius;

		floatColor[0] = dl->color[0] * 255.0f;
		floatColor[1] = dl->color[1] * 255.0f;
		floatColor[2] = dl->color[2] * 255.0f;

		for ( i = 0 ; i < tess.numVertexes ; i++, texCoords += 2, colors += 4 ) {
			vec3_t	dist;
			int		clip;
			float	modulate;

			backEnd.pc.c_dlightVertexes++;

			VectorSubtract( origin, tess.xyz[i], dist );

			int l = 1;
			int bestIndex = 0;
			float greatest = tess.normal[i][0];
			if (greatest < 0.0f)
			{
				greatest = -greatest;
			}

			if (VectorCompare(tess.normal[i], vec3_origin))
			{ //damn you terrain!
				bestIndex = 2;
			}
			else
			{
				while (l < 3)
				{
					if ((tess.normal[i][l] > greatest && tess.normal[i][l] > 0.0f) ||
						(tess.normal[i][l] < -greatest && tess.normal[i][l] < 0.0f))
					{
						greatest = tess.normal[i][l];
						if (greatest < 0.0f)
						{
							greatest = -greatest;
						}
						bestIndex = l;
					}
					l++;
				}
			}

			float dUse = 0.0f;
			const float maxScale = 1.5f;
			const float maxGroundScale = 1.4f;
			const float lightScaleTolerance = 0.1f;

			if (bestIndex == 2)
			{
				dUse = origin[2]-tess.xyz[i][2];
				if (dUse < 0.0f)
				{
					dUse = -dUse;
				}
				dUse = (radius*0.5f)/dUse;
				if (dUse > maxGroundScale)
				{
					dUse = maxGroundScale;
				}
				else if (dUse < 0.1f)
				{
					dUse = 0.1f;
				}

				if (VectorCompare(tess.normal[i], vec3_origin) ||
					tess.normal[i][0] > lightScaleTolerance ||
					tess.normal[i][0] < -lightScaleTolerance ||
					tess.normal[i][1] > lightScaleTolerance ||
					tess.normal[i][1] < -lightScaleTolerance)
				{ //if not perfectly flat, we must use a constant dist
					scale = 1.0f / radius;
				}
				else
				{
					scale = 1.0f / (radius*dUse);
				}

				texCoords[0] = 0.5f + dist[0] * scale;
				texCoords[1] = 0.5f + dist[1] * scale;
			}
			else if (bestIndex == 1)
			{
				dUse = origin[1]-tess.xyz[i][1];
				if (dUse < 0.0f)
				{
					dUse = -dUse;
				}
				dUse = (radius*0.5f)/dUse;
				if (dUse > maxScale)
				{
					dUse = maxScale;
				}
				else if (dUse < 0.1f)
				{
					dUse = 0.1f;
				}
				if (tess.normal[i][0] > lightScaleTolerance ||
					tess.normal[i][0] < -lightScaleTolerance ||
					tess.normal[i][2] > lightScaleTolerance ||
					tess.normal[i][2] < -lightScaleTolerance)
				{ //if not perfectly flat, we must use a constant dist
					scale = 1.0f / radius;
				}
				else
				{
					scale = 1.0f / (radius*dUse);
				}

				texCoords[0] = 0.5f + dist[0] * scale;
				texCoords[1] = 0.5f + dist[2] * scale;
			}
			else
			{
				dUse = origin[0]-tess.xyz[i][0];
				if (dUse < 0.0f)
				{
					dUse = -dUse;
				}
				dUse = (radius*0.5f)/dUse;
				if (dUse > maxScale)
				{
					dUse = maxScale;
				}
				else if (dUse < 0.1f)
				{
					dUse = 0.1f;
				}
				if (tess.normal[i][2] > lightScaleTolerance ||
					tess.normal[i][2] < -lightScaleTolerance ||
					tess.normal[i][1] > lightScaleTolerance ||
					tess.normal[i][1] < -lightScaleTolerance)
				{ //if not perfectly flat, we must use a constant dist
					scale = 1.0f / radius;
				}
				else
				{
					scale = 1.0f / (radius*dUse);
				}

				texCoords[0] = 0.5f + dist[1] * scale;
				texCoords[1] = 0.5f + dist[2] * scale;
			}

			clip = 0;
			if ( texCoords[0] < 0.0f ) {
				clip |= 1;
			} else if ( texCoords[0] > 1.0f ) {
				clip |= 2;
			}
			if ( texCoords[1] < 0.0f ) {
				clip |= 4;
			} else if ( texCoords[1] > 1.0f ) {
				clip |= 8;
			}
			// modulate the strength based on the height and color
			if ( dist[bestIndex] > radius ) {
				clip |= 16;
				modulate = 0.0f;
			} else if ( dist[bestIndex] < -radius ) {
				clip |= 32;
				modulate = 0.0f;
			} else {
				dist[bestIndex] = Q_fabs(dist[bestIndex]);
				if ( dist[bestIndex] < radius * 0.5f ) {
					modulate = 1.0f;
				} else {
					modulate = 2.0f * (radius - dist[bestIndex]) * scale;
				}
			}
			clipBits[i] = clip;

			colors[0] = Q_ftol(floatColor[0] * modulate);
			colors[1] = Q_ftol(floatColor[1] * modulate);
			colors[2] = Q_ftol(floatColor[2] * modulate);
			colors[3] = 255;
		}

		// build a list of triangles that need light
		numIndexes = 0;
		for ( i = 0 ; i < tess.numIndexes ; i += 3 ) {
			int		a, b, c;

			a = tess.indexes[i];
			b = tess.indexes[i+1];
			c = tess.indexes[i+2];
			if ( clipBits[a] & clipBits[b] & clipBits[c] ) {
				continue;	// not lighted
			}
			hitIndexes[numIndexes] = a;
			hitIndexes[numIndexes+1] = b;
			hitIndexes[numIndexes+2] = c;
			numIndexes += 3;
		}

		if ( !numIndexes ) {
			continue;
		}

		// No GL fog on dlight passes: it would double over the fogged surface (vanilla
		// disabled GL_FOG here). Their draw params leave fog off.


		dStage = NULL;
		if (tess.shader)
		{
			int i = 0;
			while (i < tess.shader->numUnfoggedPasses)
			{
				const int blendBits = (GLS_SRCBLEND_BITS+GLS_DSTBLEND_BITS);
				if (((tess.shader->stages[i].bundle[0].image && !tess.shader->stages[i].bundle[0].isLightmap && !tess.shader->stages[i].bundle[0].numTexMods) ||
					 (tess.shader->stages[i].bundle[1].image && !tess.shader->stages[i].bundle[1].isLightmap && !tess.shader->stages[i].bundle[1].numTexMods)) &&
					(tess.shader->stages[i].stateBits & blendBits) == 0 )
				{ //only use non-lightmap opaque stages
                    dStage = &tess.shader->stages[i];
					break;
				}
				i++;
			}
		}

		gpuAlloc_t indexBuffer = R_RingAllocCopy(hitIndexes, numIndexes * sizeof(hitIndexes[0]));
		gpuAlloc_t texCoordsBuffer = R_RingAllocCopy(texCoordsArray, tess.numVertexes * sizeof(texCoordsArray[0]));
		gpuAlloc_t colorBuffer = R_RingAllocCopy(colorArray, tess.numVertexes * sizeof(colorArray[0]));

		if (dStage)
		{
			GL_SelectTexture( 0 );

			if (dStage->bundle[0].image && !dStage->bundle[0].isLightmap && !dStage->bundle[0].numTexMods)
			{
				R_BindAnimatedImage( &dStage->bundle[0] );
			}
			else
			{
				R_BindAnimatedImage( &dStage->bundle[1] );
			}

			GL_SelectTexture( 1 );
			GL_Bind( tr.dlightImage );

			GL_BindPipeline(PROGRAM_DEFAULT, GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL);

			gpuAlloc_t oldTexCoordsBuffer = R_RingAllocCopy(tess.svars.texcoords[0], tess.numVertexes * sizeof(tess.svars.texcoords[0][0]));

			const uint32_t drawIndex = RB_CopyDrawParams({
				.dataBits = TEX_ENV_MODULATE,
				.positionsBufferOffset = RB_ShaderWordOffset(positionsBuffer),
				.texCoord0BufferOffset = RB_ShaderWordOffset(oldTexCoordsBuffer),
				.texCoord1BufferOffset = RB_ShaderWordOffset(texCoordsBuffer),
				.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
			});

			glDrawElementsInstancedBaseInstance(
				GL_TRIANGLES,
				numIndexes,
				GL_INDEX_TYPE,
				BUFFER_OFFSET(indexBuffer.offset),
				1,
				drawIndex);
			backEnd.pc.c_drawCalls++;

			GL_SelectTexture(0);
		}
		else
		{
			GL_Bind( tr.dlightImage );

			// include GLS_DEPTHFUNC_EQUAL so alpha tested surfaces don't add light
			// where they aren't rendered
            const uint32_t stateBits =
                dl->additive ? GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL
                             : GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL;

			GL_BindPipeline(PROGRAM_DEFAULT, stateBits);

			const uint32_t drawIndex = RB_CopyDrawParams({
				.positionsBufferOffset = RB_ShaderWordOffset(positionsBuffer),
				.texCoord0BufferOffset = RB_ShaderWordOffset(texCoordsBuffer),
				.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
			});

			glDrawElementsInstancedBaseInstance(
				GL_TRIANGLES,
				numIndexes,
				GL_INDEX_TYPE,
				BUFFER_OFFSET(indexBuffer.offset),
				1,
				drawIndex);
			backEnd.pc.c_drawCalls++;
		}


		backEnd.pc.c_totalIndexes += numIndexes;
		backEnd.pc.c_dlightIndexes += numIndexes;
	}
}

/*
===================
RB_FogPass

Blends a fog texture on top of everything else
===================
*/
static void RB_FogPass(const gpuAlloc_t& positionsBuffer, const gpuAlloc_t& indexBuffer, const fogState_t &fogState) {
	fog_t		*fog;
	int			i;

	fog = tr.world->fogs + tess.fogNum;

	for ( i = 0; i < tess.numVertexes; i++ ) {
		byteAlias_t *ba = (byteAlias_t *)&tess.svars.colors[i];
		ba->i = fog->colorInt;
	}

	RB_CalcFogTexCoords( ( float * ) tess.svars.texcoords[0] );

	GL_Bind( tr.fogImage );

    const uint32_t stateBits =
        tess.shader->fogPass == FP_EQUAL
            ? GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHFUNC_EQUAL
            : GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;

	GL_BindPipeline(PROGRAM_DEFAULT, stateBits);

	gpuAlloc_t colorBuffer = R_RingAllocCopy(tess.svars.colors, tess.numVertexes * sizeof(tess.svars.colors[0]));
	gpuAlloc_t texCoordsBuffer = R_RingAllocCopy(tess.svars.texcoords[0], tess.numVertexes * sizeof(tess.svars.texcoords[0][0]));

	const uint32_t drawIndex = RB_CopyDrawParams({
		.positionsBufferOffset = RB_ShaderWordOffset(positionsBuffer),
		.texCoord0BufferOffset = RB_ShaderWordOffset(texCoordsBuffer),
		.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
		// GL fog is still on here for the "special" fog slot, which gets both
		.fog = fogState,
	});

	glDrawElementsInstancedBaseInstance(
		GL_TRIANGLES,
		tess.numIndexes,
		GL_INDEX_TYPE,
		BUFFER_OFFSET(indexBuffer.offset),
		1,
		drawIndex);
	backEnd.pc.c_drawCalls++;
}

/*
===============
ComputeColors
===============
*/

static void ComputeColors( shaderStage_t *pStage, int forceRGBGen, int *glslRgbGen )
{
	int			i;
	color4ub_t	*colors = tess.svars.colors;
	qboolean killGen = qfalse;
	alphaGen_t forceAlphaGen = pStage->alphaGen;//set this up so we can override below
	bool glslSupported = true;

	if ( tess.shader != tr.projectionShadowShader && tess.shader != tr.shadowShader &&
			( backEnd.currentEntity->e.renderfx & (RF_DISINTEGRATE1|RF_DISINTEGRATE2)))
	{
		RB_CalcDisintegrateColors( (unsigned char *)tess.svars.colors );
		RB_CalcDisintegrateVertDeform();

		// We've done some custom alpha and color stuff, so we can skip the rest.  Let it do fog though
		killGen = qtrue;
		glslSupported = false;
	}

	//
	// rgbGen
	//
	if ( !forceRGBGen )
	{
		forceRGBGen = pStage->rgbGen;
	}

	if ( backEnd.currentEntity->e.renderfx & RF_VOLUMETRIC ) // does not work for rotated models, technically, this should also be a CGEN type, but that would entail adding new shader commands....which is too much work for one thing
	{
		int			i;
		float		*normal, dot;
		unsigned char *color;
		int			numVertexes;

		normal = tess.normal[0];
		color = tess.svars.colors[0];

		numVertexes = tess.numVertexes;

		for ( i = 0 ; i < numVertexes ; i++, normal += 4, color += 4)
		{
			dot = DotProduct( normal, backEnd.refdef.viewaxis[0] );

			dot *= dot * dot * dot;

			if ( dot < 0.2f ) // so low, so just clamp it
			{
				dot = 0.0f;
			}

			color[0] = color[1] = color[2] = color[3] = Q_ftol( backEnd.currentEntity->e.shaderRGBA[0] * (1-dot) );
		}

		killGen = qtrue;
		glslSupported = false;
	}

	if (killGen)
	{
		goto avoidGen;
	}

	//
	// rgbGen
	//
	switch ( forceRGBGen )
	{
		case CGEN_IDENTITY:
			memset( tess.svars.colors, 0xff, tess.numVertexes * 4 );
			break;
		default:
		case CGEN_IDENTITY_LIGHTING:
			memset( tess.svars.colors, tr.identityLightByte, tess.numVertexes * 4 );
			break;
		case CGEN_LIGHTING_DIFFUSE:
			RB_CalcDiffuseColor( ( unsigned char * ) tess.svars.colors );
			break;
		case CGEN_LIGHTING_DIFFUSE_ENTITY:
			RB_CalcDiffuseEntityColor( ( unsigned char * ) tess.svars.colors );
			if ( forceAlphaGen == AGEN_IDENTITY && backEnd.currentEntity->e.shaderRGBA[3] == 0xff)
			{
				forceAlphaGen = AGEN_SKIP;	//already got it in this set since it does all 4 components
			}
			break;
		case CGEN_EXACT_VERTEX:
			memcpy( tess.svars.colors, tess.vertexColors, tess.numVertexes * sizeof( tess.vertexColors[0] ) );
			break;
		case CGEN_CONST:
			for ( i = 0; i < tess.numVertexes; i++ ) {
				byteAlias_t *baDest = (byteAlias_t *)&tess.svars.colors[i],
					*baSource = (byteAlias_t *)&pStage->constantColor;
				baDest->i = baSource->i;
			}
			break;
		case CGEN_VERTEX:
			if ( tr.identityLight == 1 )
			{
				memcpy( tess.svars.colors, tess.vertexColors, tess.numVertexes * sizeof( tess.vertexColors[0] ) );
			}
			else
			{
				for ( i = 0; i < tess.numVertexes; i++ )
				{
					tess.svars.colors[i][0] = tess.vertexColors[i][0] * tr.identityLight;
					tess.svars.colors[i][1] = tess.vertexColors[i][1] * tr.identityLight;
					tess.svars.colors[i][2] = tess.vertexColors[i][2] * tr.identityLight;
					tess.svars.colors[i][3] = tess.vertexColors[i][3];
				}
			}
			break;
		case CGEN_ONE_MINUS_VERTEX:
			if ( tr.identityLight == 1 )
			{
				for ( i = 0; i < tess.numVertexes; i++ )
				{
					tess.svars.colors[i][0] = 255 - tess.vertexColors[i][0];
					tess.svars.colors[i][1] = 255 - tess.vertexColors[i][1];
					tess.svars.colors[i][2] = 255 - tess.vertexColors[i][2];
				}
			}
			else
			{
				for ( i = 0; i < tess.numVertexes; i++ )
				{
					tess.svars.colors[i][0] = ( 255 - tess.vertexColors[i][0] ) * tr.identityLight;
					tess.svars.colors[i][1] = ( 255 - tess.vertexColors[i][1] ) * tr.identityLight;
					tess.svars.colors[i][2] = ( 255 - tess.vertexColors[i][2] ) * tr.identityLight;
				}
			}
			break;
		case CGEN_FOG:
			{
				fog_t		*fog;

				fog = tr.world->fogs + tess.fogNum;

				for ( i = 0; i < tess.numVertexes; i++ ) {
					byteAlias_t *ba = (byteAlias_t *)&tess.svars.colors[i];
					ba->i = fog->colorInt;
				}
			}
			break;
		case CGEN_WAVEFORM:
			RB_CalcWaveColor( &pStage->rgbWave, ( unsigned char * ) tess.svars.colors );
			break;
		case CGEN_ENTITY:
			RB_CalcColorFromEntity( ( unsigned char * ) tess.svars.colors );
			if ( forceAlphaGen == AGEN_IDENTITY &&
				 backEnd.currentEntity->e.shaderRGBA[3] == 0xff
				)
			{
				forceAlphaGen = AGEN_SKIP;	//already got it in this set since it does all 4 components
			}
			break;
		case CGEN_ONE_MINUS_ENTITY:
			RB_CalcColorFromOneMinusEntity( ( unsigned char * ) tess.svars.colors );
			break;
		case CGEN_LIGHTMAPSTYLE:
			for ( i = 0; i < tess.numVertexes; i++ )
			{
				byteAlias_t *baDest = (byteAlias_t *)&tess.svars.colors[i],
					*baSource = (byteAlias_t *)&styleColors[pStage->lightmapStyle];
				baDest->i = baSource->i;
			}
			break;
	}

	//
	// alphaGen
	//
	switch ( pStage->alphaGen )
	{
	case AGEN_SKIP:
		break;
	case AGEN_IDENTITY:
		if ( forceRGBGen != CGEN_IDENTITY ) {
			if ( ( forceRGBGen == CGEN_VERTEX && tr.identityLight != 1 ) ||
				 forceRGBGen != CGEN_VERTEX ) {
				for ( i = 0; i < tess.numVertexes; i++ ) {
					tess.svars.colors[i][3] = 0xff;
				}
			}
		}
		break;
	case AGEN_CONST:
		if ( forceRGBGen != CGEN_CONST ) {
			for ( i = 0; i < tess.numVertexes; i++ ) {
				tess.svars.colors[i][3] = pStage->constantColor[3];
			}
		}
		break;
	case AGEN_WAVEFORM:
		RB_CalcWaveAlpha( &pStage->alphaWave, ( unsigned char * ) tess.svars.colors );
		break;
	case AGEN_LIGHTING_SPECULAR:
		RB_CalcSpecularAlpha( ( unsigned char * ) tess.svars.colors );
		break;
	case AGEN_ENTITY:
		RB_CalcAlphaFromEntity( ( unsigned char * ) tess.svars.colors );
		break;
	case AGEN_ONE_MINUS_ENTITY:
		RB_CalcAlphaFromOneMinusEntity( ( unsigned char * ) tess.svars.colors );
		break;
    case AGEN_VERTEX:
		if ( forceRGBGen != CGEN_VERTEX ) {
			for ( i = 0; i < tess.numVertexes; i++ ) {
				tess.svars.colors[i][3] = tess.vertexColors[i][3];
			}
		}
        break;
    case AGEN_ONE_MINUS_VERTEX:
        for ( i = 0; i < tess.numVertexes; i++ )
        {
			tess.svars.colors[i][3] = 255 - tess.vertexColors[i][3];
        }
        break;
	case AGEN_PORTAL:
		{
			unsigned char alpha;

			for ( i = 0; i < tess.numVertexes; i++ )
			{
				float len;
				vec3_t v;

				VectorSubtract( tess.xyz[i], backEnd.viewParms.ori.origin, v );
				len = VectorLength( v );

				len /= tess.shader->portalRange;

				if ( len < 0 )
				{
					alpha = 0;
				}
				else if ( len > 1 )
				{
					alpha = 0xff;
				}
				else
				{
					alpha = len * 0xff;
				}

				tess.svars.colors[i][3] = alpha;
			}
		}
		break;
	case AGEN_BLEND:
		if ( forceRGBGen != CGEN_VERTEX )
		{
			for ( i = 0; i < tess.numVertexes; i++ )
			{
				colors[i][3] = tess.vertexAlphas[i][pStage->index]; //rwwRMG - added support
			}
		}
		glslSupported = false;
		break;
	default:
		break;
	}
avoidGen:
	//
	// fog adjustment for colors to fade out as fog increases
	//
	if ( tess.fogNum )
	{
		switch ( pStage->adjustColorsForFog )
		{
		case ACFF_MODULATE_RGB:
			RB_CalcModulateColorsByFog( ( unsigned char * ) tess.svars.colors );
			glslSupported = false;
			break;
		case ACFF_MODULATE_ALPHA:
			RB_CalcModulateAlphasByFog( ( unsigned char * ) tess.svars.colors );
			glslSupported = false;
			break;
		case ACFF_MODULATE_RGBA:
			RB_CalcModulateRGBAsByFog( ( unsigned char * ) tess.svars.colors );
			glslSupported = false;
			break;
		case ACFF_NONE:
			break;
		}
	}

	*glslRgbGen = !glslSupported || killGen ? CGEN_BAD : forceRGBGen;
}

/*
===============
ComputeTexCoords
===============
*/
static void ComputeTexCoords( shaderStage_t *pStage, bool *glslCompatible ) {
	int		i;
	int		b;
    float	*texcoords;

	for ( b = 0; b < NUM_TEXTURE_BUNDLES; b++ ) {
		int tm;

        texcoords = (float *)tess.svars.texcoords[b];
		//
		// generate the texture coordinates
		//
		switch ( pStage->bundle[b].tcGen )
		{
		case TCGEN_IDENTITY:
			memset( tess.svars.texcoords[b], 0, sizeof( float ) * 2 * tess.numVertexes );
			break;
		case TCGEN_TEXTURE:
			for ( i = 0 ; i < tess.numVertexes ; i++ ) {
				tess.svars.texcoords[b][i][0] = tess.texCoords[i][0][0];
				tess.svars.texcoords[b][i][1] = tess.texCoords[i][0][1];
			}
			break;
		case TCGEN_LIGHTMAP:
			for ( i = 0 ; i < tess.numVertexes ; i++,texcoords+=2 ) {
				texcoords[0] = tess.texCoords[i][1][0];
				texcoords[1] = tess.texCoords[i][1][1];
			}
			break;
		case TCGEN_LIGHTMAP1:
			for ( i = 0 ; i < tess.numVertexes ; i++,texcoords+=2 ) {
				texcoords[0] = tess.texCoords[i][2][0];
				texcoords[1] = tess.texCoords[i][2][1];
			}
			break;
		case TCGEN_LIGHTMAP2:
			for ( i = 0 ; i < tess.numVertexes ; i++,texcoords+=2 ) {
				texcoords[0] = tess.texCoords[i][3][0];
				texcoords[1] = tess.texCoords[i][3][1];
			}
			break;
		case TCGEN_LIGHTMAP3:
			for ( i = 0 ; i < tess.numVertexes ; i++,texcoords+=2 ) {
				texcoords[0] = tess.texCoords[i][4][0];
				texcoords[1] = tess.texCoords[i][4][1];
			}
			break;
		case TCGEN_VECTOR:
			for ( i = 0 ; i < tess.numVertexes ; i++ ) {
				tess.svars.texcoords[b][i][0] = DotProduct( tess.xyz[i], pStage->bundle[b].tcGenVectors[0] );
				tess.svars.texcoords[b][i][1] = DotProduct( tess.xyz[i], pStage->bundle[b].tcGenVectors[1] );
			}
			break;
		case TCGEN_FOG:
			RB_CalcFogTexCoords( ( float * ) tess.svars.texcoords[b] );
			*glslCompatible = false;
			break;
		case TCGEN_ENVIRONMENT_MAPPED:
			if ( r_environmentMapping->integer ) {
				RB_CalcEnvironmentTexCoords( ( float * ) tess.svars.texcoords[b] );
			}
			else {
				memset( tess.svars.texcoords[b], 0, sizeof( float ) * 2 * tess.numVertexes );
			}
			*glslCompatible = false;
			break;
		case TCGEN_BAD:
			return;
		}

		//
		// alter texture coordinates
		//
		for ( tm = 0; tm < pStage->bundle[b].numTexMods ; tm++ ) {
			switch ( pStage->bundle[b].texMods[tm].type )
			{
			case TMOD_NONE:
				tm = TR_MAX_TEXMODS;		// break out of for loop
				break;

			case TMOD_TURBULENT:
				RB_CalcTurbulentTexCoords( &pStage->bundle[b].texMods[tm].wave,
						                 ( float * ) tess.svars.texcoords[b] );
				*glslCompatible = false;
				break;

			case TMOD_ENTITY_TRANSLATE:
				RB_CalcScrollTexCoords( backEnd.currentEntity->e.shaderTexCoord,
									 ( float * ) tess.svars.texcoords[b] );
				*glslCompatible = false;
				break;

			case TMOD_SCROLL:
				RB_CalcScrollTexCoords( pStage->bundle[b].texMods[tm].translate,	//scroll unioned
										 ( float * ) tess.svars.texcoords[b] );
				*glslCompatible = false;
				break;

			case TMOD_SCALE:
				RB_CalcScaleTexCoords( pStage->bundle[b].texMods[tm].translate,
									 ( float * ) tess.svars.texcoords[b] );
				*glslCompatible = false;
				break;

			case TMOD_STRETCH:
				RB_CalcStretchTexCoords( &pStage->bundle[b].texMods[tm].wave,
						               ( float * ) tess.svars.texcoords[b] );
				*glslCompatible = false;
				break;

			case TMOD_TRANSFORM:
				RB_CalcTransformTexCoords( &pStage->bundle[b].texMods[tm],
						                 ( float * ) tess.svars.texcoords[b] );
				*glslCompatible = false;
				break;

			case TMOD_ROTATE:
				RB_CalcRotateTexCoords( pStage->bundle[b].texMods[tm].translate[0],
										( float * ) tess.svars.texcoords[b] );
				*glslCompatible = false;
				break;

			default:
				Com_Error( ERR_DROP, "ERROR: unknown texmod '%d' in shader '%s'\n", pStage->bundle[b].texMods[tm].type, tess.shader->name );
				break;
			}
		}
	}
}

void ForceAlpha(unsigned char *dstColors, int TR_ForceEntAlpha)
{
	int	i;

	dstColors += 3;

	for ( i = 0; i < tess.numVertexes; i++, dstColors += 4 )
	{
		*dstColors = TR_ForceEntAlpha;
	}
}

/*
** RB_IterateStagesGeneric
*/
extern bool tr_stencilled; //tr_backend.cpp
// Returns the GL fog state left after the last stage, for the fog pass and surface sprites.
static fogState_t RB_IterateStagesGeneric(
	shaderCommands_t *input,
	const gpuAlloc_t &positionsBuffer,
	const gpuAlloc_t &indexBuffer,
	const gpuAlloc_t &normalBuffer,
	const gpuAlloc_t &surfaceTexCoordsBuffer,
	const gpuAlloc_t &surfaceColorBuffer)
{
	int stage;
	bool	FogColorChange = false;
	fog_t	*fog = NULL;
	fogState_t fogState;

	if (tess.fogNum && tess.shader->fogPass && (tess.fogNum == tr.world->globalFog || tess.fogNum == tr.world->numfogs)
		&& r_drawfog->value == 2)
	{	// only gl fog global fog and the "special fog"
		fog = tr.world->fogs + tess.fogNum;

		if (tr.rangedFog)
		{ //ranged fog, used for sniper scope
			float fStart = fog->parms.depthForOpaque;

			if (tr.rangedFog < 0.0f)
			{ //special designer override
				fStart = -tr.rangedFog;
			}
			else
			{
				//the greater tr.rangedFog is, the more fog we will get between the view point and cull distance
				if ((tr.distanceCull-fStart) < tr.rangedFog)
				{ //assure a minimum range between fog beginning and cutoff distance
					fStart = tr.distanceCull-tr.rangedFog;

					if (fStart < 16.0f)
					{
						fStart = 16.0f;
					}
				}
			}

			fogState.mode = FOG_MODE_LINEAR;
			fogState.start = fStart;
			fogState.end = tr.distanceCull;
		}
		else
		{
			// density is fog_t::density, in gpu.fogBuffer
			fogState.mode = FOG_MODE_EXP2;
		}
		fogState.index = tess.fogNum;
		// the glow pass fogs to black
		fogState.colorOverride = g_bRenderGlowingObjects ? GLFOGOVERRIDE_BLACK : GLFOGOVERRIDE_NONE;
	}

	for ( stage = 0; stage < input->shader->numUnfoggedPasses; stage++ )
	{
		shaderStage_t *pStage = &tess.xstages[stage];

		int forceRGBGen = 0;

		if ( !pStage->active )
		{
			break;
		}

		// Reject this stage if it's not a glow stage but we are doing a glow pass.
		if ( g_bRenderGlowingObjects && !pStage->glow )
		{
			continue;
		}

		if ( stage && r_lightmap->integer && !( pStage->bundle[0].isLightmap || pStage->bundle[1].isLightmap || pStage->bundle[0].vertexLightmap ) )
		{
			break;
		}

		uint32_t stateBits = pStage->stateBits;

		if ( backEnd.currentEntity )
		{
			assert(backEnd.currentEntity->e.renderfx >= 0);

			if ( backEnd.currentEntity->e.renderfx & RF_DISINTEGRATE1 )
			{
				// we want to be able to rip a hole in the thing being disintegrated, and by doing the depth-testing it avoids some kinds of artefacts, but will probably introduce others?
				stateBits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK_TRUE | GLS_ATEST_GE_C0;
			}

			if ( backEnd.currentEntity->e.renderfx & RF_RGB_TINT )
			{//want to use RGBGen from ent
				forceRGBGen = CGEN_ENTITY;
			}
		}

		if (pStage->ss && pStage->ss->surfaceSpriteType)
		{
			// We check for surfacesprites AFTER drawing everything else
			continue;
		}

		// Per-stage fog colour, kept exactly as vanilla's sticky glFogfv(GL_FOG_COLOR) behaved.
		// The colour override only matters when fogState.mode is on: the shader ignores it
		// otherwise. FogColorChange tracks a stage having changed the colour, so the next stage
		// without an override (and RB_FogPass/surface sprites, after the loop) get the fog's own
		// colour back. Quirk kept for parity: in the glow pass that restore is to the fog's colour,
		// not black, so glow stages after an override stage fog to the map colour.
		if (pStage->mGLFogColorOverride)
		{
			fogState.colorOverride = pStage->mGLFogColorOverride;
			FogColorChange = true;
		}
		else if (FogColorChange)
		{
			FogColorChange = false;
			fogState.colorOverride = GLFOGOVERRIDE_NONE;
		}

		int glslRgbGen = CGEN_BAD;
		if (!input->fading)
		{ //this means ignore this, while we do a fade-out
			ComputeColors( pStage, forceRGBGen, &glslRgbGen );
		}
		bool glslTcGen = true;
		ComputeTexCoords( pStage, &glslTcGen );

		//
		// do multitexture
		//
		if ( pStage->bundle[1].image != 0 )
		{
			gpuAlloc_t colorBuffer;
			if (glslRgbGen != CGEN_BAD) {
				colorBuffer = surfaceColorBuffer;
			} else {
				colorBuffer = R_RingAllocCopy(tess.svars.colors, tess.numVertexes * sizeof(tess.svars.colors[0]));
			}

			DrawMultitextured(
				input,
				stage,
				positionsBuffer,
				indexBuffer,
				normalBuffer,
				surfaceTexCoordsBuffer,
				colorBuffer,
				fogState,
				glslRgbGen,
				glslTcGen );
		}
		else
		{
			//
			// set state
			//
			if ( (tess.shader == tr.distortionShader) ||
				 (backEnd.currentEntity && (backEnd.currentEntity->e.renderfx & RF_DISTORTION)) )
			{ //special distortion effect -rww
				//tr.screenImage should have been set for this specific entity before we got in here.
				GL_Bind( tr.screenImage );
				GL_Cull(CT_TWO_SIDED);
			}
			else if ( pStage->bundle[0].vertexLightmap && ( r_vertexLight->integer && !r_uiFullScreen->integer ) && r_lightmap->integer )
			{
				GL_Bind( tr.whiteImage );
			}
			else
				R_BindAnimatedImage( &pStage->bundle[0] );

			bool lStencilled = false;

			if (tess.shader == tr.distortionShader &&
				glConfig.stencilBits >= 4)
			{ //draw it to the stencil buffer!
				tr_stencilled = true;
				lStencilled = true;
				glEnable(GL_STENCIL_TEST);
				glStencilFunc(GL_ALWAYS, 1, 0xFFFFFFFF);
				glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
				glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);

				//don't depthmask, don't blend.. don't do anything
				stateBits = 0;
			}
			else if (backEnd.currentEntity && (backEnd.currentEntity->e.renderfx & RF_FORCE_ENT_ALPHA))
			{
				ForceAlpha((unsigned char *) tess.svars.colors, backEnd.currentEntity->e.shaderRGBA[3]);

				if (backEnd.currentEntity->e.renderfx & RF_ALPHA_DEPTH)
				{ //depth write, so faces through the model will be stomped over by nearer ones. this works because
					//we draw RF_FORCE_ENT_ALPHA stuff after everything else, including standard alpha surfs.
					stateBits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK_TRUE;
				}
				else
				{
					stateBits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
				}
			}

			GL_BindPipeline(PROGRAM_DEFAULT, stateBits);


			gpuAlloc_t colorBuffer;
			if (glslRgbGen != CGEN_BAD) {
				colorBuffer = surfaceColorBuffer;
			} else {
				colorBuffer = R_RingAllocCopy(tess.svars.colors, tess.numVertexes * sizeof(tess.svars.colors[0]));
			}

			gpuAlloc_t texCoordsBuffer;
			if (glslTcGen) {
				texCoordsBuffer = surfaceTexCoordsBuffer;
			} else {
				texCoordsBuffer = R_RingAllocCopy(tess.svars.texcoords[0], tess.numVertexes * sizeof(tess.svars.texcoords[0][0]));
			}

			const uint32_t drawIndex = RB_CopyDrawParams({
				.dataBits = (glslTcGen ? 4u : 0),
				.positionsBufferOffset = RB_ShaderWordOffset(positionsBuffer),
				.normalsBufferOffset = RB_ShaderWordOffset(normalBuffer),
				.texCoord0BufferOffset = RB_ShaderWordOffset(texCoordsBuffer),
				.colorBufferOffset = RB_ShaderWordOffset(colorBuffer),
				.fog = fogState,
				.shaderAndStageIndex = RB_PackShaderAndStageIndex(input->shader->gpuShaderIndex, stage),
				.rgbGen = (uint32_t)glslRgbGen,
				.alphaGen = (uint32_t)(input->fading ? AGEN_SKIP : pStage->alphaGen),
			});

			//
			// draw
			//
			glDrawElementsInstancedBaseInstance(
				GL_TRIANGLES,
				input->numIndexes,
				GL_INDEX_TYPE,
				BUFFER_OFFSET(indexBuffer.offset),
				1,
				drawIndex);
			backEnd.pc.c_drawCalls++;

			if (lStencilled)
			{ //re-enable the color buffer, disable stencil test
				lStencilled = false;
				glDisable(GL_STENCIL_TEST);
				glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
			}
		}

	}

	if (FogColorChange)
	{
		fogState.colorOverride = GLFOGOVERRIDE_NONE;
	}

	return fogState;
}

static gpuAlloc_t UploadTexCoords(const shaderCommands_t *input)
{
	gpuAlloc_t texCoordsBuffer = R_RingAlloc(input->numVertexes * sizeof(vec2_t) * input->shader->numTexCoordSets, 16);
	const size_t numTexCoordSets = input->shader->numTexCoordSets;

	// Resulting buffer will have texcoords interleaved for each vertex. This saves a bit of memory compared to
	// copying all 4 texcoords all the time.
	vec2_t *texcoord = (vec2_t *)texCoordsBuffer.ptr;
	for (int i = 0; i < input->numVertexes; ++i) {
		for (int j = 0; j < numTexCoordSets; ++j) {
			VectorCopy2(input->texCoords[i][j], *texcoord);
			++texcoord;
		}
	}

	return texCoordsBuffer;
}

/*
** RB_StageIteratorGeneric
*/
void RB_StageIteratorGeneric( void )
{
	shaderCommands_t *input;
	int stage;

	input = &tess;

	RB_DeformTessGeometry();

	//
	// log this call
	//
	if ( r_logFile->integer )
	{
		// don't just call LogComment, or we will get
		// a call to va() every frame!
		GLimp_LogComment( va("--- RB_StageIteratorGeneric( %s ) ---\n", tess.shader->name) );
	}

	gpuAlloc_t pb = R_RingAllocCopy(tess.xyz, tess.numVertexes * sizeof(tess.xyz[0]));
	gpuAlloc_t ib = R_RingAllocCopy(tess.indexes, tess.numIndexes * sizeof(tess.indexes[0]));
	gpuAlloc_t normalBuffer = R_RingAllocCopy(tess.normal, tess.numVertexes * sizeof(tess.normal[0]));

	gpuAlloc_t colorBuffer = R_RingAllocCopy(tess.vertexColors, tess.numVertexes * sizeof(tess.vertexColors[0]));
	gpuAlloc_t texCoordsBuffer = UploadTexCoords(input);

	//
	// set face culling appropriately
	//
	GL_Cull( input->shader->cullType );

	// set polygon offset if necessary
	if ( input->shader->polygonOffset )
	{
		glEnable( GL_POLYGON_OFFSET_FILL );
		glPolygonOffset( r_offsetFactor->value, r_offsetUnits->value );
	}

	//
	// call shader function
	//
	const fogState_t fogState = RB_IterateStagesGeneric(
		input,
		pb,
		ib,
		normalBuffer,
		texCoordsBuffer,
		colorBuffer);

	//
	// now do any dynamic lighting needed
	//
	if ( tess.dlightBits && tess.shader->sort <= SS_OPAQUE
		&& !(tess.shader->surfaceFlags & (SURF_NODLIGHT | SURF_SKY) ) ) {
		if (r_dlightStyle->integer>0)
		{
			ProjectDlightTexture2(pb);
		}
		else
		{
			ProjectDlightTexture(pb);
		}
	}

	//
	// now do fog
	//
	if (tr.world && (tess.fogNum != tr.world->globalFog || r_drawfog->value != 2) && r_drawfog->value && tess.fogNum && tess.shader->fogPass)
	{
		RB_FogPass(pb, ib, fogState);
	}

	//
	// reset polygon offset
	//
	if ( input->shader->polygonOffset )
	{
		glDisable( GL_POLYGON_OFFSET_FILL );
	}

	// Now check for surfacesprites.
	if (r_surfaceSprites->integer)
	{
		for ( stage = 1; stage < tess.shader->numUnfoggedPasses; stage++ )
		{
			if (tess.xstages[stage].ss && tess.xstages[stage].ss->surfaceSpriteType)
			{	// Draw the surfacesprite
				RB_DrawSurfaceSprites(&tess.xstages[stage], input, fogState);
			}
		}
	}
}


/*
** RB_EndSurface
*/
void RB_EndSurface( void ) {
	shaderCommands_t *input;

	input = &tess;

	if (input->numIndexes == 0) {
		return;
	}

	if (input->indexes[SHADER_MAX_INDEXES-1] != 0) {
		Com_Error (ERR_DROP, "RB_EndSurface() - SHADER_MAX_INDEXES hit");
	}
	if (input->xyz[SHADER_MAX_VERTEXES-1][0] != 0) {
		Com_Error (ERR_DROP, "RB_EndSurface() - SHADER_MAX_VERTEXES hit");
	}

	if ( tess.shader == tr.shadowShader ) {
		RB_ShadowTessEnd();
		return;
	}

	// for debugging of sort order issues, stop rendering after a given sort value
	if ( r_debugSort->integer && r_debugSort->integer < tess.shader->sort ) {
		return;
	}

	if ( skyboxportal )
	{
		// world
		if(!(backEnd.refdef.rdflags & RDF_SKYBOXPORTAL))
		{
			if(tess.currentStageIteratorFunc == RB_StageIteratorSky)
			{	// don't process these tris at all
				return;
			}
		}
		// portal sky
		else
		{
			if(!drawskyboxportal)
			{
				if( !(tess.currentStageIteratorFunc == RB_StageIteratorSky))
				{	// /only/ process sky tris
					return;
				}
			}
		}
	}

	//
	// update performance counters
	//
	backEnd.pc.c_shaders++;
	backEnd.pc.c_vertexes += tess.numVertexes;
	backEnd.pc.c_indexes += tess.numIndexes;
	backEnd.pc.c_totalIndexes += tess.numIndexes * tess.numPasses;
	if (tess.fogNum && tess.shader->fogPass && r_drawfog->value == 1)
	{
		backEnd.pc.c_totalIndexes += tess.numIndexes;
	}

	//
	// call off to shader specific tess end function
	//
	tess.currentStageIteratorFunc();

	//
	// draw debugging stuff
	//
	if ( r_showtris->integer ) {
		DrawTris (input);
	}
	if ( r_shownormals->integer ) {
		DrawNormals (input);
	}
	// clear shader so we can tell we don't have any unclosed surfaces
	tess.numIndexes = 0;

	GLimp_LogComment( "----------\n" );
}

