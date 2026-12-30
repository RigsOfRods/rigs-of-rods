// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

// Ported from CaelumLayeredClouds.cg

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>

OGRE_UNIFORMS(
    uniform mat4 worldViewProj;
    uniform mat4 worldMatrix;
    uniform mat4 projMatrix;
    uniform float farClipDistance;
    uniform vec3 sunDirection;
)

MAIN_PARAMETERS
    IN(vec4 vertex, POSITION)
    IN(vec2 uv0, TEXCOORD0)
    OUT(vec2 oUv, TEXCOORD0)
    OUT(vec3 relPosition, TEXCOORD1)
    OUT(float sunGlow, TEXCOORD2)
    OUT(vec4 worldPosition, TEXCOORD3)
MAIN_DECLARATION
{
    gl_Position = mul(worldViewProj, vertex);

    // The layer reaches far beyond the far clip, squeeze its depth to fit (1.1 leaves room for rounding errors)
    if (farClipDistance > 0.0)
        gl_Position.z += mul(projMatrix, vec4(0.0, 0.0, 0.0, 1.0)).z * gl_Position.w * 1.1 / farClipDistance;

    worldPosition = mul(worldMatrix, vertex);
    oUv = uv0;

    // View direction
    relPosition = normalize(vertex.xyz);

    // 1 next to the sun, -1 opposite to it
    sunGlow = dot(relPosition, normalize(-sunDirection));
}
