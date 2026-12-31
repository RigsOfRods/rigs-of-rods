//-----------------------------------------------------------------------------
// Program Name: SGXLib_Paged
// Program Desc: PagedGeometry effects for RTSS.
// Program Type: Vertex/Pixel shader
// Language: GLSL / HLSL (unified shader syntax)
//
// 1:1 ports of the vertex shaders PagedGeometry used to generate itself so 
// that RTSS can add lighting, shadows and fog around them.
// All positions and the camera position are in object space.
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
// Trees

// Fade out between the visible and invisible distance (horizontal distance only).
void SGX_Paged_TreeFade(in vec4 position, in vec3 camPos, in float invisibleDist, in float fadeGap, out float fade)
{
	float dist = distance(camPos.xz, position.xz);
	fade = (invisibleDist - dist) / fadeGap;
}

//-----------------------------------------------------------------------------
// Grass

void SGX_Paged_ToObjectSpace(in mat4 invWorld, in vec3 worldPos, out vec3 objPos)
{
	objPos = mul(invWorld, vec4(worldPos, 1.0)).xyz;
}

void SGX_Paged_GrassDistance(in vec4 position, in vec3 camPos, out float dist)
{
	dist = distance(camPos.xz, position.xz);
}

// FADETECH_ALPHA / FADETECH_ALPHAGROW: fully visible up to half of the range, then fades out.
void SGX_Paged_GrassFadeAlpha(in float dist, in float fadeRange, out float alpha)
{
	alpha = 2.0 - (2.0 * dist / fadeRange);
}

// GRASSTECH_SPRITE: the quad's corners are packed in the normal (x = sideways, y = up); turn them to face the camera.
void SGX_Paged_GrassSprite(inout vec4 position, in vec3 camPos, in vec3 corner)
{
	vec3 dirVec = position.xyz - camPos;
	vec3 p = normalize(cross(vec3(0.0, 1.0, 0.0), dirVec));
	position += vec4(p.x * corner.x, corner.y, p.z * corner.x, 0.0);
}

// Wave the top vertices (v == 0) in the breeze.
void SGX_Paged_GrassWave(inout vec4 position, in vec4 origPosition, in vec2 uv, in float time, in float frequency, in vec4 direction)
{
	if (uv.y == 0.0)
	{
		position += direction * sin(time + origPosition.x * frequency);
	}
}

// Flatten the top vertices (v == 0) under vehicles and their trails.
// A strip is 2 vectors: start (w = half width) and end; their y is what the grass gets pressed down to.
void SGX_Paged_GrassPress(inout vec4 position, in vec2 uv, in mat4 world, in float count, in vec4 strips[32])
{
	if (uv.y == 0.0 && count > 0.0)
	{
		vec3 pos = mul(world, position).xyz;
		float pressedY = pos.y;
		vec2 lean = vec2(0.0, 0.0);
		for (int i = 0; i < 16; i++)
		{
			if (float(i) >= count)
				break;
			vec4 start = strips[i * 2];
			vec4 end = strips[i * 2 + 1];
			vec2 dir = end.xz - start.xz;
			float len2 = max(dot(dir, dir), 0.0001);
			float t = clamp(dot(pos.xz - start.xz, dir) / len2, 0.0, 1.0);
			float outside = max(distance(pos.xz, start.xz + dir * t) - start.w, 0.0);
			float limit = mix(start.y, end.y, t) + outside * 2.0;
			if (limit < pressedY)
			{
				pressedY = limit;
				lean = dir / sqrt(len2);
			}
		}
		float pressed = pos.y - pressedY;
		position.xyz += vec3(lean.x * pressed * 0.5, -pressed, lean.y * pressed * 0.5);
	}
}

// Blend the base (bottom vertices) of nearby grass into the terrain.
void SGX_Paged_GrassBlendBase(inout float alpha, in vec2 uv, in float dist, in float fadeRange)
{
	if (uv.y != 0.0)
	{
		alpha = clamp(alpha, 0.0, 1.0) * 4.0 * ((dist / fadeRange) - 0.1);
	}
}

// FADETECH_GROW / FADETECH_ALPHAGROW: sink distant grass into the ground.
void SGX_Paged_GrassGrow(inout vec4 position, in float dist, in float fadeRange, in float grassHeight)
{
	position.y -= grassHeight * clamp((2.0 * dist / fadeRange) - 1.0, 0.0, 1.0);
}

//-----------------------------------------------------------------------------
// Both

// Applies the fade to the final colour - before the alpha test, like the vertex alpha did before.
void SGX_Paged_ApplyFade(in float fade, inout vec4 colour)
{
	colour.a *= clamp(fade, 0.0, 1.0);
}

//-----------------------------------------------------------------------------
// Imposters


// The billboard's normal holds its half width (x), half height (y) and corner index (z); q0..q3 are the corner
// offsets of a quad facing the camera (w = 0).
void SGX_Paged_Sprite(inout vec4 position, in vec3 corner, in vec4 q0, in vec4 q1, in vec4 q2, in vec4 q3)
{
	int i = int(corner.z);
	vec4 q = (i == 0) ? q0 : ((i == 1) ? q1 : ((i == 2) ? q2 : q3));
	position += q * vec4(corner.x, corner.y, corner.x, 0.0);
}
