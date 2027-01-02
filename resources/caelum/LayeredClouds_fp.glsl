// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

// Ported from CaelumLayeredClouds.cg

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>

OGRE_UNIFORMS(
    SAMPLER2D(cloud_shape1, 0);
    SAMPLER2D(cloud_shape2, 1);
    SAMPLER2D(cloud_detail, 2);

    uniform float cloudMassInvScale;
    uniform float cloudDetailInvScale;
    // vec3 because Caelum writes these as Vector3
    uniform vec3 cloudMassOffset;
    uniform vec3 cloudDetailOffset;
    uniform float cloudMassBlend;
    uniform float cloudDetailBlend;
    uniform float cloudCoverageThreshold;
    uniform vec4 sunLightColour;
    uniform vec4 sunSphereColour;
    uniform vec4 fogColour;
    uniform vec3 sunDirection;
    uniform float cloudSharpness;
    uniform float cloudThickness;
    uniform vec3 camera_position;
    uniform vec3 fadeDistMeasurementVector;
    uniform float layerHeight;
    uniform float cloudUVFactor;
    uniform float heightRedFactor;
    uniform float nearFadeDist;
    uniform float farFadeDist;
)

// Cloud layer intensity at a point
float cloudIntensity(vec2 pos)
{
    vec2 finalMassOffset = cloudMassOffset.xy + pos;
    float aCloud = mix(texture2D(cloud_shape1, finalMassOffset * cloudMassInvScale).r,
                       texture2D(cloud_shape2, finalMassOffset * cloudMassInvScale).r,
                       cloudMassBlend);
    float aDetail = texture2D(cloud_detail, (cloudDetailOffset.xy + pos) * cloudDetailInvScale).r;
    aCloud = (aCloud + aDetail * cloudDetailBlend) / (1.0 + cloudDetailBlend);
    return max(0.0, aCloud - cloudCoverageThreshold);
}

vec3 yuvFromRgb(vec3 col)
{
    return vec3(dot(col, vec3(0.299, 0.587, 0.114)),
                dot(col, vec3(-0.14713, -0.28886, 0.436)),
                dot(col, vec3(0.615, -0.51499, -0.10001)));
}

vec3 rgbFromYuv(vec3 col)
{
    return vec3(dot(col, vec3(1.0, 0.0, 1.13983)),
                dot(col, vec3(1.0, -0.39465, -0.58060)),
                dot(col, vec3(1.0, 2.03211, 0.0)));
}

// Brightness of col1 with the hue of col2
vec3 magicColorMix(vec3 col1, vec3 col2)
{
    return saturate(rgbFromYuv(vec3(yuvFromRgb(col1).x, yuvFromRgb(col2).yz)));
}

MAIN_PARAMETERS
    IN(vec2 oUv, TEXCOORD0)
    IN(vec3 relPosition, TEXCOORD1)
    IN(float sunGlow, TEXCOORD2)
    IN(vec4 worldPosition, TEXCOORD3)
MAIN_DECLARATION
{
    vec2 uv = oUv * cloudUVFactor;

    float intensity = cloudIntensity(uv);

    // Opacity is exponential
    float aCloud = saturate(exp(cloudSharpness * intensity) - 1.0);

    float shine = pow(saturate(sunGlow), 8.0) / 4.0;
    vec3 sunColour = sunLightColour.rgb * 1.5;
    vec3 cloudColour = fogColour.rgb * (1.0 - intensity / 3.0);
    float thickness = saturate(0.8 - exp(-cloudThickness * (intensity + 0.2 - shine)));
    vec4 col = vec4(mix(sunColour, cloudColour, thickness), aCloud);

    col.r += layerHeight / heightRedFactor;

    float dist = length((worldPosition.xyz - camera_position) * fadeDistMeasurementVector);
    float aMod = 1.0;
    if (dist > nearFadeDist)
    {
        aMod = saturate((farFadeDist - dist) / (farFadeDist - nearFadeDist));
    }
    float alpha = col.a * aMod;

    vec3 cloudDir = normalize(vec3(worldPosition.x, layerHeight, worldPosition.y) - camera_position);
    float angleDiff = saturate(dot(cloudDir, normalize(sunDirection)));
    vec3 lCol = mix(col.rgb, magicColorMix(col.rgb, sunSphereColour.rgb), angleDiff);
    gl_FragColor = vec4(mix(lCol, col.rgb, alpha), alpha);
}
