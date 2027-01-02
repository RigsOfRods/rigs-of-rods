// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

OGRE_NATIVE_GLSL_VERSION_DIRECTIVE
#include <OgreUnifiedShader.h>

OGRE_UNIFORMS(
    uniform mat4 worldviewproj_matrix;
)

MAIN_PARAMETERS
    IN(vec4 vertex, POSITION)
    OUT(vec2 out_uv0, TEXCOORD0)
MAIN_DECLARATION
{
    // Use standard transform.
    gl_Position = mul(worldviewproj_matrix, vertex);

    // Convert to image-space
    vec4 tmp_pos = vertex;
    tmp_pos.xy = sign(vertex.xy);
    out_uv0 = (vec2(tmp_pos.x, -tmp_pos.y) + 1.0) * 0.5;    
}
