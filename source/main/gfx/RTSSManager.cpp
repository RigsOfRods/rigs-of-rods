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

#include "RTSSManager.h"
#include "CgSamplerLayout.h"
#include "RTSSAurigaPaint.h"
#include "RTSSNiceMetal.h"
#include "RTSSETSplat.h"
#include "RTSSTerrainNormal.h"
#include "RTSSPaged.h"

#include "Actor.h"
#include "CameraManager.h"
#include "GfxScene.h"

#include <Ogre.h>
#include <Terrain/OgreTerrain.h>
#include <Overlay/OgreOverlayManager.h>
#include <Overlay/OgreOverlayContainer.h>
#include <Overlay/OgreOverlay.h>
#include <OgreMaterialManager.h>
#include <Bites/OgreSGTechniqueResolverListener.h>
#include <RTShaderSystem/OgreRTShaderSystem.h>

#include <map>
#include <regex>
#include <unordered_set>

using namespace Ogre;
using namespace RoR;

namespace {

const char* CG_UNRUNNABLE_SCHEME = "RoR/OldCgDead"; //!< Scheme of the dead techniques of rescued materials
std::map<std::string, Ogre::Vector2> g_et_splat_scales; //!< ET splat scales by material name

const char* NO_SHADOW_CASTER_MAT = "RoR/NoShadowCaster";
const char* TERRAIN_SHADOW_CASTER_MAT = "RoR/TerrainShadowCaster";
const char* SHADOW_CASTER_MAT = "RoR/ShadowCaster";
const char* ALPHA_CASTER_SUFFIX = "/RoRShadowCaster"; //!< see SetupShadowCaster()

/// Shadow caster that draws nothing (writes neither color nor depth)
Ogre::MaterialPtr GetNoShadowCaster()
{
    Ogre::MaterialPtr mat = Ogre::MaterialManager::getSingleton().getByName(NO_SHADOW_CASTER_MAT, Ogre::RGN_DEFAULT);
    if (!mat)
    {
        mat = Ogre::MaterialManager::getSingleton().create(NO_SHADOW_CASTER_MAT, Ogre::RGN_DEFAULT);
        mat->setReceiveShadows(false);
        Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
        pass->setLightingEnabled(false);
        pass->setColourWriteEnabled(false);
        pass->setDepthWriteEnabled(false);
    }
    return mat;
}

/// Shadow caster materials themselves, the caster rules don't apply to them.
bool IsShadowCasterMaterial(const Ogre::Material* mat)
{
    const std::string& name = mat->getName();
    return name == SHADOW_CASTER_MAT || name == NO_SHADOW_CASTER_MAT || name == TERRAIN_SHADOW_CASTER_MAT
        || Ogre::StringUtil::endsWith(name, ALPHA_CASTER_SUFFIX, false)
        || Ogre::StringUtil::endsWith(name, "/ShadowCaster", false);
}

/// Gets the shared shadow caster material. Depth only. OGRE copies the textures and alpha test of alpha tested 
///objects that have no own caster into this pass per object (TextureShadowRenderer::deriveShadowCasterPass), 
/// which a generated shader never sees and GL3+/D3D11 have no fixed function to draw it with. 
/// SetupShadowCaster() gives those objects their own caster.
Ogre::MaterialPtr GetSharedShadowCaster(const std::string& name = SHADOW_CASTER_MAT,
    float depth_bias = RTSSManager::CASTER_DEPTH_BIAS, float slope_bias = RTSSManager::CASTER_SLOPE_SCALE_BIAS,
    Ogre::CullingMode culling = Ogre::CULL_CLOCKWISE)
{
    Ogre::MaterialPtr mat = Ogre::MaterialManager::getSingleton().getByName(name, Ogre::RGN_DEFAULT);
    if (!mat)
    {
        mat = Ogre::MaterialManager::getSingleton().create(name, Ogre::RGN_DEFAULT);
        mat->setReceiveShadows(false);
        Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
        pass->setLightingEnabled(false);
        pass->setDepthBias(depth_bias, slope_bias);
        pass->setCullingMode(culling);
        mat->compile();
        RTShader::ShaderGenerator& shadergen = RTShader::ShaderGenerator::getSingleton();
        shadergen.createShaderBasedTechnique(*mat, MaterialManager::DEFAULT_SCHEME_NAME, RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME);
        shadergen.validateMaterial(RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME, *mat);
    }
    return mat;
}

/// The caster is created on demand and kept in the same group as the material, so it gets destroyed with it.
/// The caster's name is the material's name + ALPHA_CASTER_SUFFIX, so SetupShadowCaster() can detect it and not create
/// another one. RTSSManager::RefreshMaterial() is called after the caster was created or its texture changed, so
/// RTSS can generate a shader for it.
Ogre::MaterialPtr GetAlphaTestedCaster(const Ogre::Material& mat, const Ogre::Pass& src)
{
    const std::string name = mat.getName() + ALPHA_CASTER_SUFFIX;
    const Ogre::TextureUnitState* src_tus = (src.getNumTextureUnitStates() > 0) ? src.getTextureUnitState(0) : nullptr;

    Ogre::MaterialPtr caster = Ogre::MaterialManager::getSingleton().getByName(name, mat.getGroup());
    if (caster)
    {
        Ogre::Pass* pass = caster->getTechnique(0)->getPass(0);
        const Ogre::TextureUnitState* tus = (pass->getNumTextureUnitStates() > 0) ? pass->getTextureUnitState(0) : nullptr;
        const std::string cur_tex = tus ? tus->getTextureName() : "";
        const std::string src_tex = src_tus ? src_tus->getTextureName() : "";
        if (cur_tex != src_tex)
        {
            pass->removeAllTextureUnitStates();
            if (src_tus) // Copy constructor with the new parent; operator= would keep the source pass as parent
                pass->addTextureUnitState(OGRE_NEW Ogre::TextureUnitState(pass, *src_tus));
            RTSSManager::RefreshMaterial(*caster);
        }
        return caster;
    }

    caster = Ogre::MaterialManager::getSingleton().create(name, mat.getGroup());
    caster->setReceiveShadows(false);
    Ogre::Pass* pass = caster->getTechnique(0)->getPass(0);
    pass->setLightingEnabled(false);
    pass->setAlphaRejectSettings(src.getAlphaRejectFunction(), src.getAlphaRejectValue());
    pass->setCullingMode(src.getCullingMode());
    pass->setManualCullingMode(src.getManualCullingMode());
    pass->setDepthBias(RTSSManager::CASTER_DEPTH_BIAS, RTSSManager::CASTER_SLOPE_SCALE_BIAS);
    if (src_tus)
        pass->addTextureUnitState(OGRE_NEW Ogre::TextureUnitState(pass, *src_tus));
    return caster;
}

/// Applies the material rules (Cg rescue, shadow casters) to all materials of a group, or all materials if empty
void ApplyMaterialRules(const Ogre::String& groupName, const std::string& what)
{
    int rescued = 0, no_caster = 0;
    auto it = Ogre::MaterialManager::getSingleton().getResourceIterator();
    while (it.hasMoreElements())
    {
        Ogre::MaterialPtr mat = Ogre::static_pointer_cast<Ogre::Material>(it.getNext());
        if (!groupName.empty() && mat->getGroup() != groupName)
            continue;
        if (RTSSManager::RescueMaterial(*mat))
            rescued++;
        if (RTSSManager::SetupShadowCaster(*mat))
            no_caster++;
    }
    if (rescued > 0)
        LOG(fmt::format("[RoR|RTSS] {} materials in {} have no runnable shaders, using fallbacks", rescued, what));
    if (no_caster > 0)
        LOG(fmt::format("[RoR|RTSS] {} invisible materials in {} cast no shadow", no_caster, what));
}

//TODO: Maybe the cg rescue to its own CgRescue.h/cpp

/// Resource group listener: applies the material rules to every material of a newly parsed group
class MaterialRulesListener: public Ogre::ResourceGroupListener
{
public:
    void resourceGroupScriptingEnded(const Ogre::String& groupName) override
    {
        ApplyMaterialRules(groupName, fmt::format("group '{}'", groupName));
    }
};

/// Whether any pass of the technique has a shader that can't run (unsupported language, e.g. Cg without plugin)
bool HasUnrunnableShaders(const Ogre::Technique* tech)
{
    const Ogre::GpuProgramType types[] = { Ogre::GPT_VERTEX_PROGRAM, Ogre::GPT_FRAGMENT_PROGRAM,
        Ogre::GPT_GEOMETRY_PROGRAM, Ogre::GPT_DOMAIN_PROGRAM, Ogre::GPT_HULL_PROGRAM };
    for (const Ogre::Pass* pass : tech->getPasses())
    {
        for (Ogre::GpuProgramType type : types)
        {
            if (!pass->hasGpuProgram(type))
                continue;
            // A program only knows it can't compile (e.g. Cg on Mesa, `vertex.weight` in arbvp1) once it was loaded
            const Ogre::GpuProgramPtr& prog = pass->getGpuProgram(type);
            if (!prog->isLoaded())
            {
                try { prog->load(); }
                catch (Ogre::Exception&) {}
            }
            // Cg compiles to an assembly program (the binding delegate); that one can fail while the Cg program is fine
            Ogre::GpuProgram* bound = prog->_getBindingDelegate();
            if (!prog->isSupported() || !bound || !bound->isSupported())
                return true;
        }
    }
    return false;
}

/// True if a pass has no shaders but a texture layout that needs them, like a cubemap and a 2D texture on the same UV set.
/// RTSS can't generate that and D3D11 has no fixed function to fall back to. Seen in FJ60v6, its FJ60dash shaders don't exist.
bool HasShaderOnlyTextureLayout(const Ogre::Technique* tech)
{
    for (const Ogre::Pass* pass : tech->getPasses())
    {
        if (pass->hasVertexProgram() || pass->hasFragmentProgram())
            continue;
        std::map<unsigned int, int> coord_set_dims; // UV set and its size (2 or 3)
        for (const Ogre::TextureUnitState* tus : pass->getTextureUnitStates())
        {
            bool generated_coords = false; // env_map or projective, no UVs needed
            for (const auto& effect : tus->getEffects())
                generated_coords = generated_coords || effect.second.type == Ogre::TextureUnitState::ET_ENVIRONMENT_MAP
                    || effect.second.type == Ogre::TextureUnitState::ET_PROJECTIVE_TEXTURE;
            if (generated_coords)
                continue;
            const int dims = (tus->getTextureType() == Ogre::TEX_TYPE_CUBE_MAP || tus->getTextureType() == Ogre::TEX_TYPE_3D) ? 3 : 2;
            auto found = coord_set_dims.find(tus->getTextureCoordSet());
            if (found == coord_set_dims.end())
                coord_set_dims[tus->getTextureCoordSet()] = dims;
            else if (found->second != dims)
                return true;
        }
    }
    return false;
}

/// Picks the texture unit most likely to hold the color (diffuse) texture, searching all passes of the technique:
/// * the texture named in the material name by the Blender exporter (.../SOLID/TEX/<texture>);
/// * the first 2D texture whose name doesn't suggest data (specular, normal, environment, damage, masks...),
///    skipping textures used by more than one unit (placeholders, e.g. ET coverage maps);
/// * the first such unique 2D texture, then the first 2D texture at all.
Ogre::TextureUnitState* FindDiffuseUnit(const Ogre::Material& mat, Ogre::Technique* tech)
{
    std::vector<Ogre::TextureUnitState*> units;
    std::map<std::string, int> uses;
    for (Ogre::Pass* pass : tech->getPasses())
    {
        for (Ogre::TextureUnitState* tus : pass->getTextureUnitStates())
        {
            if (tus->getTextureType() != Ogre::TEX_TYPE_2D || tus->getTextureName().empty())
                continue;
            units.push_back(tus);
            uses[tus->getTextureName()]++;
        }
    }
    if (units.empty())
        return nullptr;

    const size_t tex_pos = mat.getName().rfind("/TEX/");
    if (tex_pos != std::string::npos)
    {
        const std::string tex_name = mat.getName().substr(tex_pos + 5);
        for (Ogre::TextureUnitState* tus : units)
        {
            if (Ogre::StringUtil::match(tus->getTextureName(), tex_name, /*caseSensitive=*/false))
                return tus;
        }
    }

    static const std::regex data_hint("spec|[-_]s\\.|normal|nrm|[-_]n\\.|_nm|bump|env|cube|refl|dmg|damage|mask|_ao|occl|noise",
        std::regex::icase);

    // The texture unit's own name, e.g. 'diffusetex' or 'Diffuse_Map' (but not 'diffusedmgtex')
    static const std::regex diffuse_name("diffuse|albedo|basecolou?r", std::regex::icase);
    for (Ogre::TextureUnitState* tus : units)
    {
        if (std::regex_search(tus->getName(), diffuse_name) && !std::regex_search(tus->getName(), data_hint))
            return tus;
    }

    // A texture used more than twice is a placeholder (e.g. ET coverage maps); twice is common (diffuse + damage)
    Ogre::TextureUnitState* first_unique = nullptr;
    for (Ogre::TextureUnitState* tus : units)
    {
        if (uses[tus->getTextureName()] > 2)
            continue;
        if (!first_unique)
            first_unique = tus;
        if (!std::regex_search(tus->getTextureName(), data_hint))
            return tus;
    }
    return first_unique ? first_unique : units.front();
}

class RoRTechniqueResolver: public OgreBites::SGTechniqueResolverListener
{
public:
    using SGTechniqueResolverListener::SGTechniqueResolverListener;

