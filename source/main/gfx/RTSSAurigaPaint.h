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

/// @file RTSSAurigaPaint.h
/// @author Rafael Galvan, 12/06/2026
/// @brief The AurigaMatPaint clear coat vehicle paint as an RTSS sub render state.
/// @note THIS SHOULD BE CONSIDERED DEPRECATED! AND CAN BE REMOVED AT ANY TIME!
///
/// WHAT THIS IS
///
/// AurigaMatPaint.cg is a Cg car paint shader that some mods ship next to their materials (BK83 Toyota,
/// Dodge Viper, 1982 Mustang), usually through 'material X : AurigaPaint' with 'set_texture_alias'.
/// OGRE 14 can't run Cg on GL3+ and D3D11, so RTSSManager::RescueMaterial() builds a plain technique and,
/// when the dead technique used AurigaMatPaint_FP, adds this sub render state to remake the look.
/// The shader code is in resources/rtshader/SGXLib_AurigaPaint.glsl. Mod files are never changed.
///
/// THE ORIGINAL (Cg), ONE PASS (with help from AI)
///
///     reflectivity = diffuse alpha * (1 + 0.5 * N.I)^4                               (fresnel)
///     reflection   = lerp(env * specularTex, env, reflectivity)
///     color        = lightDiffuse * tex * N.L + tex * ambient * (1 + 0.5 * N.y)
///                    + specularTex * lightSpecular * N.H^30                         (broad highlight)
///     color        = lerp(color, reflection, reflectivity) + lightSpecular * N.H^300  (sharp highlight)
///
/// The diffuse alpha is the clear coat strength, the specular map tints the reflection where the coat is thin
/// and scales the broad highlight. The output is opaque.
///
/// HOW THIS VERSION DIFFERS
///
/// - Lighting comes from RTSS (FFP_Lights) so every light up to OGRE_MAX_SIMULTANEOUS_LIGHTS, not only light 0,
///   and the sun is shadowed by the PSSM cascades. The old shader had no shadow receiving.
/// - The sharp highlight is RTSS's specular (pass shininess 300, white). The broad one is its 0.1 power,
///   which is N.H^30, times the specular map.
/// - RTSS already adds the ambient once, so only the extra 0.5 * N.y part is added on top.
/// - Every texture is sampled with UV set 0 and 'uvScale' is ignored (all mods we have use 1).
///
/// KNOWN LIMITATIONS
///
/// - AurigaChrome and AurigaDiffuse have no source in any mod I could find. Their materials get NiceMetal or plain
///   RTSS shading instead.
/// - Shadows make the shaded side darker than the old look, see the ambient note in RTSSNiceMetal.h.
/// - The 1 + 0.5 * N.y ambient boost uses the world up axis like the original, so it depends on terrain lighting.

#pragma once

#include <OgreMaterial.h>
#include <OgreShaderSubRenderState.h>

namespace RoR {

/// @addtogroup Gfx
/// @{

/// Applies the AurigaPaint sub render state to rescued mod materials.
class AurigaPaint
{
public:

    /// Rescue technique of a dead AurigaMatPaint material, with units Diffuse_Map and Specular_Map
    static bool ApplyToRescuedMaterial(Ogre::Material& mat, Ogre::Technique* rescue);
};

/// Clear coat paint on top of RTSS lighting, see the file comment
class AurigaPaintSubRenderState : public Ogre::RTShader::SubRenderState
{
public:

    static const Ogre::String Type;

    const Ogre::String& getType() const override { return Type; }
    int getExecutionOrder() const override;
    void copyFrom(const SubRenderState& rhs) override;
    bool setParameter(const Ogre::String& name, const Ogre::String& value) override;
    bool preAddToRenderState(const Ogre::RTShader::RenderState* renderState, Ogre::Pass* srcPass, Ogre::Pass* dstPass) override;
    bool createCpuSubPrograms(Ogre::RTShader::ProgramSet* programSet) override;

private:

    Ogre::String m_env_map_name = "EnvironmentTexture";
    int m_diffuse_sampler = -1;
    int m_specular_sampler = -1;
    int m_env_sampler = -1;
};

class AurigaPaintSubRenderStateFactory : public Ogre::RTShader::SubRenderStateFactory
{
public:

    const Ogre::String& getType() const override { return AurigaPaintSubRenderState::Type; }

protected:

    Ogre::RTShader::SubRenderState* createInstanceImpl() override { return new AurigaPaintSubRenderState; }
};

/// @} // addtogroup Gfx

} // namespace RoR
