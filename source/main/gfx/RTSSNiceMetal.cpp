/*
    This source file is part of Rigs of Rods
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer
    Copyright 2013-2026 Petr Ohlidal

    For more information, see http://www.rigsofrods.org/

    Rigs of Rods is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License version 3, as
    published by the Free Software Foundation.

    Rigs of Rods is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Rigs of Rods. If not, see <http://www.gnu.org/licenses/>.
*/

#include "RTSSNiceMetal.h"

#include "Application.h"
#include "RTSSManager.h"

#include <OgreMaterialManager.h>
#include <OgrePass.h>
#include <OgreTechnique.h>
#include <OgreShaderFFPRenderState.h>
#include <OgreShaderGenerator.h>
#include <OgreShaderProgram.h>
#include <OgreShaderProgramSet.h>

using namespace Ogre;
using namespace Ogre::RTShader;
using namespace RoR;

/*static*/ const String NiceMetalSubRenderState::Type = "RoR/NiceMetal";

// Varyings private to this effect (RTSSPaged uses SPC_CUSTOM_CONTENT_BEGIN + 20 and up)
static const int NICEMETAL_VERTEX_FLAGS  = Parameter::SPC_CUSTOM_CONTENT_BEGIN + 1;
static const int NICEMETAL_WORLD_NORMAL  = Parameter::SPC_CUSTOM_CONTENT_BEGIN + 2;
static const int NICEMETAL_WORLD_EYE_DIR = Parameter::SPC_CUSTOM_CONTENT_BEGIN + 3;

// Name of the rescue technique when the old program read the vertex flags, clones keep it
static const char* VERTEX_FLAGS_TECHNIQUE = "RoR/OldCg/VertexFlags";
static const char* FLEXBODY_VARIANT_SUFFIX = "/FlexBody";

// ----------------------------------------------------------------------------
// NiceMetal

void NiceMetal::ApplyToManagedMaterial(const MaterialPtr& mat, bool transparent, bool is_flexbody)
{
    Technique* tech = mat->getTechnique("BaseTechnique");
    Pass* pass = (tech) ? tech->getPass("BaseRender") : nullptr;
    if (!pass)
        return;

    // Plain diffuse needs nothing special, the regular RTSS shading does it
    if (!pass->getTextureUnitState("Specular_Map") && !pass->getTextureUnitState("Dmg_Diffuse_Map"))
        return;

    Apply(*mat, tech, transparent, is_flexbody);
}

bool NiceMetal::ApplyToRescuedMaterial(Material& mat, Technique* rescue, bool transparent, bool vertex_flags)
{
    Pass* pass = rescue->getPass(0);
    if (!pass->getTextureUnitState("Specular_Map") && !pass->getTextureUnitState("Reflect_Map"))
        return false;

    pass->setShininess(127.f); // Exponent of the old shaders
    if (vertex_flags)
        rescue->setName(VERTEX_FLAGS_TECHNIQUE);
    // Props using the material have no vertex colors, so the flags only go on the flexbody copy
    return Apply(mat, rescue, transparent, /*is_flexbody=*/false);
}

MaterialPtr NiceMetal::GetFlexbodyVariant(const MaterialPtr& mat)
{
    if (!mat || !mat->getTechnique(VERTEX_FLAGS_TECHNIQUE))
        return mat;

    const String name = mat->getName() + FLEXBODY_VARIANT_SUFFIX;
    MaterialPtr variant = MaterialManager::getSingleton().getByName(name, mat->getGroup());
    if (variant)
        return variant;

    ShaderGenerator& shadergen = ShaderGenerator::getSingleton();
    RenderState* render_state = shadergen.getRenderState(MSN_SHADERGEN, *mat, 0);
    SubRenderState* template_srs = render_state ? render_state->getSubRenderState(NiceMetalSubRenderState::Type) : nullptr;
    if (!template_srs)
        return mat;

    // A plain clone without RTSS techniques, the sub render state is added again with the flags on
    variant = mat->clone(name);
    for (int i = (int)variant->getNumTechniques() - 1; i >= 0; i--)
    {
        if (variant->getTechnique(i)->getSchemeName() == MSN_SHADERGEN)
            variant->removeTechnique(i);
    }
    SubRenderState* srs = shadergen.createSubRenderState(NiceMetalSubRenderState::Type);
    srs->copyFrom(*template_srs);
    srs->setParameter("is_flexbody", "true");
    if (!RTSSManager::AddSubRenderState(variant, 0, srs))
    {
        MaterialManager::getSingleton().remove(variant);
        return mat;
    }
    return variant;
}