    Ogre::Technique* handleSchemeNotFound(unsigned short schemeIndex, const Ogre::String& schemeName,
        Ogre::Material* mat, unsigned short lodIndex, const Ogre::Renderable* rend) override
    {
        if (schemeName != RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME)
            return nullptr;

        if (m_busy)
            return nullptr;
        struct BusyScope { bool& b; BusyScope(bool& x): b(x) { b = true; } ~BusyScope() { b = false; } } busy(m_busy);

        if (HasOwnShaders(mat))
            return nullptr;

        const std::string key = mat->getGroup() + "/" + mat->getName();
        if (m_failed.count(key))
            return nullptr;

        if (HasVertexColors(rend))
            UseVertexColorIfUnlit(mat);

        // Materials created in code after loading (RTSS copies the caster setting into its technique)
        RTSSManager::SetupShadowCaster(*mat);

        // This can throw (type mismatch etc) and would kill every frame. Log the material and let it use its own technique.
        Ogre::Technique* tech = nullptr;
        try
        {
            tech = SGTechniqueResolverListener::handleSchemeNotFound(schemeIndex, schemeName, mat, lodIndex, rend);
        }
        catch (Ogre::Exception& e)
        {
            LOG(fmt::format("[RoR|RTSS] Shader generation failed for material '{}' (group '{}'): {}",
                mat->getName(), mat->getGroup(), e.getDescription()));
            RTShader::ShaderGenerator::getSingleton().removeAllShaderBasedTechniques(*mat);
            tech = nullptr;
        }

        if (tech && (tech->getNumPasses() == 0 || !tech->getPass(0)->isProgrammable()))
        {
            RTShader::ShaderGenerator::getSingleton().removeAllShaderBasedTechniques(*mat);
            tech = nullptr;
        }
        if (!tech)
        {
            m_failed.insert(key);
            LOG(fmt::format("[RoR|RTSS] Could not generate a technique for material '{}' (group '{}'), using its own",
                mat->getName(), mat->getGroup()));
        }
        else if (IsShadowCasterMaterial(mat))
        {
            // The new technique unloaded the caster and OGRE only loads it along with the object's own material.
            // Without this, animated textures stand still in the shadow (waving flags).
            mat->load();
        }
        return tech;
    }

private:
    static bool HasVertexColors(const Ogre::Renderable* rend)
    {
        if (!rend)
            return false;
        if (dynamic_cast<const Ogre::BillboardSet*>(rend) || dynamic_cast<const Ogre::BillboardChain*>(rend))
            return true;
        const Ogre::VertexData* vd = nullptr;
        if (const Ogre::SubEntity* se = dynamic_cast<const Ogre::SubEntity*>(rend))
        {
            const Ogre::SubMesh* sm = se->getSubMesh();
            vd = sm->useSharedVertices ? sm->parent->sharedVertexData : sm->vertexData;
        }
        else
        {
            Ogre::RenderOperation op;
            const_cast<Ogre::Renderable*>(rend)->getRenderOperation(op);
            vd = op.vertexData;
        }
        return vd && vd->vertexDeclaration && vd->vertexDeclaration->findElementBySemantic(Ogre::VES_DIFFUSE);
    }

