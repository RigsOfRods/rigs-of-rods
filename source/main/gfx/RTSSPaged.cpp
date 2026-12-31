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

#include "RTSSPaged.h"

#include <OgreEntity.h>
#include <OgrePass.h>
#include <OgreShaderFFPRenderState.h>
#include <OgreShaderGenerator.h>
#include <OgreShaderProgram.h>
#include <OgreShaderProgramSet.h>
#include <OgreSubEntity.h>

using namespace Ogre;
using namespace Ogre::RTShader;
using namespace RoR;

/*static*/ const String PagedFadeSubRenderState::Type = "RoR/PagedFade";
/*static*/ const String GrassSubRenderState::Type = "RoR/Grass";
/*static*/ const String SpriteSubRenderState::Type = "RoR/Sprite";

SpriteShaderState RoR::g_sprite_shader_state;
std::vector<GrassPressStrip> RoR::g_grass_press_strips;

// Varyings private to these effects (NiceMetal uses SPC_CUSTOM_CONTENT_BEGIN + 1..3)
static const int PAGED_TREE_FADE  = Parameter::SPC_CUSTOM_CONTENT_BEGIN + 20;
static const int PAGED_GRASS_FADE = Parameter::SPC_CUSTOM_CONTENT_BEGIN + 21;

//the values differ between materials which may share one generated program.
static UniformParameterPtr ResolveUniform(Program* program, GpuConstantType type, const char* name)
{
    return program->resolveParameter(type, -1, (uint16)GPV_PER_OBJECT, name);
}

// ----------------------------------------------------------------------------
// Trees

int PagedFadeSubRenderState::getExecutionOrder() const
{
    return FFP_TEXTURING + 10;
}

void PagedFadeSubRenderState::copyFrom(const SubRenderState& rhs)
{
    const auto& other = static_cast<const PagedFadeSubRenderState&>(rhs);
    m_invisible_dist = other.m_invisible_dist;
    m_fade_gap = other.m_fade_gap;
}

bool PagedFadeSubRenderState::setParameter(const String& name, const String& value)
{
    if (name == "invisible_dist")
        return StringConverter::parse(value, m_invisible_dist);
    if (name == "fade_gap")
        return StringConverter::parse(value, m_fade_gap);
    return false;
}

bool PagedFadeSubRenderState::createCpuSubPrograms(ProgramSet* programSet)
{
    Program* vsProgram = programSet->getCpuProgram(GPT_VERTEX_PROGRAM);
    Function* vsMain = vsProgram->getEntryPointFunction();
    Program* psProgram = programSet->getCpuProgram(GPT_FRAGMENT_PROGRAM);
    Function* psMain = psProgram->getEntryPointFunction();

    vsProgram->addDependency("SGXLib_Paged");
    psProgram->addDependency("SGXLib_Paged");

    auto position = vsMain->resolveInputParameter(Parameter::SPC_POSITION_OBJECT_SPACE);
    auto camPos = vsProgram->resolveParameter(GpuProgramParameters::ACT_CAMERA_POSITION_OBJECT_SPACE);
    m_invisible_dist_param = ResolveUniform(vsProgram, GCT_FLOAT1, "pagedInvisibleDist");
    m_fade_gap_param = ResolveUniform(vsProgram, GCT_FLOAT1, "pagedFadeGap");
    auto vsOutFade = vsMain->resolveOutputParameter(PAGED_TREE_FADE, GCT_FLOAT1);

    vsMain->getStage(FFP_VS_TEXTURING).callFunction("SGX_Paged_TreeFade",
        {In(position), In(camPos).xyz(), In(m_invisible_dist_param), In(m_fade_gap_param), Out(vsOutFade)});

    auto psInFade = psMain->resolveInputParameter(vsOutFade);
    auto outDiffuse = psMain->resolveOutputParameter(Parameter::SPC_COLOR_DIFFUSE);
    psMain->getStage(FFP_PS_TEXTURING + 10).callFunction("SGX_Paged_ApplyFade", {In(psInFade), InOut(outDiffuse)});

    return true;
}