bool NiceMetal::Apply(Material& mat, Technique* tech, bool transparent, bool is_flexbody)
{
    // The sub render state samples the textures itself, keep FFPTexturing off them
    for (TextureUnitState* tus : tech->getPass(0)->getTextureUnitStates())
        ShaderGenerator::_markNonFFP(tus);

    // Premultiplied alpha, so the reflection adds on glass in full like the old separate additive pass
    Pass* pass = tech->getPass(0);
    const bool premultiplied = transparent
        && pass->getSourceBlendFactor() == SBF_SOURCE_ALPHA && pass->getDestBlendFactor() == SBF_ONE_MINUS_SOURCE_ALPHA;
    if (premultiplied)
        pass->setSceneBlending(SBF_ONE, SBF_ONE_MINUS_SOURCE_ALPHA);

    SubRenderState* srs = ShaderGenerator::getSingleton().createSubRenderState(NiceMetalSubRenderState::Type);
    srs->setParameter("transparent", transparent ? "true" : "false");
    srs->setParameter("premultiplied", premultiplied ? "true" : "false");
    srs->setParameter("is_flexbody", is_flexbody ? "true" : "false");
    MaterialPtr mat_ptr = MaterialManager::getSingleton().getByName(mat.getName(), mat.getGroup());
    return mat_ptr && RTSSManager::AddSubRenderState(mat_ptr, 0, srs);
}

// ----------------------------------------------------------------------------
// NiceMetalSubRenderState

int NiceMetalSubRenderState::getExecutionOrder() const
{
    return FFP_TEXTURING;
}

void NiceMetalSubRenderState::copyFrom(const SubRenderState& rhs)
{
    const auto& other = static_cast<const NiceMetalSubRenderState&>(rhs);
    m_env_map_name = other.m_env_map_name;
    m_transparent = other.m_transparent;
    m_premultiplied = other.m_premultiplied;
    m_is_flexbody = other.m_is_flexbody;
}

bool NiceMetalSubRenderState::setParameter(const String& name, const String& value)
{
    if (name == "env_map")
    {
        m_env_map_name = value;
        return true;
    }
    if (name == "transparent")
        return StringConverter::parse(value, m_transparent);
    if (name == "premultiplied")
        return StringConverter::parse(value, m_premultiplied);
    if (name == "is_flexbody")
        return StringConverter::parse(value, m_is_flexbody);
    return false;
}

bool NiceMetalSubRenderState::preAddToRenderState(const RenderState* renderState, Pass* srcPass, Pass* dstPass)
{
    for (unsigned short i = 0; i < srcPass->getNumTextureUnitStates(); ++i)
    {
        const String& tu_name = srcPass->getTextureUnitState(i)->getName();
        if (tu_name == "Diffuse_Map")          { m_diffuse_sampler = i; }
        else if (tu_name == "Dmg_Diffuse_Map") { m_damage_sampler = m_is_flexbody ? i : -1; } // Without flags it would never show
        else if (tu_name == "Specular_Map")    { m_specular_sampler = i; }
        else if (tu_name == "Reflect_Map")     { m_reflect_sampler = i; }
    }

    if (m_diffuse_sampler < 0)
    {
        LogManager::getSingleton().logError("RoR/NiceMetal: pass '" + srcPass->getName() + "' has no 'Diffuse_Map' texture unit");
        return false;
    }

    if (m_specular_sampler >= 0 || m_reflect_sampler >= 0)
    {
        TextureUnitState* env_tus = dstPass->createTextureUnitState();
        env_tus->setTextureName(m_env_map_name, TEX_TYPE_CUBE_MAP);
        env_tus->setTextureAddressingMode(TextureUnitState::TAM_CLAMP);
        m_env_sampler = dstPass->getNumTextureUnitStates() - 1;
    }
    return true;
}

