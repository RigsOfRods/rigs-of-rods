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

/// @file RTSSNiceMetal.h
/// @author Rafael Galvan, 12/06/2026
/// @brief The classic "NiceMetal" vehicle look as an RTSS sub render state (SRS).
/// @note THIS SHOULD BE CONSIDERED DEPRECATED! AND CAN BE REMOVED AT ANY TIME!
///
/// WHY NOT TRANSLATE CG TO GLSL?
/// ----------------------------------------------------------------
///
/// I looked at SpeciesX's AI Cg to GLSL converter, but it doesn't handle the SGX extensions (textureCubeLod, texture2DLod)
/// doesn't get the vertex color, and the generated GLSL is not compatible with OGRE's RTSS. The Cg code is also a bit messy.
/// The result is so-so, and looks the same or worse than the original Cg code (and still, without shadows).
///
/// WHAT THIS IS
/// ----------------------------------------------------------------
///
/// Up to OGRE 1.11, vehicles were shaded by Cg programs. RoR's own nicemetal_mm.cg for the managed materials
/// of truck files, and copies of nicemetal.cg (NiceMetal, SimpleMetal, ple_specmap) shipped inside mods. 
/// OGRE 14 has no Cg on GL3+ and D3D11, so those materials lost their shaders. This sub render state rebuilds
/// the same look on top of RTSS, so every vehicle keeps its authored appearance in the
/// SDR renderer. The shader code is in resources/rtshader/SGXLib_NiceMetal.glsl.
///
/// WHO GETS IT
/// ----------------------------------------------------------------
///
/// - Managed materials (truck file 'managedmaterials') with a specular or damage map, see ApplyToManagedMaterial().
///   Plain diffuse ones keep the regular RTSS shading.
/// - Mod materials whose Cg programs can't run. RTSSManager::RescueMaterial() builds a plain technique, finds
///   the old specular map and reflection mask in the dead technique and calls ApplyToRescuedMaterial().
///   Mod files are never changed, everything happens on the loaded material. Other old shaders get their own
///   sub render state (RTSSAurigaPaint.h, see Dodge Viper).
///
/// THE ORIGINAL NICEMETAL (Cg), TWO PASSES (disclaimer, AI helped here)
///
///   pass 1 (alpha blended):
///     surface = lerp(Diffuse_Map, Dmg_Diffuse_Map, damage) * (1 - wet/3)
///     mask    = Specular_Map + wet/3 - damage/2
///     color   = lerp(lightDiffuse * surface * N.L + surface * ambient,  lightSpecular * N.H^127,  mask)
///     alpha   = 1, or Diffuse_Map alpha for the '_transp' programs
///   pass 2 (additive):
///     color  += texCUBE(EnvironmentTexture, reflect(eye, N) with z flipped) * mask
///
/// "damage" and "wet" are the alpha and blue of the vertex color, written per node by FlexBody::updateBlend().
/// The specular map is not a gloss map, and where it is bright, the paint is replaced by the highlight and the
/// reflection, which is how chrome and glass were made.
///
/// HOW THIS VERSION DIFFERS
/// ----------------------------------------------------------------
///
/// - One pass. The reflection rides in the specular slot that RTSS adds at the end, instead of a second pass.
/// - Lighting comes from RTSS (FFP_Lights), so every light up to OGRE_MAX_SIMULTANEOUS_LIGHTS, not only light 0,
///   and the sun is shadowed by the PSSM cascades. The old shaders had no shadow receiving.
/// - Ambient is RTSS's scene color (ambient times the pass ambient, white here), the same value as before.
/// - The highlight uses the pass specular (white) and shininess (127), which were Cg program parameters.
/// - Glass multiplies the lit color by alpha and blends with 'one one_minus_src_alpha' (premultiplied), so
///   the reflection still adds in full like the old additive pass. A plain alpha blend would scale it by the
///   glass alpha and make windows clear with a silver frame.
/// - Separate reflection mask, where mod materials often give pass 2 its own mask ("reflectivetex"), different from
///   the highlight mask in pass 1 (Brett's Toyota: "Shiny.png" vs "Yota-TEX_S.png"). It becomes Reflect_Map.
///   Without one, Specular_Map masks both like managed materials always did.
/// - Every texture is sampled with UV set 0, as the Cg did, whatever the material's tex_coord_set says.
/// - Vertex flags are read only for flexbodies, so other meshes have no vertex colors and count as clean and dry.
///   Rescued mod materials get them on flexbodies through a copy of the material, see GetFlexbodyVariant().
/// - RTSS applies scene fog afterwards, the Cg had none. With premultiplied glass the fog is slightly off.
///
/// KNOWN LIMITATIONS
/// ----------------------------------------------------------------
///
/// - The old shaders received no shadows, so shaded parts (interiors, wheel wells, the side next to another
///   vehicle) are darker than people will remember.
/// - Rescued mod materials get damage/wetness only where the old program read the vertex color (NiceMetal, not
///   SimpleMetal, ple_specmap or the nocolor reflection) and only on flexbodies. Each flexbody material is one more
///   material copy and shader program per actor.
/// - Mod textures are matched by the texture slots of the old program (CgSamplerLayout.h), read from the mod's .cg
///   file or a table of known entry points. Only unknown programs fall back to a guess, where the highlight mask is a
///   unit with "spec" in its name or alias and the reflection mask the first 2D texture of a later pass with a cube
///   map. Only NiceMetal, SimpleMetal, ple_specmap and their copies (here) and AurigaMatPaint (RTSSAurigaPaint.h)
///   are remade, other Cg shaders get plain RTSS diffuse.
/// - A missing mask texture is black, so that part never blends to the highlight (same as the old Cg).
/// - Seen from the front, the old shader showed a thin black frame around the Gavril's windows and ours doesn't.
///   The cause is unknown.
/// - Spotlights cast no shadows, headlights shine through vehicles.
/// - Every pixel runs the full RTSS light loop and 4 shadow cascade lookups, where the Cg lit one light.
///   One pass instead of two makes up for it in our tests, but many lit vehicles at night are untested.
/// - Each option combination (transparent, premultiplied, flexbody, reflection mask) is its own shader
///   program, so more compiling on a cold shader cache.
/// - Rescued materials are changed in memory (texture unit names, blending, lighting, shininess), so scripts that
///   look up those units by name or index see the new layout. Mod files are never touched.
/// - Depends on RTSS internals (_markNonFFP, stage numbers, the specular slot), so OGRE updates may break it.

