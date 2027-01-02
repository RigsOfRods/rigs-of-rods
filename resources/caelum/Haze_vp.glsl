// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>

OGRE_UNIFORMS(
    uniform mat4 worldViewProj;
    uniform vec4 camPos;
    uniform vec3 sunDirection;
)

MAIN_PARAMETERS
    IN(vec4 vertex, POSITION)
    IN(vec4 normal, NORMAL)
    OUT(float haze, TEXCOORD0)
    OUT(vec2 sunlight, TEXCOORD1)
MAIN_DECLARATION
{
	vec3 sunDir = normalize(sunDirection);
	gl_Position = mul(worldViewProj, vertex);
	haze = length(camPos - vertex);
	sunlight.x = dot(-sunDir, normalize(vertex - camPos).xyz);
	sunlight.y = -sunDir.y;
}
