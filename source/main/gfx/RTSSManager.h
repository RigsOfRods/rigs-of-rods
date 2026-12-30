/*
    This source file is part of Rigs of Rods
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer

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

/// @file
/// @author Thomas Fischer (thomas{AT}thomasfischer{DOT}biz)
/// @date   5th of July 2010

#pragma once

#include <Terrain/OgreTerrain.h>
#include <OgreShadowCameraSetupPSSM.h>
#include <OgreTerrainMaterialGeneratorA.h>
#include "Application.h"

#include <RTShaderSystem/OgreShaderSubRenderState.h>

namespace RoR {

/// @addtogroup Gfx
/// @{

class StableCSMShadowCameraSetup: public Ogre::PSSMShadowCameraSetup
{
public:
    void getShadowCamera(const Ogre::SceneManager* sm, const Ogre::Camera* cam, const Ogre::Viewport* vp,
                         const Ogre::Light* light, Ogre::Camera* texCam, size_t iteration) const override;
};

class RTSSManager
{
public:

    static void InstallTechniqueResolver();

    static Ogre::MaterialPtr CloneMaterial(const Ogre::MaterialPtr& src, const std::string& new_name, const std::string& new_group = "");

    static void RefreshMaterial(Ogre::Material& mat);

    /// Caps the number of lights RTSS generates shader code for at OGRE_MAX_SIMULTANEOUS_LIGHTS (8). Call once,
    /// after RTSS is initialized.
    static void LimitLightCount();

    /// Packs shader varyings on D3D9, call once after RTSS is initialized.
    static void PackShaderVaryings();

    /// Applies RescueMaterial() to every material now and to every resource group parsed later (terrains,
    /// vehicles, mods). Call once, after the technique resolver is installed.
    static void InstallMaterialRules();

    /// Cg rescue: if none of a material's techniques can run (shaders in a language without a plugin, e.g. Cg),
    /// adds a fallback technique - a copy of the first one without shaders, keeping only the color texture
    /// (searched in all passes). Mod files are not changed; this only adds a technique to the loaded material.
    /// @return True if a fallback was added.
    static bool RescueMaterial(Ogre::Material& mat);

    /// ET splat scale of a material. OGRE drops the params of programs it can't run (Cg), so ContentManager
    /// grabs them from the script.
    static void SetETSplatScale(const std::string& material_name, Ogre::Vector2 scale);

    /// Shadow caster rules: invisible materials (`colour_write off`) and see-through ones (blended, no depth write -
    /// e.g. headlight beam cones) cast no shadow; alpha-tested materials get an own caster (texture + alpha test,
    /// shaded by RTSS) so their shadows keep the cut-out shapes. Applied by the material rules (see
    /// InstallMaterialRules()), the technique resolver and AddSubRenderState(). Call again when textures change.

    /// Shadow caster rules:
    /// * Invisible materials and see through ones (blended, no depth write such as headlight beam cones) cast no shadow.
    /// * Alpha tested materials get an own caster (texture + alpha test, shaded by RTSS) so their shadows keep the cut-out shapes.
    /// Applied by the material rules (see InstallMaterialRules()), the technique resolver and AddSubRenderState().
    ///Call again when textures change.
    /// @return True if the material was set to cast no shadow.
    static bool SetupShadowCaster(Ogre::Material& mat);

    /// Gives a terrain material the shadow caster with the terrain bias, unless it already has a caster
    static void SetupTerrainShadowCaster(Ogre::Material& mat);

    /// Registers RoR's own RTSS sub render states. Call once, after RTSS is initialized.
    static void InstallSubRenderStates();

    /// Gives the material an RTSS technique now (instead of at its first draw) and adds "srs" to the render state
    /// of pass "pass_index". The material must not have its own shaders.
    /// @return False if RTSS can't shade the material and "srs" is destroyed then
    static bool AddSubRenderState(const Ogre::MaterialPtr& mat, unsigned short pass_index, Ogre::RTShader::SubRenderState* srs);

    /// Lets a custom terrain material (terrn2 `CustomMaterial`) receive sunlight and shadows, see RTSSTerrainNormal.h
    static void AddTerrainNormals(const Ogre::MaterialPtr& mat, const Ogre::TexturePtr& normal_map);

    static const int NUM_CASCADES = 4; //!< Sun shadow cascades (RTSS supports up to 4)

    /// Depth bias of the shadow casters (constant, slope scaled). Without it, 16-bit shadow depth (PF_DEPTH16) on large
    /// gently curved surfaces flickers around the surface's own depth: striped self-shadowing ("acne"). Negative: OGRE's
    /// positive bias pulls depth towards the (shadow) camera - meant for decals; on casters it put vehicles' sunlit tops
    /// into their own shadow. Too much detaches the shadow from the object.
    static constexpr float CASTER_DEPTH_BIAS = -2.f;
    static constexpr float CASTER_SLOPE_SCALE_BIAS = -3.f;

    /// The terrain needs more, its LOD levels don't line up and cast thin lines where they meet
    static constexpr float TERRAIN_CASTER_DEPTH_BIAS = -3.f;
    static constexpr float TERRAIN_CASTER_SLOPE_SCALE_BIAS = -6.f;

    ~RTSSManager();

    void setupShadows();
    void applyToTerrain(Ogre::TerrainMaterialGeneratorA::SM2Profile* matProfile);

    Ogre::PSSMShadowCameraSetup* pssmSetup = nullptr;

protected:

    void processPSSM();

    /// Shadow receiving stage in the RTSS scheme's render state - applies to every material RTSS shades
    Ogre::RTShader::SubRenderState* m_shadow_srs = nullptr;
};

/// @} // addtogroup Gfx

} // namespace RoR
