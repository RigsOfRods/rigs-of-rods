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

#include "RTSSAurigaPaint.h"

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

/*static*/ const String AurigaPaintSubRenderState::Type = "RoR/AurigaPaint";

// Varyings private to this effect (RTSSPaged uses SPC_CUSTOM_CONTENT_BEGIN + 20 and up)
static const int AURIGA_WORLD_NORMAL  = Parameter::SPC_CUSTOM_CONTENT_BEGIN + 2;
static const int AURIGA_WORLD_EYE_DIR = Parameter::SPC_CUSTOM_CONTENT_BEGIN + 3;

// ----------------------------------------------------------------------------
// AurigaPaint

bool AurigaPaint::ApplyToRescuedMaterial(Material& mat, Technique* rescue)
{
    Pass* pass = rescue->getPass(0);
    if (!pass->getTextureUnitState("Diffuse_Map") || !pass->getTextureUnitState("Specular_Map"))
        return false;

    pass->setShininess(300.f); // Exponent of the old shader

    // The sub render state samples the textures itself, keep FFPTexturing off them
    for (TextureUnitState* tus : pass->getTextureUnitStates())
        ShaderGenerator::_markNonFFP(tus);

    SubRenderState* srs = ShaderGenerator::getSingleton().createSubRenderState(AurigaPaintSubRenderState::Type);
    MaterialPtr mat_ptr = MaterialManager::getSingleton().getByName(mat.getName(), mat.getGroup());
    return mat_ptr && RTSSManager::AddSubRenderState(mat_ptr, 0, srs);
}

// ----------------------------------------------------------------------------
// AurigaPaintSubRenderState

int AurigaPaintSubRenderState::getExecutionOrder() const
{
    return FFP_TEXTURING;
}

void AurigaPaintSubRenderState::copyFrom(const SubRenderState& rhs)
{
    const auto& other = static_cast<const AurigaPaintSubRenderState&>(rhs);
    m_env_map_name = other.m_env_map_name;
}

bool AurigaPaintSubRenderState::setParameter(const String& name, const String& value)
{
    if (name == "env_map")
    {
        m_env_map_name = value;
        return true;
    }
    return false;
}

bool AurigaPaintSubRenderState::preAddToRenderState(const RenderState* renderState, Pass* srcPass, Pass* dstPass)
{
    for (unsigned short i = 0; i < srcPass->getNumTextureUnitStates(); ++i)
    {
        const String& tu_name = srcPass->getTextureUnitState(i)->getName();
        if (tu_name == "Diffuse_Map")       { m_diffuse_sampler = i; }
        else if (tu_name == "Specular_Map") { m_specular_sampler = i; }
    }

    if (m_diffuse_sampler < 0 || m_specular_sampler < 0)
    {
        LogManager::getSingleton().logError("RoR/AurigaPaint: pass '" + srcPass->getName() + "' needs 'Diffuse_Map' and 'Specular_Map' texture units");
        return false;
    }

    TextureUnitState* env_tus = dstPass->createTextureUnitState();
    env_tus->setTextureName(m_env_map_name, TEX_TYPE_CUBE_MAP);
    env_tus->setTextureAddressingMode(TextureUnitState::TAM_CLAMP);
    m_env_sampler = dstPass->getNumTextureUnitStates() - 1;
    return true;
}