    static void UseVertexColorIfUnlit(Ogre::Material* mat)
    {
        for (Ogre::Technique* tech : mat->getTechniques())
        {
            if (tech->getSchemeName() != Ogre::MaterialManager::DEFAULT_SCHEME_NAME)
                continue;
            for (Ogre::Pass* pass : tech->getPasses())
            {
                if (!pass->getLightingEnabled() && pass->getVertexColourTracking() == Ogre::TVC_NONE)
                    pass->setVertexColourTracking(Ogre::TVC_DIFFUSE);
            }
        }
    }

    static bool HasOwnShaders(const Ogre::Material* mat)
    {
        for (const Ogre::Technique* tech : mat->getTechniques())
        {
            if (tech->getSchemeName() != Ogre::MaterialManager::DEFAULT_SCHEME_NAME)
                continue;
            for (const Ogre::Pass* pass : tech->getPasses())
            {
                if (pass->isProgrammable())
                    return true;
            }
        }
        return false;
    }

    std::unordered_set<std::string> m_failed;
    bool m_busy = false;
};

}

void RTSSManager::InstallTechniqueResolver()
{
    static RoRTechniqueResolver resolver(RTShader::ShaderGenerator::getSingletonPtr());
    Ogre::MaterialManager::getSingleton().addListener(&resolver);
}

Ogre::MaterialPtr RTSSManager::CloneMaterial(const Ogre::MaterialPtr& src, const std::string& new_name, const std::string& new_group)
{
    Ogre::MaterialPtr dst = src->clone(new_name, new_group);
    // clone() also copies RTSS techniques, but RTSS only removes them again if the source still carries its pass
    // tag - not when the source was itself a plain clone (e.g. PagedGeometry's '_Batched'). Such a stale technique
    // never gets its uniforms (lights, alpha test function 0 = always fail: invisible alpha-tested leaves).
    for (int i = (int)dst->getNumTechniques() - 1; i >= 0; i--)
    {
        if (dst->getTechnique(i)->getSchemeName() == RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME)
            dst->removeTechnique(i);
    }
    RTShader::ShaderGenerator::getSingleton().cloneShaderBasedTechniques(*src, *dst);
    return dst;
}

void RTSSManager::SetupTerrainShadowCaster(Ogre::Material& mat)
{
    for (Ogre::Technique* tech : mat.getTechniques())
    {
        if (!tech->getShadowCasterMaterial())
            tech->setShadowCasterMaterial(GetSharedShadowCaster(TERRAIN_SHADOW_CASTER_MAT, TERRAIN_CASTER_DEPTH_BIAS,
                TERRAIN_CASTER_SLOPE_SCALE_BIAS, Ogre::CULL_ANTICLOCKWISE));
    }
}

bool RTSSManager::SetupShadowCaster(Ogre::Material& mat)
{
    if (IsShadowCasterMaterial(&mat))
        return false;

    bool changed = false;
    for (Ogre::Technique* tech : mat.getTechniques())
    {
        if (tech->getSchemeName() != Ogre::MaterialManager::DEFAULT_SCHEME_NAME
            || tech->getNumPasses() == 0)
            continue;

        // Keep the author's shadow_caster_material (and the no shadow caster set earlier). Ours are redone:
        // a copied material (vehicles) carries the caster of the material it was copied from.
        const Ogre::MaterialPtr& cur_caster = tech->getShadowCasterMaterial();
        if (cur_caster && !Ogre::StringUtil::endsWith(cur_caster->getName(), ALPHA_CASTER_SUFFIX, false))
            continue;

        //Helper geometry (e.g. "tracks/trans" cab shells). OGRE's caster ignores color write.
        bool invisible = true;
        for (const Ogre::Pass* pass : tech->getPasses())
            invisible = invisible && !pass->getColourWriteEnabled();

        // Blended without depth write (headlight beam cones, glow planes). Nothing is cut away by
        // an alpha test, so a caster would draw their whole shape.
        const Ogre::Pass* first = tech->getPass(0);
        const bool see_through = first->isTransparent() && !first->getDepthWriteEnabled()
            && first->getAlphaRejectFunction() == Ogre::CMPF_ALWAYS_PASS;

        if (invisible || see_through)
        {
            tech->setShadowCasterMaterial(GetNoShadowCaster());
            changed = true;
        }
        else if (first->getAlphaRejectFunction() != Ogre::CMPF_ALWAYS_PASS)
        {
            tech->setShadowCasterMaterial(GetAlphaTestedCaster(mat, *first));
        }
    }
    return changed;
}

void RTSSManager::InstallMaterialRules()
{
    static MaterialRulesListener listener;
    Ogre::ResourceGroupManager::getSingleton().addResourceGroupListener(&listener);

    // Groups parsed before this point (RoR's own resource packs)
    ApplyMaterialRules("", "RoR's resource packs");
}

void RTSSManager::SetETSplatScale(const std::string& material_name, Ogre::Vector2 scale)
{
    g_et_splat_scales[material_name] = scale;
}

