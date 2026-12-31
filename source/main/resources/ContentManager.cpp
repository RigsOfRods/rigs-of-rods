/*
    This source file is part of Rigs of Rods
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer
    Copyright 2013-2018 Petr Ohlidal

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

#include "ContentManager.h"


#include <Overlay/OgreOverlayManager.h>
#include <Overlay/OgreOverlay.h>


#include "Application.h"
#include "ErrorUtils.h"
#include "SoundScriptManager.h"
#include "OgreScriptCompat.h"
#include "CgSamplerLayout.h"
#include "SkinFileFormat.h"
#include "Language.h"
#include "PlatformUtils.h"
#include "RTSSManager.h"

#include "CacheSystem.h"

#include "OgreShaderParticleRenderer.h"

// Removed by Skybon as part of OGRE 1.9 port 
// Disabling temporarily for 1.8.1 as well. ~ only_a_ptr, 2015-11
// TODO: Study the system, then re-enable or remove entirely.
//#include "OgreBoxEmitterFactory.h"

#ifdef USE_ANGELSCRIPT
#include "FireExtinguisherAffectorFactory.h"
#include "ExtinguishableFireAffectorFactory.h"
#endif // USE_ANGELSCRIPT

#include "Utils.h"

#include <OgreBitwise.h>
#include <OgreCodec.h>
#include <OgreFileSystem.h>
#include <regex>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#include <sstream>
#include <OgreMeshLodGenerator.h>

using namespace Ogre;
using namespace RoR;

void ContentManager::AddResourcePack(std::string const& resource_pack, std::string const& override_rgn)
{
    Ogre::String rg_name = (override_rgn != "")
        ? override_rgn
        : Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME;

    const std::string dir_path = PathCombine(App::sys_resources_dir->getStr(), resource_pack);
    const std::string zip_path = dir_path + ".zip";
    if (FileExists(zip_path))
    {
        Ogre::ResourceGroupManager::getSingleton().addResourceLocation(zip_path, "Zip", rg_name);
    }
    else if (FolderExists(dir_path))
    {
        Ogre::ResourceGroupManager::getSingleton().addResourceLocation(dir_path, "FileSystem", rg_name);
    }
    else
    {
        throw std::runtime_error(fmt::format("[RoR|ContentManager] Loading resource pack '{}' failed, data not found (neither ZIP nor directory).", resource_pack));
    }
}

void ContentManager::InitContentManager()
{
    ResourceGroupManager::getSingleton().addResourceLocation(
        App::sys_config_dir->getStr(), "FileSystem", RGN_CONFIG, /*recursive=*/false, /*readOnly=*/false);
    ResourceGroupManager::getSingleton().addResourceLocation(
        App::sys_savegames_dir->getStr(), "FileSystem", RGN_SAVEGAMES, /*recursive=*/false, /*readOnly=*/false);
    ResourceGroupManager::getSingleton().addResourceLocation(
        App::sys_scripts_dir->getStr(), "FileSystem", RGN_USER_SCRIPTS, /*recursive:*/false, /*readonly:*/false);
    this->AddResourcePack("scripts", RGN_GAME_SCRIPTS);
    ResourceGroupManager::getSingleton().addResourceLocation(
        App::sys_logs_dir->getStr(), "FileSystem", RGN_LOGS, /*recursive:*/false, /*readonly:*/false);

    // Server scripts must be isolated from any others.
    ResourceGroupManager::getSingleton().createResourceGroup(RGN_SERVER_SCRIPTS, /* inGlobalPool: */false);
    ResourceGroupManager::getSingleton().addResourceLocation(
        App::sys_server_scripts_dir->getStr(), "FileSystem", RGN_SERVER_SCRIPTS, /*recursive:*/false, /*readonly:*/false);
    // Recurse one level down, that's all the https://github.com/RigsOfRods/RoRServerScripts package needs.
    // NOTE: We can't use OGRE's 'recursive' mode because it prepends subdir names to the resource name, and we need bare filenames.
    FileInfoListPtr dirs = ResourceGroupManager::getSingleton().findResourceFileInfo(RGN_SERVER_SCRIPTS, "*", /*dirs:*/true);
    for (const auto& dir_fileinfo : *dirs)
    {
        if (!dir_fileinfo.archive)
            continue;
        String fullpath = PathCombine(dir_fileinfo.archive->getName(), dir_fileinfo.filename);
        ResourceGroupManager::getSingleton().addResourceLocation(fullpath, "FileSystem", RGN_SERVER_SCRIPTS, /*recursive:*/false, /*readonly:*/false);
    }

    Ogre::ScriptCompilerManager::getSingleton().setListener(this);

    // set listener if none has already been set
    if (!Ogre::ResourceGroupManager::getSingleton().getLoadingListener())
        Ogre::ResourceGroupManager::getSingleton().setLoadingListener(this);

    // by default, display everything in the depth map
    Ogre::MovableObject::setDefaultVisibilityFlags(DEPTHMAP_ENABLED);


    this->AddResourcePack("mygui");


