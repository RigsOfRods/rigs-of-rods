// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

// Ported from DepthComposer.cg

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>

OGRE_UNIFORMS(
    uniform mat4 wvpMatrix;
)

MAIN_PARAMETERS
    IN(vec4 vertex, POSITION)
#ifdef ALPHA_REJECTION
    IN(vec4 uv0, TEXCOORD0)
    OUT(vec4 oUv, TEXCOORD0)
    OUT(vec4 magic, TEXCOORD1)
#else
    OUT(vec4 magic, TEXCOORD0)
#endif
MAIN_DECLARATION
{
    gl_Position = mul(wvpMatrix, vertex);
    // z/w is computed per pixel from this
    magic = gl_Position;
#ifdef ALPHA_REJECTION
    oUv = uv0;
#endif
}