/// Rescue for ET (Editable Terrain) materials, they splat up to 9 textures with 3 coverage maps in Cg.
/// The generic rescue would just keep a coverage map. Pass 0 does the splatting (ETSplatSubRenderState) and
/// pass 1 multiplies ET's colour map over it. One pass would need 17 texture units with the 4 shadow cascades.
/// ET's normal mapped lighting isn't kept.
/// @return True if it was an ET material and got rescued.
bool RescueETSplat(Ogre::Material& mat)
{
    // Check every technique, a base material can add one first (ETTerrainMaterial_PSSM)
    Ogre::Pass* splat = nullptr;
    Ogre::Pass* colour = nullptr;
    for (Ogre::Technique* tech : mat.getTechniques())
    {
        if (tech->getSchemeName() != Ogre::MaterialManager::DEFAULT_SCHEME_NAME)
            continue;
        for (Ogre::Pass* pass : tech->getPasses())
        {
            if (!splat)
            {
                if (pass->hasFragmentProgram() && pass->getFragmentProgramName().find("PSSplat") != std::string::npos)
                    splat = pass;
            }
            else if (!colour && pass->getParent() == splat->getParent() && pass->getNumTextureUnitStates() == 1
                && pass->getSourceBlendFactor() == Ogre::SBF_DEST_COLOUR
                && pass->getDestBlendFactor() == Ogre::SBF_ZERO) // scene_blend modulate
            {
                colour = pass; // First one only, later ones can come from a base material
            }
        }
    }
    if (!splat)
        return false;

    // Coverage maps first, then 3 splat textures per coverage map (4, 8 or 12 units)
    const size_t num_units = splat->getNumTextureUnitStates();
    const int num_coverage = (int)num_units / 4;
    if (num_units % 4 != 0 || num_coverage < 1 || num_coverage > ETSplatSubRenderState::MAX_COVERAGE_MAPS)
        return false;
    // Textures can be missing (HillwayRoad_2_ground has no BMap3_DIF, LJGreeceBump has no RGBMap3)
    auto has_texture = [splat](size_t unit) { return !splat->getTextureUnitState(unit)->getTextureName().empty(); };
    Ogre::uint32 splat_mask = 0;
    for (int i = 0; i < 3 * num_coverage; i++)
    {
        if (has_texture(num_coverage + i) && has_texture(i / 3))
            splat_mask |= 1u << i;
    }
    if (splat_mask == 0)
        return false;

    Ogre::Vector2 scale(20.f, 20.f); // ET default
    auto found = g_et_splat_scales.find(mat.getName());
    if (found != g_et_splat_scales.end())
        scale = found->second;

    // Move the dead techniques out of the default scheme, same as the generic rescue
    for (Ogre::Technique* dead : mat.getTechniques())
    {
        if (dead->getSchemeName() == Ogre::MaterialManager::DEFAULT_SCHEME_NAME)
            dead->setSchemeName(CG_UNRUNNABLE_SCHEME);
    }
    RTShader::ShaderGenerator::getSingleton().removeAllShaderBasedTechniques(mat);

    Ogre::Technique* tech = mat.createTechnique();
    tech->setName("RoR/ETSplat");
    Ogre::Pass* pass = tech->createPass();
    pass->setLightingEnabled(true);
    pass->setCullingMode(splat->getCullingMode());
    for (int i = 0; i < (int)num_units; i++)
    {
        // Only the used textures, RTSS needs units for shadows too
        const bool used = (i < num_coverage)
            ? ETSplatSubRenderState::UsesCoverageMap(splat_mask, i) : (splat_mask & (1u << (i - num_coverage))) != 0;
        if (!used)
            continue;
        Ogre::TextureUnitState* tus = pass->createTextureUnitState(splat->getTextureUnitState(i)->getTextureName());
        tus->setTextureCoordSet(0);
        RTShader::ShaderGenerator::_markNonFFP(tus); // Sampled by ETSplatSubRenderState
    }

    std::string colour_name;
    if (colour && !colour->getTextureUnitState(0)->getTextureName().empty())
    {
        colour_name = colour->getTextureUnitState(0)->getTextureName();
        Ogre::Pass* colour_pass = tech->createPass();
        colour_pass->setLightingEnabled(false);
        colour_pass->setSceneBlending(Ogre::SBT_MODULATE);
        colour_pass->setDepthWriteEnabled(false);
        colour_pass->setDepthFunction(Ogre::CMPF_LESS_EQUAL);
        colour_pass->setCullingMode(splat->getCullingMode());
        colour_pass->createTextureUnitState(colour_name)->setTextureCoordSet(0);
    }

    auto* srs = static_cast<ETSplatSubRenderState*>(
        RTShader::ShaderGenerator::getSingleton().createSubRenderState(ETSplatSubRenderState::Type));
    srs->setup(scale, splat_mask);
    Ogre::MaterialPtr mat_ptr = Ogre::MaterialManager::getSingleton().getByName(mat.getName(), mat.getGroup());
    if (!mat_ptr || !RTSSManager::AddSubRenderState(mat_ptr, 0, srs))
    {
        LOG(fmt::format("[RoR|OldCg] Material '{}' (group '{}'): ET splatting could not be set up", mat.getName(), mat.getGroup()));
        return true; // Still counts as rescued
    }

    LOG(fmt::format("[RoR|OldCg] Material '{}' (group '{}'): ET splatting, {} coverage maps, scale {}x{}{}{}",
        mat.getName(), mat.getGroup(), num_coverage, scale.x, scale.y,
        found != g_et_splat_scales.end() ? "" : " (default)",
        colour_name.empty() ? "" : fmt::format(", colour map '{}'", colour_name)));
    return true;
}

