// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>

MAIN_PARAMETERS
    IN(vec4 out_color, COLOR)
    IN(vec2 out_texcoord, TEXCOORD0)
MAIN_DECLARATION
{
    vec4 starCol = out_color;
    float sqlen = dot(out_texcoord, out_texcoord);

    // A gaussian bell of sorts.
    starCol.a *= 1.5 * exp(-(sqlen * 8.0));

    gl_FragColor = starCol;
}