#ifdef _WIN32
    // TODO: FIX UNDER LINUX!
    // register particle classes
    LOG("RoR|ContentManager: Registering Particle Box Emitter");
    ParticleSystemRendererFactory* mParticleSystemRendererFact = OGRE_NEW ShaderParticleRendererFactory();
    ParticleSystemManager::getSingleton().addRendererFactory(mParticleSystemRendererFact);

    // Removed by Skybon as part of OGRE 1.9 port 
    // Disabling temporarily for 1.8.1 as well.  ~ only_a_ptr, 2015-11
    //ParticleEmitterFactory *mParticleEmitterFact = OGRE_NEW BoxEmitterFactory();
    //ParticleSystemManager::getSingleton().addEmitterFactory(mParticleEmitterFact);

#endif // _WIN32

#ifdef USE_ANGELSCRIPT
    // FireExtinguisherAffector
    ParticleAffectorFactory* pAffFact = OGRE_NEW FireExtinguisherAffectorFactory();
    ParticleSystemManager::getSingleton().addAffectorFactory(pAffFact);

    // ExtinguishableFireAffector
    pAffFact = OGRE_NEW ExtinguishableFireAffectorFactory();
    ParticleSystemManager::getSingleton().addAffectorFactory(pAffFact);
#endif // USE_ANGELSCRIPT

    // sound is a bit special as we mark the base sounds so we don't clear them accidentally later on
#ifdef USE_OPENAL
    LOG("RoR|ContentManager: Creating Sound Manager");
    App::CreateSoundScriptManager();
    App::GetSoundScriptManager()->setLoadingBaseSounds(true);
#endif // USE_OPENAL

    AddResourcePack("sounds");

    // streams path, to be processed later by the cache system
    LOG("RoR|ContentManager: Loading filesystems");

    // set default mipmap level (NB some APIs ignore this)
    if (TextureManager::getSingletonPtr())
        TextureManager::getSingleton().setDefaultNumMipmaps(5);

    TextureFilterOptions tfo = TFO_NONE;
    switch (App::gfx_texture_filter->getEnum<GfxTexFilter>())
    {
    case GfxTexFilter::ANISOTROPIC: tfo = TFO_ANISOTROPIC;        break;
    case GfxTexFilter::TRILINEAR:   tfo = TFO_TRILINEAR;          break;
    case GfxTexFilter::BILINEAR:    tfo = TFO_BILINEAR;           break;
    case GfxTexFilter::NONE:        tfo = TFO_NONE;               break;
    }
    MaterialManager::getSingleton().setDefaultAnisotropy(Math::Clamp(App::gfx_anisotropy->getInt(), 1, 16));
    MaterialManager::getSingleton().setDefaultTextureFiltering(tfo);

    // load all resources now, so the zip files are also initiated
    LOG("RoR|ContentManager: Calling initialiseAllResourceGroups()");
    try
    {
        ResourceGroupManager::getSingleton().initialiseAllResourceGroups();
    }
    catch (Ogre::Exception& e)
    {
        LOG("RoR|ContentManager: catched error while initializing Resource groups: " + e.getFullDescription());
    }
#ifdef USE_OPENAL
    App::GetSoundScriptManager()->setLoadingBaseSounds(false);
#endif // USE_OPENAL

    new Ogre::MeshLodGenerator();
}