/// Gives a rescued vehicle material the shading of its old Cg shader (RTSSNiceMetal.h, RTSSAurigaPaint.h).
/// Returns the name of the shading, or nullptr if it gets plain RTSS shading; `layout` tells where the texture slots came from.
static const char* UpgradeRescuedVehicleMaterial(Ogre::Material& mat, Ogre::Technique* rescue, const Ogre::Technique* dead, std::string& layout)
{
    Ogre::Pass* pass = rescue->getPass(0);
    if (pass->getNumTextureUnitStates() == 0)
        return nullptr; // No color texture
    Ogre::TextureUnitState* diffuse = pass->getTextureUnitState(0);

    // The Cg programs take textures by slot, the mod's .cg file says which slot is which (CgSamplerLayout.h)
    const Ogre::TextureUnitState* diffuse_slot = nullptr;
    // Highlight mask, 'speculartex' in NiceMetal, SimpleMetal and ple_specmap, 'specularTex' in Auriga
    const Ogre::TextureUnitState* spec = nullptr;
    // Reflection mask, the mask of a later pass with the environment map (NiceMetal_Reflect_*)
    const Ogre::TextureUnitState* reflect = nullptr;
    // Color when damaged, 'diffusedmgtex' in NiceMetal
    const Ogre::TextureUnitState* damage = nullptr;
    bool vertex_flags = false; // The first pass program read the damage/wetness flags
    bool transparent_program = false;
    bool nicemetal_program = false;
    bool auriga_paint = false;
    bool guessed = false;
    std::vector<std::string> layout_sources;
    for (unsigned short i = 0; i < dead->getNumPasses(); ++i)
    {
        const Ogre::Pass* dead_pass = dead->getPass(i);
        const CgSamplerLayout::ProgramInfo* cg = nullptr;
        if (dead_pass->hasFragmentProgram())
        {
            cg = CgSamplerLayout::FindProgram(dead_pass->getFragmentProgram());
            // Go by the entry point if known, RoR's 'NiceMetal_transp_PS_nodmg' ran the opaque 'main_nicemetal_fp_nodmg'
            std::string name = cg ? cg->entry : dead_pass->getFragmentProgramName();
            Ogre::StringUtil::toLowerCase(name);
            nicemetal_program = nicemetal_program || name.find("nicemetal") != std::string::npos
                || name.find("simplemetal") != std::string::npos || name.find("specmap") != std::string::npos;
            transparent_program = transparent_program || name.find("trans") != std::string::npos;
            auriga_paint = auriga_paint || name.find("aurigamatpaint") != std::string::npos;
        }

        if (cg && !cg->samplers.empty())
        {
            bool has_env = false;
            bool nicemetal_samplers[2] = {}; // NiceMetal copies under other names have the same samplers (Tatra T813)
            for (const CgSamplerLayout::Sampler& s : cg->samplers)
            {
                has_env = has_env || s.role == CgSamplerLayout::SamplerRole::ENV;
                nicemetal_samplers[0] = nicemetal_samplers[0] || s.name == "diffusetex";
                nicemetal_samplers[1] = nicemetal_samplers[1] || s.name == "speculartex";
            }
            nicemetal_program = nicemetal_program || (i == 0 && nicemetal_samplers[0] && nicemetal_samplers[1]);
            vertex_flags = vertex_flags || (i == 0 && cg->reads_vertex_color);
            for (const CgSamplerLayout::Sampler& s : cg->samplers)
            {
                if (s.unit < 0 || s.unit >= (int)dead_pass->getNumTextureUnitStates())
                    continue;
                const Ogre::TextureUnitState* tus = dead_pass->getTextureUnitState(s.unit);
                if (tus->getTextureName().empty())
                    continue;
                if (i == 0 && s.role == CgSamplerLayout::SamplerRole::DIFFUSE && !diffuse_slot)
                    diffuse_slot = tus;
                else if (i == 0 && s.role == CgSamplerLayout::SamplerRole::SPECULAR && !spec)
                    spec = tus;
                else if (i == 0 && s.role == CgSamplerLayout::SamplerRole::DAMAGE && !damage)
                    damage = tus;
                else if (i > 0 && has_env && s.role == CgSamplerLayout::SamplerRole::SPECULAR && !reflect)
                    reflect = tus;
            }
            if (std::find(layout_sources.begin(), layout_sources.end(), cg->layout_from) == layout_sources.end())
                layout_sources.push_back(cg->layout_from);
            continue;
        }

        // Unknown program, so guess from the unit names
        guessed = true;
        bool has_env = false;
        const Ogre::TextureUnitState* first_2d = nullptr;
        for (const Ogre::TextureUnitState* tus : dead_pass->getTextureUnitStates())
        {
            if (tus->getTextureType() == Ogre::TEX_TYPE_CUBE_MAP)
                has_env = true;
            if (tus->getTextureType() != Ogre::TEX_TYPE_2D || tus->getTextureName().empty()
                || tus->getTextureName() == diffuse->getTextureName())
                continue;
            if (!first_2d)
                first_2d = tus;
            std::string name = tus->getName() + " " + tus->getTextureNameAlias();
            Ogre::StringUtil::toLowerCase(name);
            if (!spec && i == 0 && name.find("spec") != std::string::npos)
                spec = tus;
        }
        if (!reflect && i > 0 && has_env)
            reflect = first_2d;
    }

    // Use the color texture the shader read if FindDiffuseUnit picked another one
    if (diffuse_slot && diffuse_slot->getTextureName() != diffuse->getTextureName())
    {
        pass->removeAllTextureUnitStates();
        diffuse = OGRE_NEW Ogre::TextureUnitState(pass, *diffuse_slot);
        pass->addTextureUnitState(diffuse);
        diffuse->setColourOperation(Ogre::LBO_MODULATE);
        diffuse->setTextureCoordSet(0);
    }

    for (const std::string& from : layout_sources)
        layout += (layout.empty() ? "texture slots from " : ", ") + from;
    if (guessed)
        layout += layout.empty() ? "texture slots guessed from unit names" : ", others guessed from unit names";

    if (!spec && !reflect)
        return nullptr;

    diffuse->setName("Diffuse_Map");
    auto add_unit = [&](const Ogre::TextureUnitState* src, const char* name)
    {
        Ogre::TextureUnitState* unit = OGRE_NEW Ogre::TextureUnitState(pass, *src);
        pass->addTextureUnitState(unit);
        unit->setName(name);
        unit->setTextureCoordSet(0); // The old shaders read every texture with the first UV set
    };
    if (spec)
        add_unit(spec, "Specular_Map");
    if (reflect)
        add_unit(reflect, "Reflect_Map");
    if (damage)
        add_unit(damage, "Dmg_Diffuse_Map");
    pass->setLightingEnabled(true);
    pass->setVertexColourTracking(Ogre::TVC_NONE); // The old shaders ignored diffuse vertexcolour
    pass->setSpecular(Ogre::ColourValue::White);

    if (auriga_paint)
        return AurigaPaint::ApplyToRescuedMaterial(mat, rescue) ? "Auriga paint" : nullptr;

    // NiceMetal/SimpleMetal wrote alpha 1 unless it was a '_transp' program, even in blended passes
    const bool transparent = transparent_program || (!nicemetal_program && pass->isTransparent());
    if (!NiceMetal::ApplyToRescuedMaterial(mat, rescue, transparent, vertex_flags))
        return nullptr;
    return vertex_flags ? "NiceMetal (damage/wetness on flexbodies)" : "NiceMetal";
}

