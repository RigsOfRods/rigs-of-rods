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

#include "RTSSTerrainNormal.h"

#include <OgrePass.h>
#include <OgreShaderFFPRenderState.h>
#include <OgreShaderProgram.h>
#include <OgreShaderProgramSet.h>
#include <OgreTextureManager.h>

using namespace Ogre;
using namespace Ogre::RTShader;
using namespace RoR;

/*static*/ const String TerrainNormalSubRenderState::Type = "RoR/TerrainNormal";

int TerrainNormalSubRenderState::getExecutionOrder() const
{
    return FFP_LIGHTING - 1; // Lighting uses our normal if it's there first
}

void TerrainNormalSubRenderState::copyFrom(const SubRenderState& rhs)
{
    const auto& other = static_cast<const TerrainNormalSubRenderState&>(rhs);
    m_normal_map = other.m_normal_map;
    m_unit = other.m_unit;
}

bool TerrainNormalSubRenderState::preAddToRenderState(const RenderState*, Pass*, Pass* dstPass)
{
    if (!m_normal_map)
        return false;

    // Same sampler as OGRE's terrain
    SamplerPtr sampler = TextureManager::getSingleton().createSampler();
    sampler->setAddressingMode(TAM_CLAMP);
    sampler->setFiltering(FT_MIP, FO_NONE);

    TextureUnitState* tus = dstPass->createTextureUnitState();
    tus->setTexture(m_normal_map);
    tus->setSampler(sampler);
    m_unit = dstPass->getNumTextureUnitStates() - 1;
    return true;
}

bool TerrainNormalSubRenderState::createCpuSubPrograms(ProgramSet* programSet)
{
    Function* vsMain = programSet->getCpuProgram(GPT_VERTEX_PROGRAM)->getEntryPointFunction();
    Program* psProgram = programSet->getCpuProgram(GPT_FRAGMENT_PROGRAM);
    Function* psMain = psProgram->getEntryPointFunction();

    psProgram->addDependency("SGXLib_NormalMap");

    auto vsInUV = vsMain->resolveInputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
    auto vsOutUV = vsMain->resolveOutputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
    vsMain->getStage(FFP_VS_TEXTURING).assign(vsInUV, vsOutUV);
    auto psUV = psMain->resolveInputParameter(vsOutUV);

    auto normalMap = psProgram->resolveParameter(GCT_SAMPLER2D, "terrainNormalMap", m_unit);
    auto normalMatrix = psProgram->resolveParameter(GpuProgramParameters::ACT_NORMAL_MATRIX);
    auto normal = psMain->resolveLocalParameter(Parameter::SPC_NORMAL_VIEW_SPACE);

    auto stage = psMain->getStage(FFP_PS_COLOUR_BEGIN + 1);
    stage.callFunction("SGX_FetchNormal", {In(normalMap), In(psUV), Out(normal)});
    stage.callBuiltin("mul", normalMatrix, normal, normal);
    return true;
}
