#============================================================================
# Copyright (C) 2013 - 2018, OpenJK contributors
#
# This file is part of the OpenJK source code.
#
# OpenJK is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License version 2 as
# published by the Free Software Foundation.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, see <http://www.gnu.org/licenses/>.
#============================================================================

# Make sure the user is not executing this script directly
if(NOT InOpenJK)
	message(FATAL_ERROR "Use the top-level cmake script!")
endif(NOT InOpenJK)

# Check for dependencies first

set(MPTheiaRendererIncludeDirectories ${MPDir})
set(MPTheiaRendererIncludeDirectories
	${MPTheiaRendererIncludeDirectories}
	${SharedDir}
	${MPDir}
	"${MPDir}/rd-theia"
	"${GSLIncludeDirectory}"
	)

set(MPTheiaRendererFiles
	"${MPDir}/rd-theia/G2_API.cpp"
	"${MPDir}/rd-theia/G2_bolts.cpp"
	"${MPDir}/rd-theia/G2_bones.cpp"
	"${MPDir}/rd-theia/G2_misc.cpp"
	"${MPDir}/rd-theia/G2_surfaces.cpp"
	"${MPDir}/rd-theia/tr_backend.cpp"
	"${MPDir}/rd-theia/tr_bsp.cpp"
	"${MPDir}/rd-theia/tr_cmds.cpp"
	"${MPDir}/rd-theia/tr_curve.cpp"
	"${MPDir}/rd-theia/tr_decals.cpp"
	"${MPDir}/rd-theia/tr_ghoul2.cpp"
	"${MPDir}/rd-theia/tr_glsl.cpp"
	"${MPDir}/rd-theia/tr_gpu.cpp"
	"${MPDir}/rd-theia/tr_image.cpp"
	"${MPDir}/rd-theia/tr_init.cpp"
	"${MPDir}/rd-theia/tr_light.cpp"
	"${MPDir}/rd-theia/tr_local.h"
	"${MPDir}/rd-theia/tr_main.cpp"
	"${MPDir}/rd-theia/tr_marks.cpp"
	"${MPDir}/rd-theia/tr_mesh.cpp"
	"${MPDir}/rd-theia/tr_model.cpp"
	"${MPDir}/rd-theia/tr_quicksprite.cpp"
	"${MPDir}/rd-theia/tr_quicksprite.h"
	"${MPDir}/rd-theia/tr_scene.cpp"
	"${MPDir}/rd-theia/tr_shade.cpp"
	"${MPDir}/rd-theia/tr_shade_calc.cpp"
	"${MPDir}/rd-theia/tr_shader.cpp"
	"${MPDir}/rd-theia/tr_shadows.cpp"
	"${MPDir}/rd-theia/tr_skin.cpp"
	"${MPDir}/rd-theia/tr_sky.cpp"
	"${MPDir}/rd-theia/tr_subs.cpp"
	"${MPDir}/rd-theia/tr_surface.cpp"
	"${MPDir}/rd-theia/tr_surfacesprites.cpp"
	"${MPDir}/rd-theia/tr_world.cpp"
	"${MPDir}/rd-theia/tr_WorldEffects.cpp"
	"${MPDir}/rd-theia/tr_WorldEffects.h"
	)
source_group("renderer" FILES ${MPTheiaRendererFiles})

# GLSL sources, embedded into the renderer at build time. Debug builds also
# default r_glslPath to this directory, so glsl_reload picks up edits.
set(MPTheiaGLSLDir "${MPDir}/rd-theia/glsl")
file(GLOB MPTheiaGLSLFiles CONFIGURE_DEPENDS
	"${MPTheiaGLSLDir}/*.glsl"
	"${MPTheiaGLSLDir}/*.vert"
	"${MPTheiaGLSLDir}/*.frag"
	"${MPTheiaGLSLDir}/*.compute")
source_group("renderer\\glsl" FILES ${MPTheiaGLSLFiles})
set(MPTheiaGLSLEmbedded "${CMAKE_CURRENT_BINARY_DIR}/theia_glsl.cpp")
add_custom_command(
	OUTPUT ${MPTheiaGLSLEmbedded}
	COMMAND ${CMAKE_COMMAND}
		"-DOUTPUT=${MPTheiaGLSLEmbedded}"
		"-DINPUTS=${MPTheiaGLSLFiles}"
		-P "${MPTheiaGLSLDir}/embed.cmake"
	DEPENDS ${MPTheiaGLSLFiles} "${MPTheiaGLSLDir}/embed.cmake"
	COMMENT "Embedding rd-theia GLSL sources"
	VERBATIM)
set(MPTheiaRendererFiles ${MPTheiaRendererFiles} ${MPTheiaGLSLFiles} ${MPTheiaGLSLEmbedded})

set(MPTheiaRendererGhoul2Files
	"${MPDir}/ghoul2/g2_local.h"
	"${MPDir}/ghoul2/ghoul2_shared.h"
	"${MPDir}/ghoul2/G2_gore.cpp"
	"${MPDir}/ghoul2/G2_gore.h")
source_group("ghoul2" FILES ${MPTheiaRendererGhoul2Files})
set(MPTheiaRendererFiles ${MPTheiaRendererFiles} ${MPTheiaRendererGhoul2Files})