void ContentManager::InitModCache(CacheValidity validity)
{
    // Sets up RGN_CONTENT which encompasses all mods, scans it for changes and deletes it again.
    // IMPORTANT NOTE ON 'readOnly' FLAG:
    //   We need mods in subdirs to be writable for the Tuning menu to work.
    //   Apart from `Resources` and resource groups, OGRE also keeps `Archives` in `ArchiveManager`
    //   These aren't unloaded on destroying resource groups, and keep a 'readOnly' flag (defaults to true).
    //   Upon loading/creating new resource groups, OGRE complains (=assert on Debug, exception on Release) if the submitted flag doesn't match.
    //   It's possible to manually unload archives to reset the flag, but for simplicity we just always load subdirs as 'writable', even during modcache update.
    // ------------------------------------------------------------------------------------------

    ResourceGroupManager::getSingleton().addResourceLocation(
        App::sys_cache_dir->getStr(), "FileSystem", RGN_CACHE, /*recursive=*/false, /*readOnly=*/false);
    ResourceGroupManager::getSingleton().addResourceLocation(
        App::sys_thumbnails_dir->getStr(), "FileSystem", RGN_THUMBNAILS, /*recursive=*/false, /*readOnly=*/false);
    ResourceGroupManager::getSingleton().addResourceLocation(
        App::sys_repo_attachments_dir->getStr(), "FileSystem", RGN_REPO_ATTACHMENTS, /*recursive=*/false, /*readOnly=*/false);

    // Add top-level ZIPs/directories to RGN_CONTENT (non-recursive)

    if (!App::app_extra_mod_path->getStr().empty())
    {
        std::string extra_mod_path = App::app_extra_mod_path->getStr();
        ResourceGroupManager::getSingleton().addResourceLocation(extra_mod_path           , "FileSystem", RGN_CONTENT);
    }
    for (const std::string& dirname : App::GetCacheSystem()->GetContentDirs())
    {
        ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(App::sys_user_dir->getStr(), dirname), "FileSystem", RGN_CONTENT);
    }
    ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(App::sys_process_dir->getStr(), "content") , "FileSystem", RGN_CONTENT);
    std::string objects = PathCombine("resources", "beamobjects.zip");
    ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(App::sys_process_dir->getStr(), objects)   , "Zip"       , RGN_CONTENT);
    std::string dashboards = PathCombine("resources", "dashboards.zip");
    ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(App::sys_process_dir->getStr(), dashboards), "Zip", RGN_CONTENT);
    std::string gadgets = PathCombine("resources", "gadgets.zip");
    ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(App::sys_process_dir->getStr(), gadgets), "Zip", RGN_CONTENT);
    
    // Create RGN_TEMP in recursive mode to find all subdirectories.

    ResourceGroupManager::getSingleton().createResourceGroup(RGN_TEMP, false);
    if (!App::app_extra_mod_path->getStr().empty())
    {
        std::string extra_mod_path = App::app_extra_mod_path->getStr();
        ResourceGroupManager::getSingleton().addResourceLocation(extra_mod_path           , "FileSystem", RGN_TEMP, true);
    }
    for (const std::string& dirname : App::GetCacheSystem()->GetContentDirs())
    {
        ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(App::sys_user_dir->getStr(), dirname), "FileSystem", RGN_TEMP, true);
    }
    ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(App::sys_process_dir->getStr(), "content") , "FileSystem", RGN_TEMP, true);

    // Traverse RGN_TEMP and add all subdirectories to RGN_CONTENT.
    // NOTE we can't use OGRE's 'recursive' mode because it prepends subdir names to the resource name, and we need bare filenames.

    FileInfoListPtr dirs = ResourceGroupManager::getSingleton().findResourceFileInfo(RGN_TEMP, "*", /*dirs:*/true);
    for (const auto& dir_fileinfo : *dirs)
    {
        if (!dir_fileinfo.archive)
            continue;
        String fullpath = PathCombine(dir_fileinfo.archive->getName(), dir_fileinfo.filename);
        ResourceGroupManager::getSingleton().addResourceLocation(fullpath, "FileSystem", RGN_CONTENT, /*recursive:*/false, /*readonly:*/false);
    }
    ResourceGroupManager::getSingleton().destroyResourceGroup(RGN_TEMP);

    // Traverse RGN_CONTENT and detect updates

    if (validity == CacheValidity::UNKNOWN)
    {
        validity = App::GetCacheSystem()->EvaluateCacheValidity(); // Must be called while RGN_CONTENT is alive.
    }
    App::GetCacheSystem()->LoadModCache(validity);

    ResourceGroupManager::getSingleton().destroyResourceGroup(RGN_CONTENT);
    
}