void PagedFadeSubRenderState::updateGpuProgramsParams(Renderable*, const Pass*, const AutoParamDataSource*, const LightList*)
{
    m_invisible_dist_param->setGpuParameter(m_invisible_dist);
    m_fade_gap_param->setGpuParameter(m_fade_gap);
}

// ----------------------------------------------------------------------------
// Grass

int GrassSubRenderState::getExecutionOrder() const
{
    return FFP_TEXTURING + 10;
}

void GrassSubRenderState::copyFrom(const SubRenderState& rhs)
{
    const auto& other = static_cast<const GrassSubRenderState&>(rhs);
    m_state = other.m_state;
    m_sprite = other.m_sprite;
    m_animate = other.m_animate;
    m_blend = other.m_blend;
    m_fade_alpha = other.m_fade_alpha;
    m_fade_grow = other.m_fade_grow;
    m_caster = other.m_caster;
    m_fade_range = other.m_fade_range;
    m_grass_height = other.m_grass_height;
}

bool GrassSubRenderState::setParameter(const String&, const String&)
{
    return false; // Configured in code, see setup()
}

void GrassSubRenderState::setup(std::shared_ptr<GrassShaderState> state, bool sprite, bool animate, bool blend,
                                bool fade_alpha, bool fade_grow, float fade_range, float grass_height, bool caster)
{
    m_state = state;
    m_sprite = sprite;
    m_animate = animate;
    m_blend = blend;
    m_fade_alpha = fade_alpha;
    m_fade_grow = fade_grow;
    m_fade_range = fade_range;
    m_grass_height = grass_height;
    m_caster = caster;
}

