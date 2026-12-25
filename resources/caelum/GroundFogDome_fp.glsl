// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

// Ported from CaelumGroundFog.cg

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>
#include "GroundFog_common.glsl"

OGRE_UNIFORMS(
    // The dome moves with the camera, so the height comes in separately
    uniform float cameraHeight;
    uniform vec4 fogColour;
    uniform float fogDensity;
    uniform float fogVerticalDecay;
    uniform float fogGroundLevel;
)

MAIN_PARAMETERS
    IN(vec3 relPosition, TEXCOORD0)
MAIN_DECLARATION
{
    float invSinView = 1.0 / relPosition.y;
    float aFog;
    if (fogVerticalDecay < 1e-7)
    {
        // Zero decay would fog everything, so it means off
        aFog = 0.0;
    }
    else if (invSinView < 0.0)
    {
        // Looking down
        aFog = 1.0;
    }
    else
    {
        aFog = saturate(ExpGroundFogInf(invSinView, cameraHeight, fogDensity, fogVerticalDecay, fogGroundLevel));
    }
    gl_FragColor = vec4(fogColour.rgb, aFog);
}
