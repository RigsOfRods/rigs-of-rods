// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

// Ported from DepthComposer.cg

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>

#ifdef ALPHA_REJECTION
OGRE_UNIFORMS(
    SAMPLER2D(mainTex, 0);
)
#endif

MAIN_PARAMETERS
#ifdef ALPHA_REJECTION
    IN(vec4 oUv, TEXCOORD0)
    IN(vec4 magic, TEXCOORD1)
#else
    IN(vec4 magic, TEXCOORD0)
#endif
MAIN_DECLARATION
{
    float depth = magic.z / magic.w;
#ifdef ALPHA_REJECTION
    gl_FragColor = vec4(depth, depth, depth, texture2D(mainTex, oUv.xy).a);
#else
    gl_FragColor = vec4(depth, depth, depth, depth);
#endif
}