Ogre::DataStreamPtr ContentManager::resourceLoading(const Ogre::String& name, const Ogre::String& group, Ogre::Resource* resource)
{
    return Ogre::DataStreamPtr();
}

/// D3D11 drops DXT uploads where the size isn't a multiple of 4, those mipmaps stay black (Community Map's asphalt, 1356x1360).
static bool HasOnlyWholeDxtBlocks(Ogre::uint32 width, Ogre::uint32 height, Ogre::uint32 num_mips)
{
    // OGRE's D3D11 textures leave out the last two mipmaps (2x2 and 1x1)
    int last = std::min<int>(num_mips - 1, Ogre::TextureManager::getSingleton().getDefaultNumMipmaps());
    last = std::min<int>(last, Ogre::Bitwise::mostSignificantBitSet(std::max(width, height)) - 2);
    for (int i = 0; i <= std::max(last, 0); i++)
    {
        if (std::max(width >> i, 1u) % 4 != 0 || std::max(height >> i, 1u) % 4 != 0)
            return false;
    }
    return true;
}

void ContentManager::resourceStreamOpened(const Ogre::String& name, const Ogre::String& group, Ogre::Resource* resource, Ogre::DataStreamPtr& dataStream)
{

    // DXT compressed DDS without mimaps (which old mods did... like Greece). AFG encountered this a long time ago.
    // OGRE 14 only generates mipmaps for compressed textures where the render subsystem can (RSC_AUTOMIPMAP_COMPRESSED),
    // otherwise the textures get none which results in full resolution at every distance, a grainy/shimmering mess.
    // Older OGRE got away with it through D3DX. This costs a lot of memory btw. 
    if (!dataStream || !Ogre::StringUtil::endsWith(name, ".dds"))
        return;
    Ogre::Codec* dds_codec = Ogre::Codec::getCodec("dds");
    if (!dds_codec)
        return;

    // Only texture loads. PropertyMaps.cpp sets the flag itself for density maps and we can't reset it here.
    if (!resource || resource->getCreator() != Ogre::TextureManager::getSingletonPtr())
        return;

    // Also DXT where the size isn't a multiple of 4. D3D11 refuses those, D3D9 was fine with them (Community Map's chainlink fence).
    Ogre::RenderSystem* rs = Ogre::Root::getSingleton().getRenderSystem();
    const bool check_mips = rs && !rs->getCapabilities()->hasCapability(Ogre::RSC_AUTOMIPMAP_COMPRESSED);
    const bool check_size = rs && rs->getName() == "Direct3D11 Rendering Subsystem";

    bool decode = false;
    if (check_mips || check_size)
    {
        // DDS header offsets. 8 flags, 12 height, 16 width, 28 mip count, 80 pixel format flags, 84 FourCC
        Ogre::uint8 header[88];
        const size_t pos = dataStream->tell();
        const size_t got = dataStream->read(header, sizeof(header));
        dataStream->seek(pos);

        auto u32 = [&header](size_t off) { Ogre::uint32 v; std::memcpy(&v, header + off, 4); return v; };
        const Ogre::uint32 DDSD_MIPMAPCOUNT = 0x20000, DDPF_FOURCC = 0x4;
        const bool is_dxt = got == sizeof(header) && std::memcmp(header, "DDS ", 4) == 0
            && (u32(80) & DDPF_FOURCC) && std::memcmp(header + 84, "DXT", 3) == 0;
        if (is_dxt && check_mips && (!(u32(8) & DDSD_MIPMAPCOUNT) || u32(28) <= 1))
        {
            decode = true;
            LOG(fmt::format("[RoR|ContentManager] Texture '{}' (group '{}') is DXT-compressed without mipmaps,"
                " decompressing it so it gets mipmaps (mod authors: save it with mipmaps)", name, group));
        }
        else if (is_dxt && check_size && !HasOnlyWholeDxtBlocks(u32(16), u32(12), u32(28)))
        {
            decode = true;
            LOG(fmt::format("[RoR|ContentManager] Texture '{}' (group '{}') is DXT-compressed with a size of {}x{}, it or its"
                " mipmaps aren't a multiple of 4 as D3D11 requires - decompressing it (mod authors: resize it)", name, group, u32(16), u32(12)));
        }
    }
    dds_codec->setParameter("decode_enforce", decode ? "true" : "false");
}