#pragma once

#include <OgreMaterial.h>
#include <OgreShaderSubRenderState.h>

namespace RoR {

/// @addtogroup Gfx
/// @{

/// Applies the NiceMetal sub render state to vehicle materials.
class NiceMetal
{
public:

    /// Truck file managed material (BaseTechnique/BaseRender, units Diffuse_Map, Dmg_Diffuse_Map, Specular_Map, Reflect_Map),
    /// call after the textures are set
    static void ApplyToManagedMaterial(const Ogre::MaterialPtr& mat, bool transparent, bool is_flexbody);

    /// Rescue technique of a dead NiceMetal, SimpleMetal or ple_specmap material, with units Diffuse_Map and Specular_Map and/or Reflect_Map.
    /// With `vertex_flags` the old program read the damage/wetness flags, flexbodies then get them through GetFlexbodyVariant()
    static bool ApplyToRescuedMaterial(Ogre::Material& mat, Ogre::Technique* rescue, bool transparent, bool vertex_flags);

    /// Copy of a rescued material with the damage/wetness flags on, cached by name. Other materials come back unchanged
    static Ogre::MaterialPtr GetFlexbodyVariant(const Ogre::MaterialPtr& mat);

private:

    static bool Apply(Ogre::Material& mat, Ogre::Technique* tech, bool transparent, bool is_flexbody);
};

/// Classic vehicle look on top of RTSS lighting, see the file comment
class NiceMetalSubRenderState : public Ogre::RTShader::SubRenderState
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
    int m_damage_sampler = -1;
    int m_specular_sampler = -1;
    int m_reflect_sampler = -1; //!< Own reflection mask (old NiceMetal reflection pass), else the specular map
    int m_env_sampler = -1;
    bool m_transparent = false;
    bool m_premultiplied = false; //!< Blend "one one_minus_src_alpha" with lit color times alpha, reflection on top
    bool m_is_flexbody = true; //!< Only flexbodies have vertex colors (VES_DIFFUSE), reading a missing COLOR0 fails on some render systems
};

class NiceMetalSubRenderStateFactory : public Ogre::RTShader::SubRenderStateFactory
{
public:

    const Ogre::String& getType() const override { return NiceMetalSubRenderState::Type; }

protected:

    Ogre::RTShader::SubRenderState* createInstanceImpl() override { return new NiceMetalSubRenderState; }
};

/// @} // addtogroup Gfx

} // namespace RoR
