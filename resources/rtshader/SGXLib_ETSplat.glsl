//-----------------------------------------------------------------------------
// Program Name: SGXLib_ETSplat
// Program Desc: Texture splatting of old Editable Terrain (ET) materials for RTSS.
// Program Type: Pixel shader
// Language: GLSL / HLSL (unified shader syntax)
//
// Old ET materials did this in Cg which OGRE 14 can't run.
// colour = sum of splat[3c+k](uv * splatScale) * coverage[c](uv).k
// Lighting, shadows and fog are regular RTSS, see RoR::ETSplatSubRenderState.
//-----------------------------------------------------------------------------

void SGX_ETSplat_ScaleUV(in vec2 uv, in vec2 scale, out vec2 splatUV)
{
	splatUV = uv * scale;
}

void SGX_ETSplat_Coverage(in sampler2D covMap, in vec2 uv, out vec3 coverage)
{
	coverage = texture2D(covMap, uv).rgb;
}

void SGX_ETSplat_Add(in sampler2D splat, in vec2 splatUV, in float weight, inout vec4 colour)
{
	colour += texture2D(splat, splatUV) * weight;
}

// Same as a modulated texture unit, ET multiplied the lit colour by the splat
void SGX_ETSplat_Apply(in vec4 splatColour, inout vec4 diffuse)
{
	diffuse.rgb *= splatColour.rgb;
}