bool ContentManager::resourceCollision(Ogre::Resource* resource, Ogre::ResourceManager* resourceManager)
{
    // RoR loads each resource bundle (see CacheSystem.h for info)
    // into dedicated resource group outside the global pool [see CacheSystem::LoadResource()]
    // This means resource collision is pretty much content creator's fault, with 2 exceptions:
    // * asset packs (introduced 2024) are mixed into the requesting mod's resource group.
    // * bundled resources (e.g. beamobjects.zip) are also mixed into the mod's resource group.
    RoR::LogFormat("[RoR|ContentManager] Skipping resource with duplicate name: '%s' (origin: '%s')",
        resource->getName().c_str(), resource->getOrigin().c_str());
    return false; // Instruct OGRE to drop the new resource and keep the original.
}

/// ET materials put their splat scale on Cg programs and OGRE drops those params, so grab them here for the ET rescue.
/// Inheritance is already resolved here so derived materials (Gravel : ETTerrainMaterial) have the base passes.
static void CollectETSplatScales(const AbstractNodeList& nodes, const std::string& material)
{
    for (const AbstractNodePtr& node : nodes)
    {
        if (node->type != ANT_OBJECT)
            continue;
        auto* obj = static_cast<ObjectAbstractNode*>(node.get());
        const std::string mat = (obj->cls == "material") ? obj->name : material;

        if (!mat.empty() && obj->cls == "fragment_program_ref" && obj->name.find("PSSplat") != std::string::npos)
        {
            Ogre::Vector2 scale(-1.f, -1.f);
            for (const AbstractNodePtr& child : obj->children)
            {
                if (child->type != ANT_PROPERTY)
                    continue;
                auto* prop = static_cast<PropertyAbstractNode*>(child.get());
                if (prop->name != "param_named" || prop->values.size() < 3)
                    continue;
                // param_named <name> <type> <value>
                auto it = prop->values.begin();
                const std::string name = (*it)->getValue();
                const float value = StringConverter::parseReal((*std::next(it, 2))->getValue(), -1.f);
                if (name == "splatScaleX") scale.x = value;
                if (name == "splatScaleZ") scale.y = value;
            }
            if (scale.x > 0.f && scale.y > 0.f)
                RTSSManager::SetETSplatScale(mat, scale);
        }
        CollectETSplatScales(obj->children, mat);
    }
}

bool ContentManager::postConversion(ScriptCompiler *compiler, const AbstractNodeListPtr& nodes)
{
    if (nodes)
    {
        CollectETSplatScales(*nodes, "");
        CgSamplerLayout::CollectPrograms(*nodes, compiler->getResourceGroup()); // OGRE drops their entry points
    }

    // old mods break with OGRE 14 reading them as the short form (see OgreScriptCompat.h)
    std::vector<std::string> messages;
    ApplyOgre111AnimTextureCompat(nodes, messages);
    for (const std::string& msg : messages)
        LOG(fmt::format("[RoR|ContentManager] Script fix (OGRE 1.11 compat): {}", msg));
    return true; // false would skip translating the script
}