bool RTSSManager::RescueMaterial(Ogre::Material& mat)
{
    Ogre::Technique* src = nullptr;
    Ogre::Technique* no_shaders = nullptr;
    std::vector<Ogre::Technique*> dead;
    for (Ogre::Technique* tech : mat.getTechniques())
    {
        if (tech->getSchemeName() != Ogre::MaterialManager::DEFAULT_SCHEME_NAME || tech->getNumPasses() == 0)
            continue;
        if (!HasUnrunnableShaders(tech) && !HasShaderOnlyTextureLayout(tech))
        {
            if (tech->getPass(0)->isProgrammable())
                return false; // Something can run, nothing to rescue
            if (!no_shaders)
                no_shaders = tech;
            continue;
        }
        if (!src)
            src = tech;
        dead.push_back(tech);
    }
    if (!src)
        return false;

    // Dead shaders plus a fallback without shaders: drop the dead ones so RTSS shades the fallback
    if (no_shaders)
    {
        for (Ogre::Technique* tech : dead)
            tech->setSchemeName(CG_UNRUNNABLE_SCHEME);
        RTShader::ShaderGenerator::getSingleton().removeAllShaderBasedTechniques(mat);
        LOG(fmt::format("[RoR|OldCg] Material '{}' (group '{}'): no runnable shaders, using its technique without shaders",
            mat.getName(), mat.getGroup()));
        return true;
    }

    try
    {
        if (RescueETSplat(mat))
            return true;
    }
    catch (Ogre::Exception& e)
    {
        LOG(fmt::format("[RoR|OldCg] Material '{}' (group '{}'): ET splatting failed: {}",
            mat.getName(), mat.getGroup(), e.getDescription()));
        return true; // Dead techniques are already out of the default scheme
    }

    // The color texture may be in any pass (e.g. ET materials: pass 1 Ambient has none, it's in Splatting)
    Ogre::TextureUnitState* diffuse_src = FindDiffuseUnit(mat, src);

    // Copy of the first technique, without shaders. Extra passes (specular/reflection passes written for the
    // shaders) would only add odd layers without them - keep the first.
    Ogre::Technique* tech = mat.createTechnique();
    *tech = *src;
    tech->setName("RoR/OldCg");

    // OGRE only checks the high level program, so a Cg technique whose compiled assembly fails still counts as
    // supported and would be drawn (as nothing). Move the dead techniques out of the default scheme and kept for
    // reading their inputs later and drop RTSS techniques generated from them; the resolver shades the rescue.
    for (Ogre::Technique* dead : mat.getTechniques())
    {
        if (dead != tech && dead->getSchemeName() == Ogre::MaterialManager::DEFAULT_SCHEME_NAME)
            dead->setSchemeName(CG_UNRUNNABLE_SCHEME);
    }
    RTShader::ShaderGenerator::getSingleton().removeAllShaderBasedTechniques(mat);
    while (tech->getNumPasses() > 1)
        tech->removePass(1);
    Ogre::Pass* pass = tech->getPass(0);
    const Ogre::GpuProgramType types[] = { Ogre::GPT_VERTEX_PROGRAM, Ogre::GPT_FRAGMENT_PROGRAM,
        Ogre::GPT_GEOMETRY_PROGRAM, Ogre::GPT_DOMAIN_PROGRAM, Ogre::GPT_HULL_PROGRAM };
    for (Ogre::GpuProgramType type : types)
    {
        if (pass->hasGpuProgram(type))
            pass->setGpuProgram(type, Ogre::GpuProgramPtr());
    }

    // Keep only the color texture; the others (specular, normal, environment...) were inputs for the shaders
    pass->removeAllTextureUnitStates();
    if (diffuse_src)
    {
        Ogre::TextureUnitState* diffuse = OGRE_NEW Ogre::TextureUnitState(pass, *diffuse_src);
        pass->addTextureUnitState(diffuse);
        diffuse->setColourOperation(Ogre::LBO_MODULATE);
        diffuse->setTextureCoordSet(0);
    }

    std::string layout;
    const char* shading = UpgradeRescuedVehicleMaterial(mat, tech, src, layout);
    const std::string texture = pass->getNumTextureUnitStates() ? pass->getTextureUnitState(0)->getTextureName() : "(none)";
    if (shading)
    {
        LOG(fmt::format("[RoR|OldCg] Material '{}' (group '{}'): no runnable shaders, using {} shading with its texture '{}' ({})",
            mat.getName(), mat.getGroup(), shading, texture, layout));
        return true;
    }

    LOG(fmt::format("[RoR|OldCg] Material '{}' (group '{}'): no runnable shaders, using its texture '{}'",
        mat.getName(), mat.getGroup(), texture));
    return true;
}

void RTSSManager::RefreshMaterial(Ogre::Material& mat)
{
    auto& shader_gen = RTShader::ShaderGenerator::getSingleton();
    shader_gen.invalidateMaterial(RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME, mat);
    shader_gen.validateMaterial(RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME, mat);
}

void RTSSManager::LimitLightCount()
{
    // RTSS sizes its light arrays from the number of lights in the frustum, which is unbounded so one vehicle's
    // flares alone push it past 70. OGRE never binds more than OGRE_MAX_SIMULTANEOUS_LIGHTS to a pass, so
    // everything above that is dead weight and on D3D9 the oversized arrays overrun the ps_3_0 constant register
    // budget and the shader fails to assemble; elsewhere it costs shader time and causes shader rebuilds
    // whenever the number of visible lights changes.
    RTShader::RenderState* scheme_render_state = RTShader::ShaderGenerator::getSingleton().getRenderState(MSN_SHADERGEN);
    scheme_render_state->setLightCountAutoUpdate(false);
    scheme_render_state->setLightCount(OGRE_MAX_SIMULTANEOUS_LIGHTS);
}

void RTSSManager::PackShaderVaryings()
{
    // D3D9 only has room for 10 varyings and grass on LJGreece needed 11, so pack them
    if (Root::getSingleton().getRenderSystem()->getName() == "Direct3D9 Rendering Subsystem")
        RTShader::ShaderGenerator::getSingleton().setVertexShaderOutputsCompactPolicy(RTShader::VSOCP_MEDIUM);
}

void RTSSManager::InstallSubRenderStates()
{
    // RTSS keeps the factory for the rest of the process, and RoR never shuts
    // RTSS down. A static object would be destroyed at exit while materials still hold its
    // sub render states since OGRE asserts on that and the game aborts.
    RTShader::ShaderGenerator::getSingleton().addSubRenderStateFactory(new PagedFadeSubRenderStateFactory());
    RTShader::ShaderGenerator::getSingleton().addSubRenderStateFactory(new GrassSubRenderStateFactory());
    RTShader::ShaderGenerator::getSingleton().addSubRenderStateFactory(new SpriteSubRenderStateFactory());
    // TODO: Hide behind a SDR/HDR flag later
    RTShader::ShaderGenerator::getSingleton().addSubRenderStateFactory(new NiceMetalSubRenderStateFactory());
    RTShader::ShaderGenerator::getSingleton().addSubRenderStateFactory(new AurigaPaintSubRenderStateFactory());
    RTShader::ShaderGenerator::getSingleton().addSubRenderStateFactory(new ETSplatSubRenderStateFactory());
    RTShader::ShaderGenerator::getSingleton().addSubRenderStateFactory(new TerrainNormalSubRenderStateFactory());
}

bool RTSSManager::AddSubRenderState(const Ogre::MaterialPtr& mat, unsigned short pass_index, RTShader::SubRenderState* srs)
{
    // Textures are final now. (The material gets its RTSS technique here - the technique resolver, which sets up
    // casters too, never sees it.)
    RTSSManager::SetupShadowCaster(*mat);

    RTShader::ShaderGenerator& shadergen = RTShader::ShaderGenerator::getSingleton();
    // RTSS only considers supported techniques such as compile() is what finds them.
    if (mat->getSupportedTechniques().empty())
    {
        mat->compile();
    }
    shadergen.createShaderBasedTechnique(*mat, MaterialManager::DEFAULT_SCHEME_NAME, MSN_SHADERGEN);
    RTShader::RenderState* render_state = shadergen.getRenderState(MSN_SHADERGEN, *mat, pass_index);
    if (!render_state)
    {
        LOG(fmt::format("[RoR|RTSS] No shader render state for material '{}' pass {}, can't add '{}'",
            mat->getName(), pass_index, srs->getType()));
        shadergen.destroySubRenderState(srs);
        return false;
    }
    render_state->addTemplateSubRenderState(srs);
    shadergen.invalidateMaterial(MSN_SHADERGEN, *mat);
    return true;
}

