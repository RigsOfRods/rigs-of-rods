// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

// Ported from DepthComposer.cg

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>
#ifdef EXP_GROUND_FOG
#include "GroundFog_common.glsl"
#endif

OGRE_UNIFORMS(
    SAMPLER2D(screenTexture, 0);
    SAMPLER2D(depthTexture, 1);
#ifdef SKY_DOME_HAZE
    SAMPLER1D(atmRelativeDepth, 2);
#endif
    uniform mat4 invViewProjMatrix;
    // vec3/vec4 to match how Caelum writes them
    uniform vec3 worldCameraPos;
#ifdef EXP_GROUND_FOG
    uniform float groundFogDensity;
    uniform float groundFogVerticalDecay;
    uniform float groundFogBaseLevel;
    uniform vec4 groundFogColour;
#endif
#ifdef SKY_DOME_HAZE
    uniform vec4 hazeColour;
    uniform vec3 sunDirection;
#endif
)

#ifdef SKY_DOME_HAZE
float bias(float b, float x)
{
    return pow(x, log(b) / log(0.5));
}

vec4 sunlightInscatter(vec4 sunColour, float absorption, float incidenceAngleCos, float sunlightScatteringFactor)
{
    float scatteredSunlight = bias(sunlightScatteringFactor * 0.5, incidenceAngleCos);
    sunColour = sunColour * (1.0 - absorption) * vec4(0.9, 0.5, 0.09, 1.0);
    return sunColour * scatteredSunlight;
}

float fogExp(float z, float density)
{
    return 1.0 - clamp(pow(2.71828, -z * density), 0.0, 1.0);
}

vec4 calcHaze(vec3 worldPos, vec3 worldCamPos, vec3 hazeCol, vec3 sunDir)
{
    float haze = length(worldCamPos - worldPos);
    float incidenceAngleCos = dot(-sunDir, normalize(worldPos - worldCamPos));
    float y = -sunDir.y;

    vec4 sunColour = vec4(3.0, 2.5, 1.0, 1.0);
    // Light lost to absorption
    float atmLightAbsorptionFactor = 0.1;
    float fogDensity = 15.0;

    haze = fogExp(haze * 0.005, atmLightAbsorptionFactor);

    float invHazeHeight = 100.0;
    float hazeAbsorption = fogExp(pow(1.0 - y, invHazeHeight), fogDensity);

    if (incidenceAngleCos > 0.0)
    {
        float sunlightScatteringFactor = 0.1;
        // Sunlight lost to scattering
        float sunlightScatteringLossFactor = 0.3;

        vec4 sunlightInscatterColour = sunlightInscatter(
                sunColour,
                clamp((1.0 - texture1D(atmRelativeDepth, y).r) * hazeAbsorption, 0.0, 1.0),
                clamp(incidenceAngleCos, 0.0, 1.0),
                sunlightScatteringFactor) * (1.0 - sunlightScatteringLossFactor);

        hazeCol = hazeCol * (1.0 - sunlightInscatterColour.a) +
                  sunlightInscatterColour.rgb * sunlightInscatterColour.a * haze;
    }

    return vec4(hazeCol, haze);
}
#endif // SKY_DOME_HAZE

MAIN_PARAMETERS
    IN(vec2 oUv0, TEXCOORD0)
MAIN_DECLARATION
{
    vec4 color = texture2D(screenTexture, oUv0);
    float inDepth = texture2D(depthTexture, oUv0).r;

    // Device coords after the perspective divide, back to world space
    vec4 devicePos = vec4(oUv0.x * 2.0 - 1.0, 1.0 - oUv0.y * 2.0, inDepth, 1.0);
    vec4 worldPos = mul(invViewProjMatrix, devicePos);
    worldPos /= worldPos.w;

#ifdef DEBUG_DEPTH_RENDER
    color = worldPos * vec4(0.001, 0.01, 0.001, 1.0);
#endif

#ifdef EXP_GROUND_FOG
    float dist = length(worldCameraPos - worldPos.xyz);
    float fogFactor = ExpGroundFog(dist, worldCameraPos.y, worldPos.y,
            groundFogDensity, groundFogVerticalDecay, groundFogBaseLevel);
    color = mix(color, groundFogColour, fogFactor);
#endif

#ifdef SKY_DOME_HAZE
    vec4 hazeValue = calcHaze(worldPos.xyz, worldCameraPos, hazeColour.rgb, sunDirection);
    color.rgb = mix(color.rgb, hazeValue.rgb, hazeValue.a);
#endif

    gl_FragColor = color;
}