set(MPTheiaRendererRdCommonFiles
	"${MPDir}/rd-common/mdx_format.h"
	"${MPDir}/rd-common/tr_common.h"
	"${MPDir}/rd-common/tr_font.cpp"
	"${MPDir}/rd-common/tr_font.h"
	"${MPDir}/rd-common/tr_image_load.cpp"
	"${MPDir}/rd-common/tr_image_jpg.cpp"
	"${MPDir}/rd-common/tr_image_tga.cpp"
	"${MPDir}/rd-common/tr_image_png.cpp"
	"${MPDir}/rd-common/tr_noise.cpp"
	"${MPDir}/rd-common/tr_public.h"
	"${MPDir}/rd-common/tr_types.h")
source_group("rd-common" FILES ${MPTheiaRendererRdCommonFiles})
set(MPTheiaRendererFiles ${MPTheiaRendererFiles} ${MPTheiaRendererRdCommonFiles})

set(MPTheiaRendererGladFiles
	"${OpenJKLibDir}/glad/include/glad/gl.h"
	"${OpenJKLibDir}/glad/include/KHR/khrplatform.h"
	"${OpenJKLibDir}/glad/src/gl.c")
source_group("glad" FILES ${MPTheiaRendererGladFiles})
set(MPTheiaRendererFiles ${MPTheiaRendererFiles} ${MPTheiaRendererGladFiles})
list(APPEND MPTheiaRendererIncludeDirectories "${OpenJKLibDir}/glad/include")

set(MPTheiaRendererCommonFiles
	"${MPDir}/qcommon/matcomp.cpp"
	"${MPDir}/qcommon/q_shared.cpp"

	${SharedCommonFiles})
source_group("common" FILES ${MPTheiaRendererCommonFiles})
set(MPTheiaRendererFiles ${MPTheiaRendererFiles} ${MPTheiaRendererCommonFiles})

set(MPTheiaRendererCommonSafeFiles
	${SharedCommonSafeFiles}
	)
source_group("common/safe" FILES ${MPTheiaRendererCommonSafeFiles})
set(MPTheiaRendererFiles ${MPTheiaRendererFiles} ${MPTheiaRendererCommonSafeFiles})

# Transparently use either bundled or system libjpeg.
list(APPEND MPTheiaRendererIncludeDirectories ${JPEG_INCLUDE_DIR})
list(APPEND MPTheiaRendererLibraries          ${JPEG_LIBRARIES})

# Transparently use either bundled or system libpng.  Order is important --
# libpng used zlib, so it must come before it on the linker command line.
list(APPEND MPTheiaRendererIncludeDirectories ${PNG_INCLUDE_DIRS})
list(APPEND MPTheiaRendererLibraries          ${PNG_LIBRARIES})

# Transparently use either bundled or system zlib.
list(APPEND MPTheiaRendererIncludeDirectories ${ZLIB_INCLUDE_DIR})
list(APPEND MPTheiaRendererLibraries          ${ZLIB_LIBRARIES})

# Transparently use our bundled minizip.
list(APPEND MPTheiaRendererIncludeDirectories ${MINIZIP_INCLUDE_DIRS})
list(APPEND MPTheiaRendererLibraries          ${MINIZIP_LIBRARIES})

# No OpenGL link dependency: glad loads every entry point through ri.GL_GetProcAddress.

set(MPTheiaRendererIncludeDirectories ${MPTheiaRendererIncludeDirectories} ${OpenJKLibDir})
add_library(${MPTheiaRenderer} SHARED ${MPTheiaRendererFiles})

if(NOT MSVC)
	# remove "lib" prefix for .so/.dylib files
	set_target_properties(${MPTheiaRenderer} PROPERTIES PREFIX "")
endif()

if(WIN32)
	install(TARGETS ${MPTheiaRenderer}
		RUNTIME
		DESTINATION ${JKAInstallDir}
		COMPONENT ${JKAMPClientComponent})
else(WIN32)
	if(MakeApplicationBundles AND BuildMPEngine)
		install(TARGETS ${MPTheiaRenderer}
			LIBRARY
			DESTINATION "${JKAInstallDir}/${MPEngine}.app/Contents/MacOS/"
			COMPONENT ${JKAMPClientComponent})
	else()
		install(TARGETS ${MPTheiaRenderer}
			LIBRARY
			DESTINATION ${JKAInstallDir}
			COMPONENT ${JKAMPClientComponent})
	endif()
endif()

set_target_properties(${MPTheiaRenderer} PROPERTIES COMPILE_DEFINITIONS "${SharedDefines}")
target_compile_definitions(${MPTheiaRenderer} PRIVATE "THEIA_GLSL_SOURCE_DIR=\"${MPTheiaGLSLDir}\"")

# Hide symbols not explicitly marked public.
set_property(TARGET ${MPTheiaRenderer} APPEND PROPERTY COMPILE_OPTIONS ${OPENJK_VISIBILITY_FLAGS})

set_target_properties(${MPTheiaRenderer} PROPERTIES INCLUDE_DIRECTORIES "${MPTheiaRendererIncludeDirectories}")
set_target_properties(${MPTheiaRenderer} PROPERTIES PROJECT_LABEL "MP Theia Renderer")
set_target_properties(${MPTheiaRenderer} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(${MPTheiaRenderer} ${MPTheiaRendererLibraries})