void RTSSManager::AddTerrainNormals(const Ogre::MaterialPtr& mat, const Ogre::TexturePtr& normal_map)
{
    if (mat->getSupportedTechniques().empty())
        mat->compile();

    for (Ogre::Technique* tech : mat->getSupportedTechniques())
    {
        if (tech->getSchemeName() != Ogre::MaterialManager::DEFAULT_SCHEME_NAME)
            continue;

        for (unsigned short i = 0; i < tech->getNumPasses(); i++)
        {
            Ogre::Pass* pass = tech->getPass(i);
            if (pass->isProgrammable() || !pass->getLightingEnabled())
                continue; // Own shaders or no lighting
            unsigned short light_pass_index = i;
            if (pass->getNumTextureUnitStates() + NUM_CASCADES + 1 > OGRE_MAX_TEXTURE_LAYERS && i == 0)
            {
                // Too many textures for one pass (ET with 3 coverage maps), multiply the sunlight over the ground at the end.
                // Half brightness and 2x multiply, light brighter than white would get cut off otherwise
                Ogre::Pass* light_pass = tech->createPass();
                light_pass->setAmbient(pass->getAmbient() * 0.5f);
                light_pass->setDiffuse(pass->getDiffuse() * 0.5f);
                light_pass->setSelfIllumination(pass->getSelfIllumination() * 0.5f);
                light_pass->setSceneBlending(Ogre::SBF_DEST_COLOUR, Ogre::SBF_SOURCE_COLOUR);
                light_pass->setDepthWriteEnabled(false);
                light_pass->setDepthFunction(Ogre::CMPF_LESS_EQUAL);
                light_pass->setCullingMode(pass->getCullingMode());
                pass->setLightingEnabled(false);
                light_pass_index = tech->getNumPasses() - 1;
            }
            else if (pass->getNumTextureUnitStates() + NUM_CASCADES + 1 > OGRE_MAX_TEXTURE_LAYERS)
            {
                LOG(fmt::format("[RoR|RTSS] Terrain material '{}' pass {} has too many textures, it gets no sunlight", mat->getName(), i));
                continue;
            }
            auto* srs = static_cast<TerrainNormalSubRenderState*>(
                RTShader::ShaderGenerator::getSingleton().createSubRenderState(TerrainNormalSubRenderState::Type));
            srs->setNormalMap(normal_map);
            AddSubRenderState(mat, light_pass_index, srs);
            if (light_pass_index != i)
                break; // It lights the passes before it too
        }
        break; // RTSS uses the first one
    }
}


void RTSSManager::setupShadows()
{
    if (App::gfx_shadow_type->getEnum<GfxShadowType>() == GfxShadowType::NONE)
        return;

    this->processPSSM();
}

namespace {

/// Shadow quality presets (`gfx_shadow_quality`)
struct ShadowPreset
{
    int sizes[RTSSManager::NUM_CASCADES]; //!< Shadow map size per cascade
    float distance;                       //!< Meters, sun shadows end here
    int grass_cascades;                   //!< Cascades grass casts into (NEAR_SHADOW_CASTER)
    int tree_cascades;                    //!< Cascades batched trees cast into (MID_SHADOW_CASTER)
    const char* filter;                   //!< RTSS PCF filter
};

const ShadowPreset SHADOW_PRESETS[] = {
    { { 1024, 1024,  512,  512 }, 150.f, 1, 2, "pcf4"  }, // Low
    { { 2048, 1024, 1024, 1024 }, 250.f, 2, 3, "pcf4"  }, // Medium
    { { 2048, 2048, 2048, 1024 }, 400.f, 3, 3, "pcf16" }, // High
    { { 4096, 4096, 2048, 2048 }, 600.f, 3, 4, "pcf16" }, // Ultra
};

/// Limits grass and batched trees to the nearer shadow cascades (see ShadowPreset)
class VegetationShadowCasterListener: public Ogre::ShadowTextureListener
{
public:
    void shadowTextureCasterPreViewProj(Ogre::Light*, Ogre::Camera* cam, size_t iteration) override
    {
        // iteration = cascade index (only the sun casts shadows)
        Ogre::uint32 mask = 0xFFFFFFFF;
        if (iteration >= (size_t)grass_cascades)
            mask &= ~(Ogre::uint32)NEAR_SHADOW_CASTER;
        if (iteration >= (size_t)tree_cascades)
            mask &= ~(Ogre::uint32)MID_SHADOW_CASTER;
        if (Ogre::Viewport* vp = cam->getViewport())
            vp->setVisibilityMask(mask);
    }

    void shadowTexturesUpdated(size_t) override
    {
        // OGRE leaves the last blended object's textures here, RTSS throws if it rebuilds the caster with them
        Ogre::Pass* pass = GetSharedShadowCaster()->getTechnique(0)->getPass(0);
        if (pass->getNumTextureUnitStates() > 0)
            pass->removeAllTextureUnitStates();
    }

    int grass_cascades = 2;
    int tree_cascades = 3;
};

VegetationShadowCasterListener g_vegetation_caster_listener;

} // namespace

RTSSManager::~RTSSManager()
{
    if (App::GetGfxScene()->GetSceneManager())
        App::GetGfxScene()->GetSceneManager()->removeShadowTextureListener(&g_vegetation_caster_listener);

    // Remove the shadow stage from the RTSS scheme again, otherwise every terrain load adds another one
    auto* shader_gen = RTShader::ShaderGenerator::getSingletonPtr();
    if (m_shadow_srs && shader_gen)
    {
        RTShader::RenderState* scheme_rs = shader_gen->getRenderState(RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME);
        scheme_rs->removeSubRenderState(m_shadow_srs);
        shader_gen->invalidateScheme(RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME);
        m_shadow_srs = nullptr;
    }
    if (pssmSetup && App::GetGfxScene()->GetSceneManager())
    {
        App::GetGfxScene()->GetSceneManager()->setShadowTechnique(Ogre::SHADOWTYPE_NONE);
        App::GetGfxScene()->GetSceneManager()->setShadowCameraSetup(Ogre::ShadowCameraSetupPtr()); // Deletes `pssmSetup`
        pssmSetup = nullptr;
    }
}

