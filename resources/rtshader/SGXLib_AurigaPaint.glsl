//-----------------------------------------------------------------------------
// Program Name: SGXLib_AurigaPaint
// Program Desc: RoR AurigaMatPaint clear coat, used by the RoR/AurigaPaint sub render state.
// Program Type: Vertex/Pixel shader
// Language: GLSL / HLSL (unified shader syntax)
//
// Remakes the legacy AurigaMatPaint.cg look. How it compares with the Cg original is
// described in source/main/gfx/RTSSAurigaPaint.h.
//-----------------------------------------------------------------------------

void SGX_AurigaPaint_WorldSpace(in mat4 mWorld,
                                in mat4 mWorldIT,
                                in vec3 vCamPos,
                                in vec3 vNormal,
                                in vec4 vPos,
                                out vec3 worldNormal,
                                out vec3 worldEyeDir)
{
	worldNormal = mul(mWorldIT, vec4(vNormal, 0.0)).xyz;
	worldEyeDir = mul(mWorld, vPos).xyz - vCamPos;
}

void SGX_AurigaPaint_Reflect(in vec3 worldNormal,
                             in vec3 worldEyeDir,
                             out vec3 reflectDir)
{
	reflectDir = reflect(normalize(worldEyeDir), normalize(worldNormal));
	// Cube map handedness, like the original
	reflectDir.z *= -1.0;
}

// litDiffuse arrives with RTSS ambient + diffuse lighting, specular with the sharp highlight (shininess 300)
void SGX_AurigaPaint_Combine(in vec4 tex,
                             in vec4 specMap,
                             in vec3 worldNormal,
                             in vec3 worldEyeDir,
                             in vec4 reflectionSample,
                             in vec4 ambient,
                             inout vec4 litDiffuse,
                             in vec4 specular)
{
	vec3 N = normalize(worldNormal);
	vec3 I = normalize(worldEyeDir);
	float reflectivity = tex.a * pow(1.0 + 0.5 * dot(N, I), 4.0);
	vec3 reflection = mix(reflectionSample.rgb * specMap.rgb, reflectionSample.rgb, reflectivity);
	vec3 broad = specMap.rgb * pow(max(specular.rgb, vec3(0.0, 0.0, 0.0)), vec3(0.1, 0.1, 0.1));
	// RTSS lighting already has the ambient once, the original adds half of it more on top faces
	vec3 color = litDiffuse.rgb * tex.rgb + tex.rgb * ambient.rgb * 0.5 * N.y + broad;
	litDiffuse.rgb = mix(color, reflection, reflectivity);
	litDiffuse.a = 1.0;
}
