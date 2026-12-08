//-----------------------------------------------------------------------------
// Program Name: SGXLib_NiceMetal
// Program Desc: RoR classic vehicle shading, used by the RoR/NiceMetal sub render state.
// Program Type: Vertex/Pixel shader
// Language: GLSL / HLSL (unified shader syntax)
//
// Remakes the legacy nicemetal.cg and AurigaMatPaint.cg looks. How they compare
// with the Cg originals is described in source/main/gfx/RTSSNiceMetal.h.
// The vertex color holds per node flags from FlexBody::updateBlend(): alpha = damaged, blue = wet.
//-----------------------------------------------------------------------------

// Damage/wetness weights of the original Cg shader
#define NICEMETAL_WET_DARKEN  0.333333
#define NICEMETAL_WET_SHINE   0.333333
#define NICEMETAL_DAMAGE_DULL 0.5

void SGX_NiceMetal_Surface(in vec4 diffuseSample,
                           in vec4 damageSample,
                           in vec4 vertexFlags,
                           out vec4 surface)
{
	surface = mix(diffuseSample, damageSample, vertexFlags.a);
	surface.rgb *= 1.0 - vertexFlags.b * NICEMETAL_WET_DARKEN;
}

// Per channel and unclamped like the original, so a wet surface goes above 1 and brightens the reflection
void SGX_NiceMetal_Mask(in vec4 specularSample,
                        in vec4 vertexFlags,
                        out vec3 mask)
{
	mask = specularSample.rgb
	     + vertexFlags.b * NICEMETAL_WET_SHINE
	     - vertexFlags.a * NICEMETAL_DAMAGE_DULL;
}

void SGX_NiceMetal_WorldSpace(in mat4 mWorld,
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

void SGX_NiceMetal_Reflect(in vec3 worldNormal,
                           in vec3 worldEyeDir,
                           out vec3 reflectDir)
{
	reflectDir = reflect(normalize(worldEyeDir), normalize(worldNormal));
	// Cube map handedness, like the original
	reflectDir.z *= -1.0;
}

// The reflection goes into the specular slot, which RTSS adds at the end (the old additive second pass)
void SGX_NiceMetal_Combine(in vec4 surface,
                           in vec3 mask,
                           in vec3 reflectMask,
                           in vec4 reflectionSample,
                           inout vec4 litDiffuse,
                           inout vec4 specular)
{
	vec3 base = litDiffuse.rgb * surface.rgb;
	litDiffuse.rgb = mix(base, specular.rgb, mask);
	specular.rgb = reflectionSample.rgb * reflectMask;
}