bool ContentManager::handleEvent(ScriptCompiler *compiler, ScriptCompilerEvent *evt, void *retval)
{
    if (evt->mType == ProcessResourceNameScriptCompilerEvent::eventType)
    {
        RemoveFramePrefix(static_cast<ProcessResourceNameScriptCompilerEvent*>(evt)->mName); // See OgreScriptCompat.h
    }
    else if (evt->mType == CreateMaterialScriptCompilerEvent::eventType)
    {
        // Workaround for OGRE script compiler not properly checking that material name is not empty.
        // See https://github.com/RigsOfRods/rigs-of-rods/issues/2349
        auto* matEvent = static_cast<CreateMaterialScriptCompilerEvent*>(evt);
        if (matEvent->mName.empty())
        {
            RoR::LogFormat("[RoR] Got malformed material (empty name) from file: '%s' - forcing OGRE to fail loading.",
                matEvent->mFile.c_str());
            // Report "handled" but create nothing -> OGRE will interrupt the loading
            //   with message "failed to find or create material" [in MaterialTranslator::translate()]
            return true;
        }
    }
    else if (evt->mType == CreateParticleSystemScriptCompilerEvent::eventType)
    {
        // Workaround for OGRE ignoring resource groups when registering particle templates
        // See https://github.com/RigsOfRods/rigs-of-rods/pull/2398
        auto* particleEvent = static_cast<CreateParticleSystemScriptCompilerEvent*>(evt);
        if (Ogre::ParticleSystemManager::getSingleton().getTemplate(particleEvent->mName) != nullptr)
        {
            // Duplicate name -> OGRE would throw exception and fail initializing whole resource group
            RoR::LogFormat("[RoR] Duplicate particle system name '%s' in file: '%s' - forcing OGRE to fail loading.",
                particleEvent->mName.c_str(), particleEvent->mFile.c_str());
            *static_cast<Ogre::ParticleSystem**>(retval) = nullptr; // Still points to the previous particle system, OGRE would overwrite it
            return true; // Instruct OGRE to skip the particle system
        }
    }
#if OGRE_VERSION < 0x010C08 // OGRE 1.12.8+ does this itself, see `D3D9HLSLProgram::getTarget()`
    else if (evt->mType == CreateHighLevelGpuProgramScriptCompilerEvent::eventType)
    {
        // Backport of the fallback HLSL target, so scripts written for newer OGRE may omit `target`.
        // OGRE 1.11 leaves it empty, which fails `isSupported()` already when the material is compiled.
        // Unlike OGRE, prefer shader model 3: 'OgreUnifiedShader.h' fragment shaders declare a `VPOS` input
        // and commonly `FOG`, neither of which ps_2_0 accepts. D3D11 maps these to its own profiles.
        auto* progEvent = static_cast<CreateHighLevelGpuProgramScriptCompilerEvent*>(evt);
        if (progEvent->mLanguage != "hlsl")
            return false;

        HighLevelGpuProgramPtr prog = HighLevelGpuProgramManager::getSingleton().createProgram(
            progEvent->mName, progEvent->mResourceGroup, progEvent->mLanguage, progEvent->mProgramType);
        if (prog) // Null if duplicate, see `resourceCollision()`
        {
            prog->setSourceFile(progEvent->mSource); // Normally done by OGRE, but not when we handle the event.
            const String prefix = (progEvent->mProgramType == GPT_VERTEX_PROGRAM) ? "vs_" : "ps_";
            const bool sm3 = GpuProgramManager::getSingleton().isSyntaxSupported(prefix + "3_0");
            prog->setParameter("target", prefix + (sm3 ? "3_0" : "2_0"));
        }
        *static_cast<HighLevelGpuProgram**>(retval) = prog.get(); // Script properties, i.e. an explicit `target`, are applied afterwards.
        return true;
    }
#endif

    return false; // Report "not handled"
}

void ContentManager::InitBaseManagedMaterials(std::string const & rg_name)
{
    //   These are base materials referenced by user content
    //   They must be initialized before any content is loaded,
    //   otherwise material links are unresolved and loading ends with an exception
    // ============================================================================

    Ogre::String managed_materials_dir = PathCombine(App::sys_resources_dir->getStr(), "managed_materials");

    //Dirty, needs to be improved
    if (App::gfx_shadow_type->getEnum<GfxShadowType>() == GfxShadowType::PSSM)
    {
        ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(managed_materials_dir, "shadows/pssm/on"), "FileSystem", rg_name);
    }
    else
    {
        ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(managed_materials_dir,"shadows/pssm/off"), "FileSystem", rg_name);
    }

    ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(managed_materials_dir, "texture"), "FileSystem", rg_name);

    // Last
    ResourceGroupManager::getSingleton().addResourceLocation(managed_materials_dir, "FileSystem", rg_name);
}

