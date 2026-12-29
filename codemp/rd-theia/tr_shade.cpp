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

#include "qcommon/qfiles.h"
#include "rd-common/tr_types.h"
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
	drawParams.dlightBits = tess.dlightBits;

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
		.streams = {
			.positions = RB_ShaderWordOffset(pb),
			.colors = RB_ShaderWordOffset(colorBuffer),
			.colorStride = 0,
		},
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
		.streams = {
			.positions = RB_ShaderWordOffset(pb),
			.colors = RB_ShaderWordOffset(colorBuffer),
			.colorStride = 0,
		},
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

static uint32_t CalcEntityDataBits(const shaderCommands_t *input, const shaderStage_t *stage)
{
	const uint32_t SHADOW_DRAW = 1u << 2;
	const uint32_t DISTORTION_DRAW = 1u << 3;
	const uint32_t G2SURFACE_FADING = 1u << 4;
	const uint32_t GLOW_DRAW = 1u << 5;

	uint32_t bits = 0;

	if (stage->bundle[1].image != nullptr) {
		if (r_lightmap->integer) {
			bits |= TEX_ENV_REPLACE;
		} else {
			bits |= input->shader->multitextureEnv;
		}
	}

	if (input->shader == tr.shadowShader || input->shader == tr.projectionShadowShader) {
		bits |= SHADOW_DRAW;
	}

	if (input->shader == tr.distortionShader && glConfig.stencilBits >= 4) {
		bits |= DISTORTION_DRAW;
	}

	if (input->fading) {
		bits |= G2SURFACE_FADING;
	}

	if (g_bRenderGlowingObjects) {
		bits |= GLOW_DRAW;
	}

	return bits;
}

