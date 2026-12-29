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

#include "RTSSETSplat.h"

#include <OgrePass.h>
#include <OgreShaderFFPRenderState.h>
#include <OgreShaderGenerator.h>
#include <OgreShaderProgram.h>
#include <OgreShaderProgramSet.h>

using namespace Ogre;
using namespace Ogre::RTShader;
using namespace RoR;

/*static*/ const String ETSplatSubRenderState::Type = "RoR/ETSplat";

int ETSplatSubRenderState::getExecutionOrder() const
{
    return FFP_TEXTURING + 5;
}

void ETSplatSubRenderState::copyFrom(const SubRenderState& rhs)
{
    const auto& other = static_cast<const ETSplatSubRenderState&>(rhs);
    m_splat_scale = other.m_splat_scale;
    m_splat_mask = other.m_splat_mask;
}

bool ETSplatSubRenderState::setParameter(const String&, const String&)
{
    return false; // Configured in code, see setup()
}

void ETSplatSubRenderState::setup(Vector2 splat_scale, uint32 splat_mask)
{
    m_splat_scale = splat_scale;
    m_splat_mask = splat_mask;
}

bool ETSplatSubRenderState::createCpuSubPrograms(ProgramSet* programSet)
{
    Program* vsProgram = programSet->getCpuProgram(GPT_VERTEX_PROGRAM);
    Function* vsMain = vsProgram->getEntryPointFunction();
    Program* psProgram = programSet->getCpuProgram(GPT_FRAGMENT_PROGRAM);
    Function* psMain = psProgram->getEntryPointFunction();

    psProgram->addDependency("SGXLib_ETSplat");

    // Pass UV 0 to the pixel shader ourselves, FFP texturing skips our units
    auto vsInUV = vsMain->resolveInputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
    auto vsOutUV = vsMain->resolveOutputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);
    vsMain->getStage(FFP_VS_TEXTURING).assign(vsInUV, vsOutUV);
    auto psUV = psMain->resolveInputParameter(vsOutUV);

    // Uniform so materials with different scales can share a program
    m_splat_scale_param = psProgram->resolveParameter(GCT_FLOAT2, -1, (uint16)GPV_PER_OBJECT, "etSplatScale");

    auto splatUV = psMain->resolveLocalParameter(GCT_FLOAT2, "etSplatUV");
    auto splatColour = psMain->resolveLocalParameter(GCT_FLOAT4, "etSplatColour");
    auto outDiffuse = psMain->resolveOutputParameter(Parameter::SPC_COLOR_DIFFUSE);

    auto stage = psMain->getStage(FFP_PS_TEXTURING);
    stage.callFunction("SGX_ETSplat_ScaleUV", {In(psUV), In(m_splat_scale_param), Out(splatUV)});
    stage.assign(Vector4::ZERO, splatColour);

    // Coverage maps first, then up to 3 splat textures each (R G B)
    int coverage_unit = 0;
    int splat_unit = 0;
    for (int c = 0; c < MAX_COVERAGE_MAPS; c++)
        splat_unit += UsesCoverageMap(m_splat_mask, c) ? 1 : 0;
    for (int c = 0; c < MAX_COVERAGE_MAPS; c++)
    {
        if (!UsesCoverageMap(m_splat_mask, c))
            continue;
        auto covSampler = psProgram->resolveParameter(GCT_SAMPLER2D, "etCoverage" + StringConverter::toString(c), coverage_unit++);
        auto coverage = psMain->resolveLocalParameter(GCT_FLOAT3, "etCoverage" + StringConverter::toString(c) + "Value");
        stage.callFunction("SGX_ETSplat_Coverage", {In(covSampler), In(psUV), Out(coverage)});

        for (int k = 0; k < 3; k++)
        {
            if (!(m_splat_mask & (1u << (3 * c + k))))
                continue; // Not set by the material
            auto splatSampler = psProgram->resolveParameter(GCT_SAMPLER2D, "etSplat" + StringConverter::toString(3 * c + k), splat_unit++);
            In weight = In(coverage);
            if (k == 0)      weight.x();
            else if (k == 1) weight.y();
            else             weight.z();
            stage.callFunction("SGX_ETSplat_Add", {In(splatSampler), In(splatUV), weight, InOut(splatColour)});
        }
    }

    stage.callFunction("SGX_ETSplat_Apply", {In(splatColour), InOut(outDiffuse)});
    return true;
}

void ETSplatSubRenderState::updateGpuProgramsParams(Renderable*, const Pass*, const AutoParamDataSource*, const LightList*)
{
    m_splat_scale_param->setGpuParameter(m_splat_scale);
}
