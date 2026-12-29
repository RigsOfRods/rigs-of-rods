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

#pragma once

#include <OgreShaderSubRenderState.h>
#include <OgreVector.h>

namespace RoR {

/// @addtogroup Gfx
/// @{

/// Texture splatting for old Editable Terrain (ET) materials, they did it in Cg.
/// Coverage maps come first, then their splat textures, only the used ones. Lighting, shadows and fog are regular RTSS.
class ETSplatSubRenderState : public Ogre::RTShader::SubRenderState
{
public:
    static const Ogre::String Type;

    const Ogre::String& getType() const override { return Type; }
    int getExecutionOrder() const override;
    void copyFrom(const SubRenderState& rhs) override;
    bool setParameter(const Ogre::String& name, const Ogre::String& value) override;
    bool createCpuSubPrograms(Ogre::RTShader::ProgramSet* programSet) override;
    void updateGpuProgramsParams(Ogre::Renderable* rend, const Ogre::Pass* pass, const Ogre::AutoParamDataSource* source, const Ogre::LightList* lights) override;

    /// @param splat_scale How often the splat textures repeat (ET's splatScaleX/Z)
    /// @param splat_mask Bit i set means splat texture i exists, 3 bits per coverage map
    void setup(Ogre::Vector2 splat_scale, Ogre::uint32 splat_mask);

    /// A coverage map without splat textures isn't used
    static bool UsesCoverageMap(Ogre::uint32 splat_mask, int i) { return ((splat_mask >> (3 * i)) & 7u) != 0; }

    static const int MAX_COVERAGE_MAPS = 3;

private:
    Ogre::Vector2 m_splat_scale = Ogre::Vector2(1.f, 1.f);
    Ogre::uint32 m_splat_mask = 0x1FF;
    Ogre::RTShader::UniformParameterPtr m_splat_scale_param;
};

class ETSplatSubRenderStateFactory : public Ogre::RTShader::SubRenderStateFactory
{
public:
    const Ogre::String& getType() const override { return ETSplatSubRenderState::Type; }
protected:
    Ogre::RTShader::SubRenderState* createInstanceImpl() override { return new ETSplatSubRenderState; }
};

/// @} // addtogroup Gfx

} // namespace RoR