bool NiceMetalSubRenderState::createCpuSubPrograms(ProgramSet* programSet)
{
    Program* vsProgram = programSet->getCpuProgram(GPT_VERTEX_PROGRAM);
    Function* vsMain = vsProgram->getEntryPointFunction();
    Program* psProgram = programSet->getCpuProgram(GPT_FRAGMENT_PROGRAM);
    Function* psMain = psProgram->getEntryPointFunction();

    psProgram->addDependency("SGXLib_NiceMetal");

    // Texture coordinates
    auto vsOutTexcoord = vsMain->getOutputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
    ParameterPtr vsInTexcoord;
    if (!vsOutTexcoord)
    {
        vsInTexcoord = vsMain->resolveInputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
        vsOutTexcoord = vsMain->resolveOutputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
    }
    auto psInTexcoord = psMain->resolveInputParameter(vsOutTexcoord);

    // Vertex color holds damage/wetness flags and is kept away from lighting, it's zero (undamaged, dry) without vertex colors
    // D3D9 fits only 10 varyings, so with a reflection the flags travel in the unused W of its varyings
    const bool pack_flags = m_is_flexbody && m_env_sampler >= 0;
    ParameterPtr psInVertexFlags, vsInVertexFlags, vsOutVertexFlags;
    if (m_is_flexbody)
        vsInVertexFlags = vsMain->resolveInputParameter(Parameter::SPC_COLOR_DIFFUSE, GCT_FLOAT4);
    if (m_is_flexbody && !pack_flags)
    {
        vsOutVertexFlags = vsMain->resolveOutputParameter(NICEMETAL_VERTEX_FLAGS, GCT_FLOAT4);
        psInVertexFlags = psMain->resolveInputParameter(vsOutVertexFlags);
    }
    else
    {
        psInVertexFlags = psMain->resolveLocalParameter(GCT_FLOAT4, "nicemetalFlags");
    }

    auto vstage = vsMain->getStage(FFP_VS_TEXTURING);
    if (vsInTexcoord)
        vstage.assign(vsInTexcoord, vsOutTexcoord);
    if (vsOutVertexFlags)
        vstage.assign(vsInVertexFlags, vsOutVertexFlags);

    // World space normal and eye direction for the reflection
    ParameterPtr psInWorldNormal, psInWorldEyeDir;
    if (m_env_sampler >= 0)
    {
        auto vsInPosition = vsMain->resolveInputParameter(Parameter::SPC_POSITION_OBJECT_SPACE);
        auto vsInNormal = vsMain->resolveInputParameter(Parameter::SPC_NORMAL_OBJECT_SPACE);
        auto worldMatrix = vsProgram->resolveParameter(GpuProgramParameters::ACT_WORLD_MATRIX);
        auto worldITMatrix = vsProgram->resolveParameter(GpuProgramParameters::ACT_INVERSE_TRANSPOSE_WORLD_MATRIX);
        auto camPosition = vsProgram->resolveParameter(GpuProgramParameters::ACT_CAMERA_POSITION);
        auto vsOutWorldNormal = vsMain->resolveOutputParameter(NICEMETAL_WORLD_NORMAL, pack_flags ? GCT_FLOAT4 : GCT_FLOAT3);
        auto vsOutWorldEyeDir = vsMain->resolveOutputParameter(NICEMETAL_WORLD_EYE_DIR, pack_flags ? GCT_FLOAT4 : GCT_FLOAT3);

        vsProgram->addDependency("SGXLib_NiceMetal");
        vstage.callFunction("SGX_NiceMetal_WorldSpace",
            {In(worldMatrix), In(worldITMatrix), In(camPosition).xyz(), In(vsInNormal), In(vsInPosition),
             Out(vsOutWorldNormal).xyz(), Out(vsOutWorldEyeDir).xyz()});
        if (pack_flags)
        {
            vstage.assign(In(vsInVertexFlags).w(), Out(vsOutWorldNormal).w()); // damaged
            vstage.assign(In(vsInVertexFlags).z(), Out(vsOutWorldEyeDir).w()); // wet
        }

        psInWorldNormal = psMain->resolveInputParameter(vsOutWorldNormal);
        psInWorldEyeDir = psMain->resolveInputParameter(vsOutWorldEyeDir);
    }

    // The lit color arrives in outDiffuse (all textures are ours) and the specular term in outSpecular
    auto outDiffuse = psMain->resolveOutputParameter(Parameter::SPC_COLOR_DIFFUSE);
    auto outSpecular = psMain->resolveLocalParameter(Parameter::SPC_COLOR_SPECULAR);

    auto diffuseSampler = psProgram->resolveParameter(GCT_SAMPLER2D, "nicemetalDiffuseSampler", m_diffuse_sampler);
    auto diffuseSample = psMain->resolveLocalParameter(GCT_FLOAT4, "nicemetalDiffuseSample");
    auto damageSample = psMain->resolveLocalParameter(GCT_FLOAT4, "nicemetalDamageSample");
    auto surface = psMain->resolveLocalParameter(GCT_FLOAT4, "nicemetalSurface");

    auto fstage = psMain->getStage(FFP_PS_TEXTURING + 10);
    if (!m_is_flexbody || pack_flags)
        fstage.assign(Vector4::ZERO, psInVertexFlags);
    if (pack_flags)
    {
        fstage.assign(In(psInWorldNormal).w(), Out(psInVertexFlags).w());
        fstage.assign(In(psInWorldEyeDir).w(), Out(psInVertexFlags).z());
    }

    fstage.sampleTexture(diffuseSampler, psInTexcoord, diffuseSample);
    if (m_damage_sampler >= 0)
    {
        auto damageSampler = psProgram->resolveParameter(GCT_SAMPLER2D, "nicemetalDamageSampler", m_damage_sampler);
        fstage.sampleTexture(damageSampler, psInTexcoord, damageSample);
    }
    else
    {
        fstage.assign(diffuseSample, damageSample);
    }
    fstage.callFunction("SGX_NiceMetal_Surface", {In(diffuseSample), In(damageSample), In(psInVertexFlags), Out(surface)});

    if (m_env_sampler >= 0)
    {
        auto envSampler = psProgram->resolveParameter(GCT_SAMPLERCUBE, "nicemetalEnvSampler", m_env_sampler);
        auto mask = psMain->resolveLocalParameter(GCT_FLOAT3, "nicemetalMask");
        auto reflectMask = psMain->resolveLocalParameter(GCT_FLOAT3, "nicemetalReflectMask");
        auto reflectDir = psMain->resolveLocalParameter(GCT_FLOAT3, "nicemetalReflectDir");
        auto reflectionSample = psMain->resolveLocalParameter(GCT_FLOAT4, "nicemetalReflectionSample");

        // Each mask gets the damage/wetness offsets, a missing one is zero
        auto sampleMask = [&](int sampler, const char* name, const ParameterPtr& out)
        {
            if (sampler < 0)
            {
                fstage.assign(Vector3::ZERO, out);
                return;
            }
            auto samplerParam = psProgram->resolveParameter(GCT_SAMPLER2D, String("nicemetal") + name + "Sampler", sampler);
            auto sample = psMain->resolveLocalParameter(GCT_FLOAT4, String("nicemetal") + name + "Sample");
            fstage.sampleTexture(samplerParam, psInTexcoord, sample);
            fstage.callFunction("SGX_NiceMetal_Mask", {In(sample), In(psInVertexFlags), Out(out)});
        };
        sampleMask(m_specular_sampler, "Specular", mask);
        if (m_reflect_sampler >= 0)
            sampleMask(m_reflect_sampler, "Reflect", reflectMask);
        else
            fstage.assign(mask, reflectMask);

        fstage.callFunction("SGX_NiceMetal_Reflect", {In(psInWorldNormal).xyz(), In(psInWorldEyeDir).xyz(), Out(reflectDir)});
        fstage.sampleTexture(envSampler, reflectDir, reflectionSample);
        fstage.callFunction("SGX_NiceMetal_Combine",
            {In(surface), In(mask), In(reflectMask), In(reflectionSample), InOut(outDiffuse), InOut(outSpecular)});
    }
    else
    {
        fstage.mul(In(outDiffuse).xyz(), In(surface).xyz(), Out(outDiffuse).xyz());
    }

    if (m_transparent)
    {
        fstage.assign(In(surface).w(), Out(outDiffuse).w());
        if (m_premultiplied) // The specular term (reflection) is added later, unscaled
            fstage.mul(In(outDiffuse).xyz(), In(surface).w(), Out(outDiffuse).xyz());
    }
    else
        fstage.assign(1.0f, Out(outDiffuse).w());
    return true;
}