void ContentManager::InitActorManagedMaterials(std::string const & rg_name)
{
    // Base materials for the 'managedmaterials' section of truck fileformat.
    // Must be loaded before the actor is spawned.
    // ======================================================================

    Ogre::String managed_materials_dir = PathCombine(App::sys_resources_dir->getStr(), "managed_materials");

    ResourceGroupManager::getSingleton().addResourceLocation(PathCombine(managed_materials_dir, "vehicles"), "FileSystem", rg_name);
}

std::string ContentManager::ListAllUserContent()
{
    std::stringstream buf;

    auto dir_list = Ogre::ResourceGroupManager::getSingleton().listResourceFileInfo(RGN_CONTENT, true);
    for (auto dir: *dir_list)
    {
        buf << dir.filename << std::endl;
    }

    // Any filename + listed extensions, ignore case
    std::regex file_whitelist("^.\\.(airplane|boat|car|fixed|load|machine|skin|terrn2|train|truck)$", std::regex::icase);

    auto file_list = Ogre::ResourceGroupManager::getSingleton().listResourceFileInfo(RGN_CONTENT, false);
    for (auto file: *file_list)
    {
        if ((file.archive != nullptr) || std::regex_match(file.filename, file_whitelist))
        {
            buf << file.filename << std::endl;
        }
    }

    return buf.str();
}

bool ContentManager::LoadAndParseJson(std::string const& filename, std::string const& rg_name, rapidjson::Document& j_doc)
{
    try
    {
        Ogre::DataStreamPtr stream = Ogre::ResourceGroupManager::getSingleton().openResource(filename, rg_name);
        Ogre::String json_str = stream->getAsString();
        rapidjson::MemoryStream j_stream(json_str.data(), json_str.length());
        j_doc.ParseStream<rapidjson::kParseNanAndInfFlag>(j_stream);
    }
    catch (Ogre::FileNotFoundException)
    {
        return false; // Error already logged by OGRE
    }
    catch (std::exception& e)
    {
        RoR::LogFormat("[RoR] Failed to open or read json file '%s' (resource group '%s'), message: '%s'",
                       filename.c_str(), rg_name.c_str(), e.what());
        return false;
    }

    if (j_doc.HasParseError())
    {
        RoR::LogFormat("[RoR] Error parsing JSON file '%s' (resource group '%s')",
                       filename.c_str(), rg_name.c_str());
        return false;
    }

    return true;
}

bool ContentManager::SerializeAndWriteJson(std::string const& filename, std::string const& rg_name, rapidjson::Document& j_doc)
{
    // Serialize JSON to string
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer, rapidjson::UTF8<>, rapidjson::UTF8<>,
                      rapidjson::CrtAllocator, rapidjson::kWriteNanAndInfFlag>
                      writer(buffer);
    j_doc.Accept(writer);

    // Write JSON to file
    try
    {
        Ogre::DataStreamPtr stream
            = Ogre::ResourceGroupManager::getSingleton().createResource(
                filename, rg_name, /*overwrite=*/true);
        size_t written = stream->write(buffer.GetString(), buffer.GetSize());
        if (written < buffer.GetSize())
        {
            RoR::LogFormat("[RoR] Error writing JSON file '%s' (resource group '%s'), ",
                           "only written %u out of %u bytes!",
                           filename.c_str(), rg_name.c_str(), written, buffer.GetSize());
            return false;
        }
        return true;
    }
    catch (std::exception& e)
    {
        RoR::LogFormat("[RoR] Error writing JSON file '%s' (resource group '%s'), message: '%s'",
                       filename.c_str(), rg_name.c_str(), e.what());
        return false;
    }
}

bool ContentManager::DeleteDiskFile(std::string const& filename, std::string const& rg_name)
{
    try
    {
        Ogre::ResourceGroupManager::getSingleton().deleteResource(filename, rg_name);
        return true;
    }
    catch (std::exception& e)
    {
        RoR::LogFormat("[RoR|ModCache] Error deleting file '%s' (resource group '%s'), message: '%s'",
                        filename.c_str(), rg_name.c_str(), e.what());
        return false;
    }
}