static bool IsNonLightmapBundleForLighting(const textureBundle_t *bundle)
{
	return (
		bundle->image &&
		!bundle->isLightmap &&
		!bundle->numTexMods &&
		bundle->tcGen != TCGEN_ENVIRONMENT_MAPPED &&
		bundle->tcGen != TCGEN_FOG
	);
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
	const vertexStreams_t &streams,
	const gpuAlloc_t &indexBuffer,
	const fogState_t &fogState)
{
	assert(!input->fading && "Unexpected fading G2 surface with multitexture");

	shaderStage_t	*pStage;

	pStage = &tess.xstages[stage];

	GL_BindPipeline(PROGRAM_PASS_SHADER_STAGES, pStage->stateBits);

	// this is an ugly hack to work around a GeForce driver
	// bug with multitexture and clip planes
	if ( backEnd.viewParms.isPortal ) {
		glPolygonMode( GL_FRONT_AND_BACK, GL_FILL );
	}

	if ((input->shader->glslCapabilities & GLSL_CAP_TEXTURE_HANDLES) == 0) {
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
	}

	const uint32_t drawIndex = RB_CopyDrawParams({
		.dataBits = CalcEntityDataBits(input, pStage),
		.streams = streams,
		.fog = fogState,
		.shaderAndStageIndex = RB_PackShaderAndStageIndex(input->shader->gpuShaderIndex, stage),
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
RB_LightingPass

Perform dynamic lighting with another rendering pass
===================
*/
static void RB_LightingPass(const vertexStreams_t& surfaceStreams, const gpuAlloc_t& indexBuffer) {
	if (backEnd.refdef.num_dlights == 0 || tess.dlightBits == 0) {
		return;
	}

	shaderStage_t *firstOpaqueStage = NULL;
	assert(tess.shader != nullptr && "Expected shader to be set when using dlights");

	for (int i = 0; i < tess.shader->numUnfoggedPasses; ++i) {
		const int blendBits = GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS;
		shaderStage_t *stage = tess.shader->stages + i;

		if ((stage->stateBits & blendBits) == 0 &&
			(IsNonLightmapBundleForLighting(&stage->bundle[0]) || IsNonLightmapBundleForLighting(&stage->bundle[1])))
		{
			//only use non-lightmap opaque stages
			firstOpaqueStage = stage;
			break;
		}
	}

	const uint dlightBits = (uint32_t)tess.dlightBits & ((1u << backEnd.refdef.num_dlights) - 1);

	if (firstOpaqueStage != nullptr) {
		GL_SelectTexture(0);
		if (IsNonLightmapBundleForLighting(&firstOpaqueStage->bundle[0])) {
			R_BindAnimatedImage(&firstOpaqueStage->bundle[0]);
		} else {
			R_BindAnimatedImage(&firstOpaqueStage->bundle[1]);
		}

		GL_BindPipeline(PROGRAM_PASS_LIGHTING, GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL);

		const uint32_t drawIndex = RB_CopyDrawParams({
			.streams = surfaceStreams,
			.shaderAndStageIndex = RB_PackShaderAndStageIndex(tess.shader->gpuShaderIndex, 0),
			.dlightBits = dlightBits,
		});

		glDrawElementsInstancedBaseInstance(
			GL_TRIANGLES,
			tess.numIndexes,
			GL_INDEX_TYPE,
			BUFFER_OFFSET(indexBuffer.offset),
			1,
			drawIndex);

		backEnd.pc.c_drawCalls++;

		backEnd.pc.c_totalIndexes += tess.numIndexes;
		backEnd.pc.c_dlightIndexes += tess.numIndexes;
	} else {
		uint32_t additiveMask = 0u;
		for (int i = 0; i < backEnd.refdef.num_dlights; ++i) {
			const dlight_t *dl = backEnd.refdef.dlights + i;
			if (dl->additive) {
				additiveMask |= 1u << i;
			}
		}

		const uint32_t additiveLights = dlightBits & additiveMask;
		const bool isMixedLightSet = additiveLights != 0 && additiveLights != dlightBits;

		if (isMixedLightSet) {
			// draw one by one
			assert(!"Hopefully unused");
		} else {
			const uint32_t stateBits = additiveLights == dlightBits
				? GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL
				: GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL;

			GL_BindPipeline(PROGRAM_PASS_LIGHTING_TRANSLUCENT, stateBits);

			const uint32_t drawIndex = RB_CopyDrawParams({
				.streams = surfaceStreams,
				.shaderAndStageIndex = RB_PackShaderAndStageIndex(tess.shader->gpuShaderIndex, 0),
				.dlightBits = dlightBits,
			});

			glDrawElementsInstancedBaseInstance(
				GL_TRIANGLES,
				tess.numIndexes,
				GL_INDEX_TYPE,
				BUFFER_OFFSET(indexBuffer.offset),
				1,
				drawIndex);

			backEnd.pc.c_drawCalls++;

			backEnd.pc.c_totalIndexes += tess.numIndexes;
			backEnd.pc.c_dlightIndexes += tess.numIndexes;
		}
	}
}

/*
===================
RB_FogPass

Blends a fog texture on top of everything else
===================
*/
static void RB_FogPass(const vertexStreams_t &surfaceStreams, const gpuAlloc_t &indexBuffer) {
    const uint32_t stateBits =
        tess.shader->fogPass == FP_EQUAL
            ? GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHFUNC_EQUAL
            : GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;

	GL_BindPipeline(PROGRAM_PASS_FOG, stateBits);

	const uint32_t drawIndex = RB_CopyDrawParams({
		.streams = surfaceStreams,
		.fog = {
			.index = (uint32_t)tess.fogNum,
		},
		.shaderAndStageIndex = RB_PackShaderAndStageIndex(tess.shader->gpuShaderIndex, 0),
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

static fogState_t CalcFogState(const shaderCommands_t *input)
{
	fogState_t fogState;
	fogState.index = tess.fogNum;

	if (tess.fogNum && tess.shader->fogPass && tess.fogNum == tr.world->globalFog
		&& r_drawfog->value == 2)
	{	// only gl fog global fog
		const fog_t *fog = tr.world->fogs + tess.fogNum;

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
		// the glow pass fogs to black
		fogState.colorOverride = g_bRenderGlowingObjects ? GLFOGOVERRIDE_BLACK : GLFOGOVERRIDE_NONE;
	}

	return fogState;
}

static bool CanRenderSinglePass(const shaderCommands_t *input)
{
	return false;
	if (input->fogNum > 0) {
		return false;
	}

	if ((backEnd.currentEntity->e.renderfx & (RF_DISTORTION | RF_DISINTEGRATE1 | RF_FORCE_ENT_ALPHA)) != 0) {
		return false;
	}

	if (input->shader == tr.distortionShader && glConfig.stencilBits >= 4) {
		return false;
	}

	if (input->shader == tr.distortionShader) {
		// I think technically we can, but don't want to deal with this right now.
		return false;
	}

	return (input->shader->glslCapabilities & GLSL_CAP_SINGLE_PASS) != 0;
}

/*
** RB_IterateStagesGeneric
*/
extern bool tr_stencilled; //tr_backend.cpp
// Returns the GL fog state left after the last stage, for the fog pass and surface sprites.
static fogState_t RB_IterateStagesGeneric(
	shaderCommands_t *input,
	const vertexStreams_t &surfaceStreams,
	const gpuAlloc_t &indexBuffer)
{
	int stage;
	bool FogColorChange = false;
	fogState_t fogState = CalcFogState(input);
	const bool useTextureHandles = (input->shader->glslCapabilities & GLSL_CAP_TEXTURE_HANDLES) != 0;

	if (useTextureHandles) {
		GLuint textures[16] = {};
		for (int i = 0; i < input->shader->numUnfoggedPasses; ++i) {
			const shaderStage_t *stage = input->shader->stages + i;
			if (!stage->active) {
				continue;
			}

			if (stage->ss != nullptr) {
				continue;
			}

			if ( (tess.shader == tr.distortionShader) ||
				 (backEnd.currentEntity && (backEnd.currentEntity->e.renderfx & RF_DISTORTION)) )
			{ //special distortion effect -rww
				//tr.screenImage should have been set for this specific entity before we got in here.
				GL_Bind( tr.screenImage );
				GL_Cull(CT_TWO_SIDED);
			}
			if (stage->bundle[1].image != nullptr) {
				textures[stage->bundle[0].glslTextureHandle] = stage->bundle[0].image->texnum;
				textures[stage->bundle[1].glslTextureHandle] = stage->bundle[1].image->texnum;
			} else if (stage->bundle[0].image != nullptr) {
				if (stage->bundle[0].vertexLightmap && r_vertexLight->integer && !r_uiFullScreen->integer && r_lightmap->integer) {
					textures[stage->bundle[0].glslTextureHandle] = tr.whiteImage->texnum;
				} else {
					textures[stage->bundle[0].glslTextureHandle] = stage->bundle[0].image->texnum;
				}
			}
		}
		glBindTextures(2, input->shader->numTextureHandles, textures);
	}

	if (CanRenderSinglePass(input)) {
		const uint32_t stateBits = input->shader->stages[0].stateBits & ~(GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS);
		GL_BindPipeline(PROGRAM_PASS_SHADER_STAGES_ALL, stateBits);

		const uint32_t drawIndex = RB_CopyDrawParams({
			.dataBits = CalcEntityDataBits(input, input->shader->stages),
			.streams = surfaceStreams,
			.fog = fogState,
			.shaderAndStageIndex = RB_PackShaderAndStageIndex(input->shader->gpuShaderIndex, 0),

			// This looks a bit weird for now, but the fade value for g2 surfaces is in all
			// alpha channels of the current surface. We can always fetch the alpha value
			// for any surface because this field is only read in GLSL when input->fading
			// is true.
			.g2SurfaceFade = tess.svars.colors[0][3] / 255.0f,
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
	} else {
		for ( stage = 0; stage < input->shader->numUnfoggedPasses; stage++ )
		{
			shaderStage_t *pStage = &tess.xstages[stage];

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

			if (pStage->ss && pStage->ss->surfaceSpriteType)
			{
				// We check for surfacesprites AFTER drawing everything else
				continue;
			}

			uint32_t stateBits = pStage->stateBits;

			assert (backEnd.currentEntity != nullptr);
			assert(backEnd.currentEntity->e.renderfx >= 0);

			if ( backEnd.currentEntity->e.renderfx & RF_DISINTEGRATE1 )
			{
				// we want to be able to rip a hole in the thing being disintegrated, and by doing the depth-testing it avoids some kinds of artefacts, but will probably introduce others?
				stateBits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK_TRUE | GLS_ATEST_GE_C0;
			}

			// Per-stage fog colour, kept exactly as vanilla's sticky glFogfv(GL_FOG_COLOR) behaved.
			// The colour override only matters when fogState.mode is on: the shader ignores it
			// otherwise. FogColorChange tracks a stage having changed the colour, so the next stage
			// without an override (and surface sprites, after the loop) get the fog's own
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

			//
			// do multitexture
			//
			if ( pStage->bundle[1].image != 0 )
			{
				DrawMultitextured(
					input,
					stage,
					surfaceStreams,
					indexBuffer,
					fogState);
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
				else if ((input->shader->glslCapabilities & GLSL_CAP_TEXTURE_HANDLES) == 0)
				{
					if ( pStage->bundle[0].vertexLightmap && ( r_vertexLight->integer && !r_uiFullScreen->integer ) && r_lightmap->integer )
					{
						GL_Bind( tr.whiteImage );
					}
					else
						R_BindAnimatedImage( &pStage->bundle[0] );
				}

				bool lStencilled = false;

				if (tess.shader == tr.distortionShader && glConfig.stencilBits >= 4)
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
					// alpha is overriden in GLSL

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

				GL_BindPipeline(PROGRAM_PASS_SHADER_STAGES, stateBits);

				const uint32_t drawIndex = RB_CopyDrawParams({
					.dataBits = CalcEntityDataBits(input, pStage),
					.streams = surfaceStreams,
					.fog = fogState,
					.shaderAndStageIndex = RB_PackShaderAndStageIndex(input->shader->gpuShaderIndex, stage),

					// This looks a bit weird for now, but the fade value for g2 surfaces is in all
					// alpha channels of the current surface. We can always fetch the alpha value
					// for any surface because this field is only read in GLSL when input->fading
					// is true.
					.g2SurfaceFade = tess.svars.colors[0][3] / 255.0f,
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

	const bool useGpuDeform = (input->shader->glslCapabilities & GLSL_CAP_VERTEX_DEFORM) != 0;

	if (!useGpuDeform) {
		RB_DeformTessGeometry();
	}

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

	const vertexStreams_t surfaceStreams = {
		.positions = RB_ShaderWordOffset(pb),
		.normals = RB_ShaderWordOffset(normalBuffer),
		.texCoords = RB_ShaderWordOffset(texCoordsBuffer),
		.colors = RB_ShaderWordOffset(colorBuffer),
	};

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
		surfaceStreams,
		ib);

	if (useGpuDeform) {
		// THEIA: temporary while the below passes use cpu positions
		RB_DeformTessGeometry();
	}

	//
	// now do any dynamic lighting needed
	//
	if ( tess.dlightBits && tess.shader->sort <= SS_OPAQUE
		&& !(tess.shader->surfaceFlags & (SURF_NODLIGHT | SURF_SKY) ) ) {
		RB_LightingPass(surfaceStreams, ib);
	}

	//
	// now do fog
	//
	if (tr.world &&
		(tess.fogNum != tr.world->globalFog || r_drawfog->integer != 2) &&
		r_drawfog->integer &&
		tess.fogNum &&
		tess.shader->fogPass)
	{
		RB_FogPass(surfaceStreams, ib);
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
