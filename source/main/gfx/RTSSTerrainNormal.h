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
#include <OgreTexture.h>

namespace RoR {

/// @addtogroup Gfx
/// @{

/// Normals for terrains with a custom material. OGRE's terrain mesh has none, they're in a texture.
class TerrainNormalSubRenderState : public Ogre::RTShader::SubRenderState
{
public:
    static const Ogre::String Type;

    const Ogre::String& getType() const override { return Type; }
    int getExecutionOrder() const override;
    void copyFrom(const SubRenderState& rhs) override;
    bool preAddToRenderState(const Ogre::RTShader::RenderState* renderState, Ogre::Pass* srcPass, Ogre::Pass* dstPass) override;
    bool createCpuSubPrograms(Ogre::RTShader::ProgramSet* programSet) override;

    void setNormalMap(const Ogre::TexturePtr& tex) { m_normal_map = tex; }

private:
    Ogre::TexturePtr m_normal_map;
    int m_unit = 0;
};

class TerrainNormalSubRenderStateFactory : public Ogre::RTShader::SubRenderStateFactory
{
public:
    const Ogre::String& getType() const override { return TerrainNormalSubRenderState::Type; }
protected:
    Ogre::RTShader::SubRenderState* createInstanceImpl() override { return new TerrainNormalSubRenderState; }
};

/// @} // addtogroup Gfx

} // namespace RoR