bool GrassSubRenderState::createCpuSubPrograms(ProgramSet* programSet)
{
    Program* vsProgram = programSet->getCpuProgram(GPT_VERTEX_PROGRAM);
    Function* vsMain = vsProgram->getEntryPointFunction();
    Program* psProgram = programSet->getCpuProgram(GPT_FRAGMENT_PROGRAM);
    Function* psMain = psProgram->getEntryPointFunction();

    vsProgram->addDependency("SGXLib_Paged");
    psProgram->addDependency("SGXLib_Paged");

    auto position = vsMain->resolveInputParameter(Parameter::SPC_POSITION_OBJECT_SPACE);
    auto uv = vsMain->resolveInputParameter(Parameter::SPC_TEXTURE_COORDINATE0, GCT_FLOAT2);

    // The main camera, also when rendering the shadow caster: fading, growing and sprite facing must
    // match what the player sees, not the light's point of view.
    m_camera_pos_param = ResolveUniform(vsProgram, GCT_FLOAT3, "grassCameraPos");
    auto invWorld = vsProgram->resolveParameter(GpuProgramParameters::ACT_INVERSE_WORLD_MATRIX);
    m_fade_range_param = ResolveUniform(vsProgram, GCT_FLOAT1, "grassFadeRange");

    auto camPos = vsMain->resolveLocalParameter(GCT_FLOAT3, "grassCamPosObj");
    auto origPosition = vsMain->resolveLocalParameter(GCT_FLOAT4, "grassOrigPosition");
    auto dist = vsMain->resolveLocalParameter(GCT_FLOAT1, "grassDist");
    // Without fading the alpha stays 1, so it doesn't take a varying (D3D9 had none left with 4 shadow cascades and fog)
    const bool fades = m_fade_alpha || m_blend;
    ParameterPtr vsOutFade;
    if (fades)
        vsOutFade = vsMain->resolveOutputParameter(PAGED_GRASS_FADE, GCT_FLOAT1);

    // Before FFP_VS_TRANSFORM, so that everything else (transform, lighting, shadow receiving) uses the moved vertex
    auto stage = vsMain->getStage(FFP_VS_PRE_PROCESS + 10);
    stage.callFunction("SGX_Paged_ToObjectSpace", {In(invWorld), In(m_camera_pos_param), Out(camPos)});
    stage.assign(position, origPosition);
    stage.callFunction("SGX_Paged_GrassDistance", {In(position), In(camPos), Out(dist)});

    if (m_fade_alpha)
        stage.callFunction("SGX_Paged_GrassFadeAlpha", {In(dist), In(m_fade_range_param), Out(vsOutFade)});
    else if (fades)
        stage.assign(1.0f, vsOutFade);

    if (m_sprite)
    {
        // The corners are packed in the normal (see GrassLayer)
        auto corner = vsMain->resolveInputParameter(Parameter::SPC_NORMAL_OBJECT_SPACE);
        stage.callFunction("SGX_Paged_GrassSprite", {InOut(position), In(camPos), In(corner)});
    }

    if (m_animate)
    {
        m_time_param = ResolveUniform(vsProgram, GCT_FLOAT1, "grassTime");
        m_frequency_param = ResolveUniform(vsProgram, GCT_FLOAT1, "grassFrequency");
        m_direction_param = ResolveUniform(vsProgram, GCT_FLOAT4, "grassDirection");
        stage.callFunction("SGX_Paged_GrassWave",
            {InOut(position), In(origPosition), In(uv), In(m_time_param), In(m_frequency_param), In(m_direction_param)});
    }

    m_press_count_param = ResolveUniform(vsProgram, GCT_FLOAT1, "grassPressCount");
    m_press_strips_param = vsProgram->resolveParameter(GCT_FLOAT4, -1, (uint16)GPV_PER_OBJECT, "grassPressStrips", MAX_PRESS_STRIPS * 2);
    auto world = vsProgram->resolveParameter(GpuProgramParameters::ACT_WORLD_MATRIX);
    stage.callFunction("SGX_Paged_GrassPress",
        {InOut(position), In(uv), In(world), In(m_press_count_param), In(m_press_strips_param)});

    if (m_blend)
        stage.callFunction("SGX_Paged_GrassBlendBase", {InOut(vsOutFade), In(uv), In(dist), In(m_fade_range_param)});

    if (m_fade_grow)
    {
        m_grass_height_param = ResolveUniform(vsProgram, GCT_FLOAT1, "grassHeight");
        stage.callFunction("SGX_Paged_GrassGrow", {InOut(position), In(dist), In(m_fade_range_param), In(m_grass_height_param)});
    }

    if (!m_caster)
    {
        // Lit like the old shader: as if the blades faced straight up (sprites carry their corners in the normal,
        // QUAD/CROSSQUADS carry an up normal too, so D3D11 gets a NORMAL input). After the sprite code read it.
        auto normal = vsMain->resolveInputParameter(Parameter::SPC_NORMAL_OBJECT_SPACE);
        stage.assign(Vector3::UNIT_Y, normal);
    }

    if (fades)
    {
        auto psInFade = psMain->resolveInputParameter(vsOutFade);
        auto outDiffuse = psMain->resolveOutputParameter(Parameter::SPC_COLOR_DIFFUSE);
        psMain->getStage(FFP_PS_TEXTURING + 10).callFunction("SGX_Paged_ApplyFade", {In(psInFade), InOut(outDiffuse)});
    }

    return true;
}