bool AurigaPaintSubRenderState::createCpuSubPrograms(ProgramSet* programSet)
{
    Program* vsProgram = programSet->getCpuProgram(GPT_VERTEX_PROGRAM);
    Function* vsMain = vsProgram->getEntryPointFunction();
    Program* psProgram = programSet->getCpuProgram(GPT_FRAGMENT_PROGRAM);
    Function* psMain = psProgram->getEntryPointFunction();

    vsProgram->addDependency("SGXLib_AurigaPaint");
    psProgram->addDependency("SGXLib_AurigaPaint");
    psProgram->addPreprocessorDefines("ROR_NO_LIGHT_LIMIT"); // Sun plus ambient goes above 1, as in the Cg

    // Texture coordinates
    auto vsOutTexcoord = vsMain->getOutputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
    ParameterPtr vsInTexcoord;
    if (!vsOutTexcoord)
    {
        vsInTexcoord = vsMain->resolveInputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
        vsOutTexcoord = vsMain->resolveOutputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
    }
    auto psInTexcoord = psMain->resolveInputParameter(vsOutTexcoord);

    // World space normal and eye direction for the reflection and fresnel
    auto vsInPosition = vsMain->resolveInputParameter(Parameter::SPC_POSITION_OBJECT_SPACE);
    auto vsInNormal = vsMain->resolveInputParameter(Parameter::SPC_NORMAL_OBJECT_SPACE);
    auto worldMatrix = vsProgram->resolveParameter(GpuProgramParameters::ACT_WORLD_MATRIX);
    auto worldITMatrix = vsProgram->resolveParameter(GpuProgramParameters::ACT_INVERSE_TRANSPOSE_WORLD_MATRIX);
    auto camPosition = vsProgram->resolveParameter(GpuProgramParameters::ACT_CAMERA_POSITION);
    auto vsOutWorldNormal = vsMain->resolveOutputParameter(AURIGA_WORLD_NORMAL, GCT_FLOAT3);
    auto vsOutWorldEyeDir = vsMain->resolveOutputParameter(AURIGA_WORLD_EYE_DIR, GCT_FLOAT3);

    auto vstage = vsMain->getStage(FFP_VS_TEXTURING);
    if (vsInTexcoord)
        vstage.assign(vsInTexcoord, vsOutTexcoord);
    vstage.callFunction("SGX_AurigaPaint_WorldSpace",
        {In(worldMatrix), In(worldITMatrix), In(camPosition).xyz(), In(vsInNormal), In(vsInPosition),
         Out(vsOutWorldNormal), Out(vsOutWorldEyeDir)});

    auto psInWorldNormal = psMain->resolveInputParameter(vsOutWorldNormal);
    auto psInWorldEyeDir = psMain->resolveInputParameter(vsOutWorldEyeDir);

    // The lit color arrives in outDiffuse (all textures are ours) and the sharp highlight in outSpecular
    auto outDiffuse = psMain->resolveOutputParameter(Parameter::SPC_COLOR_DIFFUSE);
    auto outSpecular = psMain->resolveLocalParameter(Parameter::SPC_COLOR_SPECULAR);
    auto ambient = psProgram->resolveParameter(GpuProgramParameters::ACT_AMBIENT_LIGHT_COLOUR);

    auto diffuseSampler = psProgram->resolveParameter(GCT_SAMPLER2D, "aurigaDiffuseSampler", m_diffuse_sampler);
    auto specularSampler = psProgram->resolveParameter(GCT_SAMPLER2D, "aurigaSpecularSampler", m_specular_sampler);
    auto envSampler = psProgram->resolveParameter(GCT_SAMPLERCUBE, "aurigaEnvSampler", m_env_sampler);
    auto diffuseSample = psMain->resolveLocalParameter(GCT_FLOAT4, "aurigaDiffuseSample");
    auto specularSample = psMain->resolveLocalParameter(GCT_FLOAT4, "aurigaSpecularSample");
    auto reflectDir = psMain->resolveLocalParameter(GCT_FLOAT3, "aurigaReflectDir");
    auto reflectionSample = psMain->resolveLocalParameter(GCT_FLOAT4, "aurigaReflectionSample");

    auto fstage = psMain->getStage(FFP_PS_TEXTURING + 10);
    fstage.sampleTexture(diffuseSampler, psInTexcoord, diffuseSample);
    fstage.sampleTexture(specularSampler, psInTexcoord, specularSample);
    fstage.callFunction("SGX_AurigaPaint_Reflect", {In(psInWorldNormal), In(psInWorldEyeDir), Out(reflectDir)});
    fstage.sampleTexture(envSampler, reflectDir, reflectionSample);
    fstage.callFunction("SGX_AurigaPaint_Combine",
        {In(diffuseSample), In(specularSample), In(psInWorldNormal), In(psInWorldEyeDir), In(reflectionSample), In(ambient),
         InOut(outDiffuse), In(outSpecular)});
    return true;
}