void RTSSManager::processPSSM()
{
    Ogre::SceneManager* sm = App::GetGfxScene()->GetSceneManager();
    const ShadowPreset& preset = SHADOW_PRESETS[Ogre::Math::Clamp(App::gfx_shadow_quality->getInt(), 0, 3)];
    const float shadow_distance = preset.distance;

    sm->setShadowTechnique(Ogre::SHADOWTYPE_TEXTURE_MODULATIVE_INTEGRATED);
    sm->setShadowDirLightTextureOffset(0);
    sm->setShadowFarDistance(shadow_distance);
    sm->setShadowTextureCountPerLightType(Ogre::Light::LT_DIRECTIONAL, NUM_CASCADES);
    sm->setShadowTextureCountPerLightType(Ogre::Light::LT_SPOTLIGHT, NUM_CASCADES);
    sm->setShadowTextureCountPerLightType(Ogre::Light::LT_POINT, NUM_CASCADES);
    sm->setShadowTextureCount(NUM_CASCADES);

    // Casters may shadow themselves (vehicle roof onto trunk, mirrors, wheel arches ...)
    sm->setShadowTextureSelfShadow(true);

    // OGRE draws the sides facing away from the sun by default. The sole of a shoe touches the ground,
    // so the shadow next to it was missing and characters seemed to float.
    sm->setShadowCasterRenderBackFaces(false);

    // Caster for everything without an own caster (see SetupShadowCaster())
    sm->setShadowTextureCasterMaterial(GetSharedShadowCaster());

    // The way I understood this is that the shadow cameras only render depth, which receivers
    // compare against their own depth. With color textures the caster material writes a color,
    // which is meaningless for the receivers' comparison, so shadows pop in and out with the camera and casters
    // can't shadow themselves. PF_DEPTH16 is the only depth render target our GL render system accepts
    // OGRE silently replaces other depth formats with a color format. So we force PF_DEPTH16 here.
    // might be worth investigating PF_DEPTH24 later, but our current older render systems may not support it.

    for (int i = 0; i < NUM_CASCADES; i++)
    {
        sm->setShadowTextureConfig(i, preset.sizes[i], preset.sizes[i], PF_DEPTH16);
    }

    // Split distances: mostly logarithmic (lambda 0.95 = more resolution near the camera). Starts at 1 m rather than
    // the camera's near clip (0.01 m), which would make the first cascade uselessly small.
    pssmSetup = new StableCSMShadowCameraSetup(); // our own PSSM with stable cascades, see RTSSManager.h
    pssmSetup->calculateSplitPoints(NUM_CASCADES, /*nearDist=*/1.0f, shadow_distance, /*lambda=*/0.95f);
    pssmSetup->setSplitPadding(1.0f);
    sm->setShadowCameraSetup(Ogre::ShadowCameraSetupPtr(pssmSetup));

    // Shadow receiving for every material RTSS shades: one stage in the RTSS scheme's render state, with the real
    // split distances. (Before, only materials derived from RoR's managed bases received shadows, through an
    // `rtshader_system { shadow_mapping light_count 4 }` block that treated the cascades as 4 separate lights.)
    auto* shader_gen = RTShader::ShaderGenerator::getSingletonPtr();
    RTShader::RenderState* scheme_rs = shader_gen->getRenderState(RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME);
    m_shadow_srs = shader_gen->createSubRenderState(RTShader::SRS_SHADOW_MAPPING);
    m_shadow_srs->setParameter("split_points", Ogre::Any(pssmSetup->getSplitPoints()));
    m_shadow_srs->setParameter("filter", preset.filter);
    scheme_rs->addTemplateSubRenderState(m_shadow_srs);
    shader_gen->invalidateScheme(RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME);

    g_vegetation_caster_listener.grass_cascades = preset.grass_cascades;
    g_vegetation_caster_listener.tree_cascades = preset.tree_cascades;
    sm->removeShadowTextureListener(&g_vegetation_caster_listener); // Not twice
    sm->addShadowTextureListener(&g_vegetation_caster_listener);

    // Log what OGRE actually created. It will fall back to other formats silently.
    std::string splits;
    for (Ogre::Real d : pssmSetup->getSplitPoints())
        splits += fmt::format(" {:.1f}", d);
    LOG(fmt::format("[RoR|RTSS] {} cascades, distance {:.0f} m, splits (m):{}", NUM_CASCADES, shadow_distance, splits));
    for (size_t i = 0; i < NUM_CASCADES; i++)
    {
        const Ogre::TexturePtr& tex = sm->getShadowTexture(i);
        LOG(fmt::format("[RoR|RTSS] Shadow texture {}: {}x{} {}", i, tex->getWidth(), tex->getHeight(),
            Ogre::PixelUtil::getFormatName(tex->getFormat())));
    }
}

void RTSSManager::applyToTerrain(Ogre::TerrainMaterialGeneratorA::SM2Profile* matProfile)
{
    if (pssmSetup)
    {
        LOG("[RoR|Terrain] Enabling PSSM...");
        matProfile->setReceiveDynamicShadowsEnabled(true);
        matProfile->setReceiveDynamicShadowsPSSM(pssmSetup);
        matProfile->setLightmapEnabled(false);

        App::GetGameContext()->GetTerrain()->getMainLight()->setCastShadows(true);

    }
}

void StableCSMShadowCameraSetup::getShadowCamera(const SceneManager* sm, const Camera* cam, const Viewport* vp,
                                                 const Light* light, Camera* texCam, size_t iteration) const
{
    // Taken from Ogre::PSSMShadowCameraSetup::getShadowCamera() and modified to snap the shadow camera to whole texels
    if (light->getType() != Light::LT_DIRECTIONAL)
    {
        DefaultShadowCameraSetup::getShadowCamera(sm, cam, vp, light, texCam, iteration);
        return;
    }

    // This cascade's slice of the view frustum (with padding, so nearby cascades overlap a little)
    const SplitPointList& splits = this->getSplitPoints();
    Real nearDist = splits[iteration];
    Real farDist = splits[iteration + 1];
    if (iteration > 0)
        nearDist -= this->getSplitPadding();
    if (iteration < this->getSplitCount() - 1)
        farDist += this->getSplitPadding();

    // Bounding sphere of the slice. Its radius only depends on FOV/aspect/split distances, so the shadow map
    // always covers the same world area with no resizing when the camera turns
    const Real tanY = Math::Tan(cam->getFOVy() * 0.5f);
    const Real tanX = tanY * cam->getAspectRatio();
    const Real kNear = (tanX * tanX + tanY * tanY) * nearDist * nearDist;
    const Real kFar = (tanX * tanX + tanY * tanY) * farDist * farDist;
    // Centre on the view axis at the distance `z` that minimizes the radius
    Real z = (farDist * farDist - nearDist * nearDist + kFar - kNear) / (2.f * (farDist - nearDist));
    z = Math::Clamp(z, nearDist, farDist);
    Real radius = Math::Sqrt(std::max((farDist - z) * (farDist - z) + kFar, (z - nearDist) * (z - nearDist) + kNear));
    radius = Math::Ceil(radius * 16.f) / 16.f; // Quantize against float noise

    Vector3 center = cam->getDerivedPosition() + cam->getDerivedDirection() * z;

    // Light space basis; the shadow camera looks along the light direction
    const Vector3 dir = light->getDerivedDirection().normalisedCopy();
    const Vector3 up = (Math::Abs(dir.dotProduct(Vector3::UNIT_Y)) > 0.99f) ? Vector3::UNIT_Z : Vector3::UNIT_Y;
    const Matrix3 rot = Math::lookRotation(-dir, up);

    // Snap the centre to whole shadow texels in light space, so texels don't crawl over the ground as the camera moves
    const auto& configs = sm->getShadowTextureConfigList();
    const Real texSize = (iteration < configs.size()) ? (Real)configs[iteration].width : 1024.f;
    const Real texel = (2.f * radius) / texSize;
    Vector3 ls = rot.transpose() * center;
    ls.x = Math::Floor(ls.x / texel) * texel;
    ls.y = Math::Floor(ls.y / texel) * texel;
    center = rot * ls;

    // Pull the camera back towards the light so casters outside the slice (hills, tall buildings) still cast into it
    const Real backoff = radius + 500.f;

    texCam->setCustomViewMatrix(false);
    texCam->setCustomProjectionMatrix(false);
    texCam->setProjectionType(PT_ORTHOGRAPHIC);
    texCam->setOrthoWindow(2.f * radius, 2.f * radius);
    texCam->setNearClipDistance(1.f);
    texCam->setFarClipDistance(backoff + radius);
    texCam->getParentNode()->setPosition(center - dir * backoff);
    texCam->getParentNode()->setOrientation(rot);

    // OGRE finds the casters with a separate culling camera that shares texCam's node. DefaultShadowCameraSetup
    // gives it a box of twice the light's shadow far distance around the camera wih is the same for every cascade,
    // so each cascade drew every caster in range. Give it this cascade's own projection instead.
    if (Camera* cullCam = dynamic_cast<Camera*>(texCam->getCullingFrustum()))
    {
        cullCam->setCustomViewMatrix(false);
        cullCam->setCustomProjectionMatrix(false);
        cullCam->setProjectionType(PT_ORTHOGRAPHIC);
        cullCam->setOrthoWindow(2.f * radius, 2.f * radius);
        cullCam->setNearClipDistance(1.f);
        cullCam->setFarClipDistance(backoff + radius);
    }
}