void GrassSubRenderState::updatePressStrips(Renderable* rend)
{
    float strips[MAX_PRESS_STRIPS * 8];
    int count = 0;

    auto* sub_entity = g_grass_press_strips.empty() ? nullptr : dynamic_cast<SubEntity*>(rend);
    if (sub_entity)
    {
        const AxisAlignedBox& page = sub_entity->getParent()->getWorldBoundingBox();
        for (const GrassPressStrip& strip : g_grass_press_strips)
        {
            const Vector3 margin(strip.half_width + 1.f, m_grass_height + 1.f, strip.half_width + 1.f);
            AxisAlignedBox box(strip.start, strip.start);
            box.merge(strip.end);
            box.setExtents(box.getMinimum() - margin, box.getMaximum() + margin);
            if (!box.intersects(page))
                continue;

            float* s = &strips[count * 8];
            s[0] = strip.start.x;
            s[1] = strip.start.y + strip.start_recovery * m_grass_height;
            s[2] = strip.start.z;
            s[3] = strip.half_width;
            s[4] = strip.end.x;
            s[5] = strip.end.y + strip.end_recovery * m_grass_height;
            s[6] = strip.end.z;
            s[7] = 0.f;
            if (++count == MAX_PRESS_STRIPS)
                break;
        }
    }

    m_press_count_param->setGpuParameter((Real)count);
    if (count > 0)
        m_press_strips_param->setGpuParameter(strips, count * 2);
}

void GrassSubRenderState::updateGpuProgramsParams(Renderable* rend, const Pass*, const AutoParamDataSource*, const LightList*)
{
    m_camera_pos_param->setGpuParameter(m_state->camera_pos);
    m_fade_range_param->setGpuParameter(m_fade_range);
    if (m_animate)
    {
        m_time_param->setGpuParameter(m_state->time);
        m_frequency_param->setGpuParameter(m_state->frequency);
        m_direction_param->setGpuParameter(m_state->direction);
    }
    if (m_fade_grow)
    {
        m_grass_height_param->setGpuParameter(m_grass_height);
    }
    this->updatePressStrips(rend);
}

// ----------------------------------------------------------------------------
// Impostors

int SpriteSubRenderState::getExecutionOrder() const
{
    return FFP_TEXTURING + 10;
}

void SpriteSubRenderState::copyFrom(const SubRenderState& rhs)
{
    m_bottom_center = static_cast<const SpriteSubRenderState&>(rhs).m_bottom_center;
}

bool SpriteSubRenderState::setParameter(const String& name, const String& value)
{
    if (name == "origin")
    {
        m_bottom_center = (value == "bottom_center");
        return true;
    }
    return false;
}

bool SpriteSubRenderState::createCpuSubPrograms(ProgramSet* programSet)
{
    Program* vsProgram = programSet->getCpuProgram(GPT_VERTEX_PROGRAM);
    Function* vsMain = vsProgram->getEntryPointFunction();
    vsProgram->addDependency("SGXLib_Paged");

    auto position = vsMain->resolveInputParameter(Parameter::SPC_POSITION_OBJECT_SPACE);
    auto corner = vsMain->resolveInputParameter(Parameter::SPC_NORMAL_OBJECT_SPACE);
    for (int i = 0; i < 4; i++)
        m_quad_params[i] = ResolveUniform(vsProgram, GCT_FLOAT4, ("spriteQuad" + std::to_string(i)).c_str());

    // Before FFP_VS_TRANSFORM, so that everything else (transform, fog, fade) uses the moved vertex
    auto stage = vsMain->getStage(FFP_VS_PRE_PROCESS + 10);
    stage.callFunction("SGX_Paged_Sprite", {InOut(position), In(corner),
        In(m_quad_params[0]), In(m_quad_params[1]), In(m_quad_params[2]), In(m_quad_params[3])});
    // The normal carried the size and corner, not a direction
    stage.assign(Vector3::UNIT_Y, corner);

    return true;
}

void SpriteSubRenderState::updateGpuProgramsParams(Renderable*, const Pass*, const AutoParamDataSource*, const LightList*)
{
    const Vector4* quad = m_bottom_center ? g_sprite_shader_state.bottom_center : g_sprite_shader_state.center;
    for (int i = 0; i < 4; i++)
        m_quad_params[i]->setGpuParameter(quad[i]);
}
