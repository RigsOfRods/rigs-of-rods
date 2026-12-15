// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

// Ported from CaelumGroundFog.cg

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>
#include "GroundFog_common.glsl"

OGRE_UNIFORMS(
    uniform vec3 camPos;
    uniform vec4 fogColour;
    uniform float fogDensity;
    uniform float fogVerticalDecay;
    uniform float fogGroundLevel;
)

MAIN_PARAMETERS
    IN(vec4 worldPos, TEXCOORD0)
MAIN_DECLARATION
{
    float dist = length(camPos - worldPos.xyz);
    float fog = ExpGroundFog(dist, camPos.y, worldPos.y, fogDensity, fogVerticalDecay, fogGroundLevel);
    gl_FragColor = vec4(fogColour.rgb, fog);
}
