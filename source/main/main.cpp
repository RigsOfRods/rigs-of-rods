/*
    This source file is part of Rigs of Rods
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer
    Copyright 2013-2020 Petr Ohlidal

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

#include "Actor.h"
#include "Application.h"
#include "AppContext.h"
#include "CacheSystem.h"
#include "Caelum.h"
#include "CameraManager.h"
#include "ChatSystem.h"
#include "Collisions.h"
#include "Console.h"
#include "ContentManager.h"
#include "DashBoardManager.h"
#include "DiscordRpc.h"
#include "ErrorUtils.h"
#include "GameContext.h"
#include "GfxScene.h"
#include "GUI_DirectionArrow.h"
#include "GUI_FrictionSettings.h"
#include "GUI_GameControls.h"
#include "GUI_LoadingWindow.h"
#include "GUI_MainSelector.h"
#include "GUI_MessageBox.h"
#include "GUI_MultiplayerSelector.h"
#include "GUI_MultiplayerClientList.h"
#include "GUI_RepositorySelector.h"
#include "GUI_VehicleInfoTPanel.h"
#include "GUIManager.h"
#include "GUIUtils.h"
#include "InputEngine.h"
#include "Language.h"
#include "MumbleIntegration.h"
#include "OutGauge.h"
#include "OverlayWrapper.h"
#include "PlatformUtils.h"
#include "RoRVersion.h"
#include "RTSSManager.h"
#include "ScriptEngine.h"
#include "ServerScriptEngine.h"
#include "Skidmark.h"
#include "SoundScriptManager.h"
#include "Terrain.h"
#include "Utils.h"
#include <Ogre.h>
#include <Overlay/OgreOverlaySystem.h>
#include <RTShaderSystem/OgreRTShaderSystem.h>
#include <ctime>
#include <iomanip>
#include <string>
#include <fstream>

#ifdef USE_CURL
#   include <curl/curl.h>
#endif //USE_CURL

#ifdef __cplusplus
extern "C" {
#endif

int main(int argc, char *argv[])
{
    using namespace RoR;

#ifdef USE_CURL
    curl_global_init(CURL_GLOBAL_ALL); // MUST init before any threads are started
#endif

#ifndef _DEBUG
    try
    {
#endif

        // Create cvars, set default values
        App::GetConsole()->cVarSetupBuiltins();

        // Record main thread ID for checks
        App::GetAppContext()->SetUpThreads();

        // Update cvars 'sys_process_dir', 'sys_user_dir'
        if (!App::GetAppContext()->SetUpProgramPaths())
        {
            return -1; // Error already displayed
        }

        // Create OGRE default logger early
        App::GetAppContext()->SetUpLogging();

        // User directories
        App::sys_config_dir    ->setStr(PathCombine(App::sys_user_dir->getStr(), "config"));
        App::sys_cache_dir     ->setStr(PathCombine(App::sys_user_dir->getStr(), "cache"));
        App::sys_thumbnails_dir->setStr(PathCombine(App::sys_user_dir->getStr(), "thumbnails"));
        App::sys_savegames_dir ->setStr(PathCombine(App::sys_user_dir->getStr(), "savegames"));
        App::sys_screenshot_dir->setStr(PathCombine(App::sys_user_dir->getStr(), "screenshots"));
        App::sys_scripts_dir   ->setStr(PathCombine(App::sys_user_dir->getStr(), "scripts"));
        App::sys_server_scripts_dir->setStr(PathCombine(App::sys_user_dir->getStr(), "server_scripts"));
        App::sys_projects_dir  ->setStr(PathCombine(App::sys_user_dir->getStr(), "projects"));
        App::sys_repo_attachments_dir->setStr(PathCombine(App::sys_user_dir->getStr(), "repo_attachments"));

        // Load RoR.cfg - updates cvars
        App::GetConsole()->loadConfig();

        // Process command line params - updates 'cli_*' cvars
        App::GetConsole()->processCommandLine(argc, argv);

        if (App::app_state->getEnum<AppState>() == AppState::PRINT_HELP_EXIT)
        {
            App::GetConsole()->showCommandLineUsage();
            return 0;
        }
        if (App::app_state->getEnum<AppState>() == AppState::PRINT_VERSION_EXIT)
        {
            App::GetConsole()->showCommandLineVersion();
            return 0;
        }

        // Find resources dir, update cvar 'sys_resources_dir'
        if (!App::GetAppContext()->SetUpResourcesDir())
        {
            return -1; // Error already displayed
        }

        // Make sure config directory exists - to save 'ogre.cfg'
        CreateFolder(App::sys_config_dir->getStr());

        // Load and start OGRE renderer, uses config directory
        if (!App::GetAppContext()->SetUpRendering())
        {
            return -1; // Error already displayed
        }

        Ogre::TextureManager::getSingleton().setDefaultNumMipmaps(5);

        // Deploy base config files from 'skeleton.zip'
        if (!App::GetAppContext()->SetUpConfigSkeleton())
        {
            return -1; // Error already displayed
        }

        Ogre::OverlaySystem* overlay_system = new Ogre::OverlaySystem(); //Overlay init

        Ogre::ConfigOptionMap ropts = App::GetAppContext()->GetOgreRoot()->getRenderSystem()->getConfigOptions();
        int resolution = Ogre::StringConverter::parseInt(Ogre::StringUtil::split(ropts["Video Mode"].currentValue, " x ")[0], 1024);
        int fsaa = 2 * (Ogre::StringConverter::parseInt(ropts["FSAA"].currentValue, 0) / 4);
        int res = std::pow(2, std::floor(std::log2(resolution)));

        Ogre::TextureManager::getSingleton().createManual ("EnvironmentTexture",
            Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME, Ogre::TEX_TYPE_CUBE_MAP, res / 4, res / 4, 0,
            Ogre::PF_R8G8B8, Ogre::TU_RENDERTARGET, 0, false, /*fsaa=*/0); // D3D11 can't multisample cube maps (E_INVALIDARG)
        Ogre::TextureManager::getSingleton ().createManual ("Refraction",
            Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME, Ogre::TEX_TYPE_2D, res / 2, res / 2, 0,
            Ogre::PF_R8G8B8, Ogre::TU_RENDERTARGET, 0, false, fsaa);
        Ogre::TextureManager::getSingleton ().createManual ("Reflection",
            Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME, Ogre::TEX_TYPE_2D, res / 2, res / 2, 0,
            Ogre::PF_R8G8B8, Ogre::TU_RENDERTARGET, 0, false, fsaa);

        if (!App::diag_warning_texture->getBool())
        {
            // We overwrite the default warning texture (yellow stripes) with something unobtrusive
            // Must be the same size, D3D11 can't scale while copying
            Ogre::HardwarePixelBufferSharedPtr buffer = Ogre::TextureManager::getSingleton()._getWarningTexture()->getBuffer();
            Ogre::Image black(Ogre::PF_BYTE_RGB, buffer->getWidth(), buffer->getHeight());
            black.setTo(Ogre::ColourValue::Black);
            buffer->blitFromMemory(black.getPixelBox());
        }

        // Use 'General' group (aka RGN_DEFAULT)
        App::GetContentManager()->AddResourcePack("fonts");
        App::GetContentManager()->AddResourcePack("OgreCore");
        App::GetContentManager()->AddResourcePack("shaderinc"); // OgreUnifiedShader.h & co, see CacheSystem::LoadResource()
        App::GetContentManager()->AddResourcePack("caelum");
        App::GetContentManager()->AddResourcePack("paged");
        App::GetContentManager()->AddResourcePack("overlays");
        App::GetContentManager()->AddResourcePack("rtshader");
        App::GetContentManager()->AddResourcePack("character");
        
        Ogre::ResourceGroupManager::getSingleton().createResourceGroup(RGN_UI_ICONS, /*inGlobalPool:*/ false); // 'inGlobalPool=false' is default for OGRE_RESOURCEMANAGER_STRICT>0
        App::GetContentManager()->AddResourcePack("icons", RGN_UI_ICONS);
        App::GetContentManager()->AddResourcePack("famicons", RGN_UI_ICONS);
        App::GetContentManager()->AddResourcePack("flags", RGN_UI_ICONS);
        Ogre::ResourceGroupManager::getSingleton().createResourceGroup(RGN_COUNTRIES, /*inGlobalPool:*/ false); // 'inGlobalPool=false' is default for OGRE_RESOURCEMANAGER_STRICT>0
        App::GetContentManager()->AddResourcePack("flags", RGN_COUNTRIES); // Only for MP country selector to list countries from, files are always loaded from RGN_UI_ICONS defined below.
        Ogre::ResourceGroupManager::getSingleton().createResourceGroup(RGN_WALLPAPERS, /*inGlobalPool:*/ false); // 'inGlobalPool=false' is default for OGRE_RESOURCEMANAGER_STRICT>0
        App::GetContentManager()->AddResourcePack("wallpapers", RGN_WALLPAPERS); // For random menu wallpaper selection.
        
#ifndef NOLANG
        App::GetLanguageEngine()->setup();
#endif // NOLANG
        App::GetConsole()->regBuiltinCommands(); // Call after localization had been set up

        App::GetContentManager()->InitContentManager();

        // Set up rendering
        App::CreateGfxScene(); // Creates OGRE SceneManager, needs content manager
        App::GetGfxScene()->GetSceneManager()->addRenderQueueListener(overlay_system);
        App::CreateCameraManager(); // Creates OGRE Camera
        App::GetGfxScene()->GetEnvMap().SetupEnvMap(); // Needs camera

        //Note: for DirectX this needs to happen early
        if (!Ogre::RTShader::ShaderGenerator::initialize())
        {
            ErrorUtils::ShowError(_L("Startup error"), _L("Failed to setup RTShader system"));
            return -1;
        }

        auto mShaderGenerator = Ogre::RTShader::ShaderGenerator::getSingletonPtr();
        mShaderGenerator->setShaderCachePath(App::sys_cache_dir->getStr());
        mShaderGenerator->addSceneManager(App::GetGfxScene()->GetSceneManager());

        App::GetAppContext()->GetViewport()->setMaterialScheme(Ogre::RTShader::ShaderGenerator::DEFAULT_SCHEME_NAME);
        RTSSManager::InstallTechniqueResolver();
        RTSSManager::LimitLightCount(); // Shaders handle at most OGRE_MAX_SIMULTANEOUS_LIGHTS
        RTSSManager::PackShaderVaryings(); // D3D9 only
        RTSSManager::InstallMaterialRules(); // Cg rescue
        RTSSManager::InstallSubRenderStates(); // RTSS subrender states

        App::CreateGuiManager(); // Needs scene manager

        App::GetDiscordRpc()->Init();

        App::GetAppContext()->SetUpInput();

#ifdef USE_ANGELSCRIPT
        CreateFolder(App::sys_scripts_dir->getStr());
        App::CreateScriptEngine();
        CreateFolder(App::sys_server_scripts_dir->getStr());
        App::CreateServerScript();
        CreateFolder(App::sys_projects_dir->getStr());
#endif

        App::GetGuiManager()->SetUpMenuWallpaper();

        // Add "this is obsolete" marker file to old config location
        App::GetAppContext()->SetUpObsoleteConfMarker();

        App::CreateThreadPool();

        // Load inertia config file
        App::GetGameContext()->GetActorManager()->GetInertiaConfig().LoadDefaultInertiaModels();

        // Load mod cache
        if (App::app_force_cache_purge->getBool())
        {
            App::GetGameContext()->PushMessage(Message(MSG_APP_MODCACHE_PURGE_REQUESTED));
        }
        else if (App::cli_force_cache_update->getBool() || App::app_force_cache_update->getBool())
        {
            App::GetGameContext()->PushMessage(Message(MSG_APP_MODCACHE_UPDATE_REQUESTED));
        }
        else
        {
            App::GetGameContext()->PushMessage(Message(MSG_APP_MODCACHE_LOAD_REQUESTED));
        }

        // Load startup scripts (console, then RoR.cfg)
        if (App::cli_custom_scripts->getStr() != "")
        {
            Ogre::StringVector script_names = Ogre::StringUtil::split(App::cli_custom_scripts->getStr(), ",");
            for (Ogre::String const& scriptname: script_names)
            {
                LOG(fmt::format("Loading startup script '{}' (from command line)", scriptname));
                // We cannot call `loadScript()` directly because modcache isn't up yet - gadgets cannot be resolved
                LoadScriptRequest* req = new LoadScriptRequest();
                req->lsr_category = ScriptCategory::CUSTOM;
                req->lsr_filename = scriptname;
                App::GetGameContext()->PushMessage(Message(MSG_APP_LOAD_SCRIPT_REQUESTED, req));
                // errors are logged by OGRE & AngelScript
            }
        }
        if (App::app_custom_scripts->getStr() != "")
        {
            Ogre::StringVector script_names = Ogre::StringUtil::split(App::app_custom_scripts->getStr(), ",");
            for (Ogre::String const& scriptname: script_names)
            {
                LOG(fmt::format("Loading startup script '{}' (from config file)", scriptname));
                // We cannot call `loadScript()` directly because modcache isn't up yet - gadgets cannot be resolved
                LoadScriptRequest* req = new LoadScriptRequest();
                req->lsr_category = ScriptCategory::CUSTOM;
                req->lsr_filename = scriptname;
                App::GetGameContext()->PushMessage(Message(MSG_APP_LOAD_SCRIPT_REQUESTED, req));
                // errors are logged by OGRE & AngelScript
            }
        }

        // Handle game state presets
        if (App::cli_server_host->getStr() != "" && App::cli_server_port->getInt() != 0) // Multiplayer, commandline
        {
            App::mp_server_host->setStr(App::cli_server_host->getStr());
            App::mp_server_port->setVal(App::cli_server_port->getInt());
            App::GetGameContext()->PushMessage(Message(MSG_NET_CONNECT_REQUESTED));
        }
        else if (App::mp_join_on_startup->getBool()) // Multiplayer, conf file
        {
            App::GetGameContext()->PushMessage(Message(MSG_NET_CONNECT_REQUESTED));
        }
        else // Single player
        {
            if (App::cli_preset_terrain->getStr() != "") // Terrain, commandline
            {
                App::GetGameContext()->PushMessage(Message(MSG_SIM_LOAD_TERRN_REQUESTED, App::cli_preset_terrain->getStr()));
            }
            else if (App::diag_preset_terrain->getStr() != "") // Terrain, conf file
            {
                App::GetGameContext()->PushMessage(Message(MSG_SIM_LOAD_TERRN_REQUESTED, App::diag_preset_terrain->getStr()));
            }
            else // Main menu
            {
                if (App::cli_resume_autosave->getBool())
                {
                    if (FileExists(PathCombine(App::sys_savegames_dir->getStr(), "autosave.sav")))
                    {
                        App::GetGameContext()->PushMessage(RoR::Message(MSG_SIM_LOAD_SAVEGAME_REQUESTED, "autosave.sav"));
                    }
                }
                else if (App::app_skip_main_menu->getBool())
                {
                    // MainMenu disabled (singleplayer mode) -> go directly to map selector (traditional behavior)
                    RoR::Message m(MSG_GUI_OPEN_SELECTOR_REQUESTED);
                    m.payload = reinterpret_cast<void*>(new LoaderType(LT_Terrain));
                    App::GetGameContext()->PushMessage(m);
                }
                else
                {
                    App::GetGameContext()->PushMessage(Message(MSG_GUI_OPEN_MENU_REQUESTED));
                }
            }
        }

        App::app_state->setVal((int)AppState::MAIN_MENU);
        App::GetGuiManager()->MenuWallpaper->show();

#ifdef USE_OPENAL
        if (App::audio_menu_music->getBool())
        {
            App::GetSoundScriptManager()->createInstance("tracks/main_menu_tune", -1);
            SOUND_START(-1, SS_TRIG_MAIN_MENU);
        }
#endif // USE_OPENAL

        // Hack to properly init DearIMGUI integration - force rendering image
        //  Will be properly fixed under OGRE 2x
        App::GetGuiManager()->LoadingWindow.SetProgress(100, "Hack", /*renderFrame=*/true);
        App::GetGuiManager()->LoadingWindow.SetVisible(false);

        // --------------------------------------------------------------
        // Main rendering and event handling loop
        // --------------------------------------------------------------

        auto start_time = std::chrono::high_resolution_clock::now();

        while (App::app_state->getEnum<AppState>() != AppState::SHUTDOWN)
        {
            App::GetAppContext()->PrepareProfiler();
            OgreBites::WindowEventUtilities::messagePump();
            // TODO: WILL GO AWAY WITH SDL
#if OGRE_PLATFORM == OGRE_PLATFORM_APPLE
            if (MacOS_PumpEvents())
            {
                App::GetGameContext()->PushMessage(Message(MSG_APP_SHUTDOWN_REQUESTED));
            }
#endif

            // Halt physics (wait for async tasks to finish)
            if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
            {
                App::GetGameContext()->GetActorManager()->SyncWithSimThread();
            }

            // Game events
            OgreProfileBegin("RoR message queue");
            while (App::GetGameContext()->HasMessages())
            {
                Message m = App::GetGameContext()->PopMessage();
                bool failed_m = false;
                switch (m.type)
                {

                // -- Application events --

                case MSG_APP_SHUTDOWN_REQUESTED:
                {
                    try
                    {
                        if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
                        {
                            App::GetGameContext()->SaveScene("autosave.sav");
                        }
                        App::GetConsole()->saveConfig(); // RoR.cfg
                        App::GetDiscordRpc()->Shutdown();
    #ifdef USE_SOCKETW
                        if (App::mp_state->getEnum<MpState>() == MpState::CONNECTED)
                        {
                            App::GetNetwork()->Disconnect();
                        }
    #endif // USE_SOCKETW
                        App::app_state->setVal((int)AppState::SHUTDOWN);
                        App::GetScriptEngine()->setEventsEnabled(false); // Hack to enable fast shutdown without cleanup.
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_APP_SCREENSHOT_REQUESTED:
                {
                    try
                    {
                        App::GetGuiManager()->SetMouseCursorVisibility(GUIManager::MouseCursorVisibility::HIDDEN);
                        App::GetAppContext()->CaptureScreenshot();
                        App::GetGuiManager()->SetMouseCursorVisibility(GUIManager::MouseCursorVisibility::VISIBLE);
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_APP_DISPLAY_FULLSCREEN_REQUESTED:
                {
                    try
                    {
                        App::GetAppContext()->ActivateFullscreen(true);
                        App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_NOTICE,
                                                      _L("Display mode changed to fullscreen"));
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_APP_DISPLAY_WINDOWED_REQUESTED:
                {
                    try
                    {
                        App::GetAppContext()->ActivateFullscreen(false);
                        App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_NOTICE,
                                                      _L("Display mode changed to windowed"));
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_APP_MODCACHE_LOAD_REQUESTED:
                {
                    try
                    {
                        if (!App::GetCacheSystem()->IsModCacheLoaded()) // If not already loaded...
                        {
                            App::GetGuiManager()->SetMouseCursorVisibility(GUIManager::MouseCursorVisibility::HIDDEN);
                            App::GetContentManager()->InitModCache(CacheValidity::UNKNOWN);
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_APP_MODCACHE_UPDATE_REQUESTED:
                {
                    try
                    {
                        if (App::app_state->getEnum<AppState>() == AppState::MAIN_MENU) // No actors must be spawned; they keep pointers to CacheEntries
                        {
                            RoR::Log("[RoR|ModCache] Cache update requested");
                            App::GetGuiManager()->SetMouseCursorVisibility(GUIManager::MouseCursorVisibility::HIDDEN);
                            App::GetContentManager()->InitModCache(CacheValidity::NEEDS_UPDATE);
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_APP_MODCACHE_PURGE_REQUESTED:
                {
                    try
                    {
                        if (App::app_state->getEnum<AppState>() == AppState::MAIN_MENU) // No actors must be spawned; they keep pointers to CacheEntries
                        {
                            RoR::Log("[RoR|ModCache] Cache rebuild requested");
                            App::GetGuiManager()->SetMouseCursorVisibility(GUIManager::MouseCursorVisibility::HIDDEN);
                            App::GetContentManager()->InitModCache(CacheValidity::NEEDS_REBUILD);
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_APP_LOAD_SCRIPT_REQUESTED:
                {
                    LoadScriptRequest* request = static_cast<LoadScriptRequest*>(m.payload);
                    try
                    {
                        ActorPtr actor = App::GetGameContext()->GetActorManager()->GetActorById(request->lsr_associated_actor);
                        int32_t netuid = -1;
                        if (request->lsr_category == ScriptCategory::AI_BOT)
                        {
                            // Network user must be registered before script's `main()` runs.
                            ROR_ASSERT(App::mp_state->getEnum<MpState>() == MpState::LOCAL_SCRIPT && "AI_BOT scripts can only be loaded under 'mp_state = LOCAL_SCRIPT (3)'.");
                            RoRnet::UserInfo u;
                            std::memset(&u, 0, sizeof(u));
                            strcpy(u.username, "Bot");
                            strcpy(u.language, "cz_CZ");
                            strcpy(u.sessiontype, "normal");
                            strcpy(u.clientname, "Script");
                            strcpy(u.clientversion, "Script");
                            u.authstatus = RoRnet::AUTH_RANKED;
                            // Register with server script - fills UID and color
                            App::GetServerScript()->createClient(u);
                            netuid = u.uniqueid;
                            // Register locally
                            App::GetNetwork()->AddBotUserInfo(u);
                            App::GetGuiManager()->MpClientList.UpdateClients(); // OK to invoke directly - processing MSG_APP_LOAD_SCRIPT_REQUESTED
                        }
                        // Notifications for script manipulations are sent by loadScript().
                        ScriptUnitID_t nid = App::GetScriptEngine()->loadScript(request->lsr_filename, request->lsr_category, actor, netuid, request->lsr_buffer);
                        if (nid == SCRIPTUNITID_INVALID && request->lsr_category == ScriptCategory::AI_BOT)
                        {
                            // AI_BOT failed, clean up network user
                            App::GetServerScript()->queueMessageUserLeave(netuid);
                            App::GetNetwork()->RemoveBotUserInfo(netuid);
                            App::GetGuiManager()->MpClientList.UpdateClients(); // OK to invoke directly - processing MSG_APP_LOAD_SCRIPT_REQUESTED
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_APP_UNLOAD_SCRIPT_REQUESTED:
                {
                    ScriptUnitID_t* id = static_cast<ScriptUnitID_t*>(m.payload);
                    try
                    {
                        ScriptCategory cat = App::GetScriptEngine()->getScriptUnit(*id).scriptCategory;
                        int32_t netuid = App::GetScriptEngine()->getScriptUnit(*id).associatedNetUid;
                        // Notifications for script manipulations are sent by unloadScript().
                        App::GetScriptEngine()->unloadScript(*id);
                        if (cat == ScriptCategory::AI_BOT)
                        {
                            // AI_BOT script unloaded, clean up local network user
                            App::GetNetwork()->RemoveBotUserInfo(netuid);
                            App::GetGuiManager()->MpClientList.UpdateClients(); // OK to invoke directly - processing MSG_APP_UNLOAD_SCRIPT_REQUESTED
                            // Also clean up any actors spawned by the bot
                            for (ActorPtr& actor : App::GetGameContext()->GetActorManager()->GetLocalActors())
                            {
                                if (actor->ar_vehicle_ai && actor->ar_net_source_id == netuid)
                                {
                                    App::GetGameContext()->PushMessage(Message(MSG_SIM_DELETE_ACTOR_REQUESTED, static_cast<void*>(new ActorPtr(actor))));
                                }
                            }
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete id;
                    break;
                }

                case MSG_APP_SCRIPT_THREAD_STATUS:
                {
                    ScriptEventArgs* args = static_cast<ScriptEventArgs*>(m.payload);
                    try
                    {
                        App::GetScriptEngine()->triggerEvent(SE_ANGELSCRIPT_THREAD_STATUS,
                            args->arg1, args->arg2ex, args->arg3ex, args->arg4ex, args->arg5ex, args->arg6ex, args->arg7ex);
                        delete args;
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_APP_REINIT_INPUT_REQUESTED:
                {
                    try
                    {
                        LOG(fmt::format("[RoR] !! Reinitializing input engine !!"));
                        App::DestroyInputEngine();
                        App::GetAppContext()->SetUpInput();
                        LOG(fmt::format("[RoR] DONE Reinitializing input engine."));
                        App::GetGuiManager()->LoadingWindow.SetVisible(false); // Shown by `GUI::GameSettings` when changing 'grab mode'
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_APP_REINIT_UI_REQUESTED:
                {
                    try
                    {
                        float ui_scale_clamped = Ogre::Math::Clamp(App::ui_scale_factor->getFloat(), UI_SCALE_FACTOR_MIN, UI_SCALE_FACTOR_MAX);
                        if (App::ui_scale_factor->getFloat() != ui_scale_clamped)
                        {
                            LOG(fmt::format("[RoR] Invalid value of 'ui_scale_factor' ({}), clamping to bounds <{}, {}>",
                                App::ui_scale_factor->getFloat(), UI_SCALE_FACTOR_MIN, UI_SCALE_FACTOR_MAX));
                            App::ui_scale_factor->setVal(ui_scale_clamped);
                        }
                        LOG(fmt::format("[RoR] Reinitializing UI (scale factor: {})", App::ui_scale_factor->getFloat()));
                        App::GetGuiManager()->ReinitUI(); // OK to invoke directly - no ImGui frame is in progress while processing messages.
                        if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
                        {
                            for (ActorPtr& actor: App::GetGameContext()->GetActorManager()->GetActors())
                            {
                                actor->ar_dashboard->applyUiScale(); // MyGUI-based dashboards
                            }
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                // -- Network events --

                case MSG_NET_CONNECT_REQUESTED:
                {
#if USE_SOCKETW
                    try
                    {
                        if (App::GetServerScript()->IsRunning())
                        {
                            App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_ACTOR, Console::CONSOLE_SYSTEM_NOTICE,
                                _L("Stopping local server script engine before connecting to remote server."));
                            App::GetServerScript()->Close();
                            App::mp_state->setVal((int)MpState::DISABLED);
                        }
                        App::GetNetwork()->StartConnecting();
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
#endif
                    break;
                }

                case MSG_NET_DISCONNECT_REQUESTED:
                {
#if USE_SOCKETW
                    try
                    {
                        if (App::mp_state->getEnum<MpState>() == MpState::CONNECTED)
                        {
                            App::GetNetwork()->Disconnect();
                            if (App::app_state->getEnum<AppState>() == AppState::MAIN_MENU)
                            {
                                App::GetGuiManager()->MainSelector.Close(); // We may get disconnected while still in map selection
                                App::GetGameContext()->PushMessage(Message(MSG_GUI_OPEN_MENU_REQUESTED));
                            }
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
#endif // USE_SOCKETW
                    break;
                }

                case MSG_NET_SERVER_KICK:
                {
                    try
                    {
                        App::GetGameContext()->PushMessage(Message(MSG_NET_DISCONNECT_REQUESTED));
                        App::GetGameContext()->PushMessage(Message(MSG_SIM_UNLOAD_TERRN_REQUESTED));
                        App::GetGameContext()->PushMessage(Message(MSG_GUI_OPEN_MENU_REQUESTED));
                        App::GetGuiManager()->ShowMessageBox(_LC("Network", "Network disconnected"), m.description.c_str());
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_NET_RECV_ERROR:
                {
                    try
                    {
                        App::GetGameContext()->PushMessage(Message(MSG_NET_DISCONNECT_REQUESTED));
                        App::GetGameContext()->PushMessage(Message(MSG_SIM_UNLOAD_TERRN_REQUESTED));
                        App::GetGameContext()->PushMessage(Message(MSG_GUI_OPEN_MENU_REQUESTED));
                        App::GetGuiManager()->ShowMessageBox(_L("Network fatal error: "), m.description.c_str());
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_NET_CONNECT_STARTED:
                {
                    try
                    {
                        App::GetGuiManager()->LoadingWindow.SetProgressNetConnect(m.description);
                        App::GetGuiManager()->MultiplayerSelector.SetVisible(false);
                        App::GetGameContext()->PushMessage(Message(MSG_GUI_CLOSE_MENU_REQUESTED));
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_NET_CONNECT_PROGRESS:
                {
                    try
                    {
                        App::GetGuiManager()->LoadingWindow.SetProgressNetConnect(m.description);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_NET_CONNECT_SUCCESS:
                {
#if USE_SOCKETW
                    try
                    {
                        App::GetGuiManager()->LoadingWindow.SetVisible(false);
                        App::GetNetwork()->StopConnecting();
                        App::mp_state->setVal((int)RoR::MpState::CONNECTED);
                        RoR::ChatSystem::SendStreamSetup();
                        if (!App::GetMumble())
                        {
                            App::CreateMumble();
                        }
                        if (App::GetNetwork()->GetTerrainName() != "any")
                        {
                            App::GetGameContext()->PushMessage(Message(MSG_SIM_LOAD_TERRN_REQUESTED, App::GetNetwork()->GetTerrainName()));
                        }
                        else
                        {
                            // Connected -> go directly to map selector
                            if (App::diag_preset_terrain->getStr().empty())
                            {
                                RoR::Message m(MSG_GUI_OPEN_SELECTOR_REQUESTED);
                                m.payload = reinterpret_cast<void*>(new LoaderType(LT_Terrain));
                                App::GetGameContext()->PushMessage(m);
                            }
                            else
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_SIM_LOAD_TERRN_REQUESTED, App::diag_preset_terrain->getStr()));
                            }
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
#endif // USE_SOCKETW
                    break;
                }

                case MSG_NET_CONNECT_FAILURE:
                {
#if USE_SOCKETW
                    try
                    {
                        App::GetGuiManager()->LoadingWindow.SetVisible(false);
                        App::GetNetwork()->StopConnecting();
                        App::GetGameContext()->PushMessage(Message(MSG_NET_DISCONNECT_REQUESTED));
                        App::GetGameContext()->PushMessage(Message(MSG_GUI_OPEN_MENU_REQUESTED));
                        App::GetGuiManager()->ShowMessageBox(
                            _LC("Network", "Multiplayer: connection failed"), m.description.c_str());
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
#endif // USE_SOCKETW
                    break;
                }

                case MSG_NET_REFRESH_SERVERLIST_SUCCESS:
                {
                    GUI::MpServerInfoVec* data = static_cast<GUI::MpServerInfoVec*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->MultiplayerSelector.UpdateServerlist(data);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete data;
                    break;
                }

                case MSG_NET_REFRESH_SERVERLIST_FAILURE:
                {
                    CurlFailInfo* failinfo = static_cast<CurlFailInfo*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->MultiplayerSelector.DisplayRefreshFailed(failinfo);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete failinfo;
                    break;
                }

                case MSG_NET_REFRESH_REPOLIST_SUCCESS:
                {
                    GUI::ResourcesCollection* data = static_cast<GUI::ResourcesCollection*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->RepositorySelector.UpdateResources(data);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete data;
                    break;
                }

                case MSG_NET_OPEN_RESOURCE_SUCCESS:
                {
                    GUI::ResourcesCollection* data = static_cast<GUI::ResourcesCollection*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->RepositorySelector.UpdateResourceFilesAndDescription(data);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete data;
                    break;
                }

                case MSG_NET_REFRESH_REPOLIST_FAILURE:
                {
                    CurlFailInfo* failinfo = static_cast<CurlFailInfo*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->RepositorySelector.ShowError(failinfo);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete failinfo;
                    break;
                }

                case MSG_NET_FETCH_AI_PRESETS_SUCCESS:
                {
                    try
                    {
                        App::GetGuiManager()->TopMenubar.ai_presets_extern_fetching = false;
                        App::GetGuiManager()->TopMenubar.ai_presets_extern.Parse(m.description.c_str());
                        App::GetGuiManager()->TopMenubar.RefreshAiPresets();
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_NET_FETCH_AI_PRESETS_FAILURE:
                {
                    try
                    {
                        App::GetGuiManager()->TopMenubar.ai_presets_extern_fetching = false;
                        App::GetGuiManager()->TopMenubar.ai_presets_extern_error = m.description;
                        App::GetGuiManager()->TopMenubar.RefreshAiPresets();
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_NET_ADD_PEEROPTIONS_REQUESTED:
                {
                    PeerOptionsRequest* request = static_cast<PeerOptionsRequest*>(m.payload);
                    try
                    {
                        // Record the options for future incoming traffic.
                        App::GetNetwork()->AddPeerOptions(request);

                        // On MUTE_CHAT also purge old messages
                        if (BITMASK_IS_1(request->por_peeropts, RoRnet::PEEROPT_MUTE_CHAT))
                        {
                            App::GetConsole()->purgeNetChatMessagesByUser(request->por_uid);
                        }

                        // MUTE existing actors if needed
                        if (BITMASK_IS_1(request->por_peeropts, RoRnet::PEEROPT_MUTE_ACTORS))
                        {
                            for (ActorPtr& actor : App::GetGameContext()->GetActorManager()->GetActors())
                            {
                                if (actor->ar_net_source_id == request->por_uid)
                                {
                                    App::GetGameContext()->PushMessage(Message(MSG_SIM_MUTE_NET_ACTOR_REQUESTED, new ActorPtr(actor)));
                                }
                            }
                        }

                        // HIDE existing actors if needed
                        if (BITMASK_IS_1(request->por_peeropts, RoRnet::PEEROPT_HIDE_ACTORS))
                        {
                            for (ActorPtr& actor : App::GetGameContext()->GetActorManager()->GetActors())
                            {
                                if (actor->ar_net_source_id == request->por_uid)
                                {
                                    App::GetGameContext()->PushMessage(Message(MSG_SIM_HIDE_NET_ACTOR_REQUESTED, new ActorPtr(actor)));
                                }
                            }
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_NET_REMOVE_PEEROPTIONS_REQUESTED:
                {
                    PeerOptionsRequest* request = static_cast<PeerOptionsRequest*>(m.payload);
                    try
                    {
                        // Record the options for future incoming traffic.
                        App::GetNetwork()->RemovePeerOptions(request);

                        // un-MUTE existing actors if needed
                        if (BITMASK_IS_1(request->por_peeropts, RoRnet::PEEROPT_MUTE_ACTORS))
                        {
                            for (ActorPtr& actor : App::GetGameContext()->GetActorManager()->GetActors())
                            {
                                if (actor->ar_net_source_id == request->por_uid)
                                {
                                    App::GetGameContext()->PushMessage(Message(MSG_SIM_UNMUTE_NET_ACTOR_REQUESTED, new ActorPtr(actor)));
                                }
                            }
                        }

                        // un-HIDE existing actors if needed
                        if (BITMASK_IS_1(request->por_peeropts, RoRnet::PEEROPT_HIDE_ACTORS))
                        {
                            for (ActorPtr& actor : App::GetGameContext()->GetActorManager()->GetActors())
                            {
                                if (actor->ar_net_source_id == request->por_uid)
                                {
                                    App::GetGameContext()->PushMessage(Message(MSG_SIM_UNHIDE_NET_ACTOR_REQUESTED, new ActorPtr(actor)));
                                }
                            }
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_NET_DOWNLOAD_REPOIMAGE_SUCCESS:
                case MSG_NET_DOWNLOAD_REPOIMAGE_FAILURE: // If failed there is no file on disk so placeholder will be set instead.
                {
                    RepoImageDownloadRequest* rq = static_cast<RepoImageDownloadRequest*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->RepositorySelector.LoadDownloadedImage(rq);
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete rq;
                    break;
                }

                case MSG_NET_DOWNLOAD_REPOFILE_REQUESTED:
                {
                    RepoFileInstallRequest* request = static_cast<RepoFileInstallRequest*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->RepositorySelector.QueueInstallRepoFile(request);

                        App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_NOTICE,
                                                       fmt::format(_LC("RepositorySelector", "Repo file installation requested: {}"), request->rfir_filename));
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                // -- Gameplay events --

                case MSG_SIM_PAUSE_REQUESTED:
                {
                    try
                    {
                        for (ActorPtr& actor: App::GetGameContext()->GetActorManager()->GetActors())
                        {
                            actor->muteAllSounds();
                        }
                        App::sim_state->setVal((int)SimState::PAUSED);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_SIM_UNPAUSE_REQUESTED:
                {
                    try
                    {
                        for (ActorPtr& actor: App::GetGameContext()->GetActorManager()->GetActors())
                        {
                            if (!actor->ar_muted_by_peeropt)
                            {
                                actor->unmuteAllSounds();
                            }
                        }
                        App::sim_state->setVal((int)SimState::RUNNING);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_SIM_LOAD_TERRN_REQUESTED:
                {
                    try
                    {
                        App::GetGuiManager()->SetMouseCursorVisibility(GUIManager::MouseCursorVisibility::HIDDEN);
                        App::GetGuiManager()->LoadingWindow.SetProgress(5, _L("Loading resources"));

                        if (App::GetGameContext()->LoadTerrain(m.description))
                        {
                            App::GetGameContext()->CreatePlayerCharacter();
                            // Spawn preselected vehicle; commandline has precedence
                            if (App::cli_preset_vehicle->getStr() != "")
                                App::GetGameContext()->SpawnPreselectedActor(App::cli_preset_vehicle->getStr(), App::cli_preset_veh_config->getStr()); // Needs character for position
                            else if (App::diag_preset_vehicle->getStr() != "")
                                App::GetGameContext()->SpawnPreselectedActor(App::diag_preset_vehicle->getStr(), App::diag_preset_veh_config->getStr()); // Needs character for position
                            App::GetGameContext()->GetSceneMouse().InitializeVisuals();
                            App::CreateOverlayWrapper();
                            App::GetGuiManager()->DirectionArrow.LoadOverlay();
                            if (App::audio_menu_music->getBool())
                            {
                                SOUND_KILL(-1, SS_TRIG_MAIN_MENU);
                            }
                            App::GetDiscordRpc()->UpdatePresence();
                            App::sim_state->setVal((int)SimState::RUNNING);
                            App::app_state->setVal((int)AppState::SIMULATION);
                            App::GetGuiManager()->GameMainMenu .SetVisible(false);
                            App::GetGuiManager()->MenuWallpaper->hide();
                            App::GetGuiManager()->LoadingWindow.SetVisible(false);
                            App::GetGuiManager()->SetMouseCursorVisibility(GUIManager::MouseCursorVisibility::VISIBLE);
                            App::gfx_fov_external->setVal(App::gfx_fov_external_default->getInt());
                            App::gfx_fov_internal->setVal(App::gfx_fov_internal_default->getInt());
    #ifdef USE_SOCKETW
                            if (App::mp_state->getEnum<MpState>() == MpState::CONNECTED)
                            {
                                App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_NOTICE,
                                                                      fmt::format(_LC("ChatBox", "Press {} to start chatting"),
                                                   App::GetInputEngine()->getEventCommandTrimmed(EV_COMMON_ENTER_CHATMODE)), "lightbulb.png");
                            }
    #endif // USE_SOCKETW
                            if (App::io_outgauge_mode->getInt() > 0)
                            {
                                App::GetOutGauge()->Connect();
                            }
                        }
                        else
                        {
                            if (App::mp_state->getEnum<MpState>() == MpState::CONNECTED)
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_NET_DISCONNECT_REQUESTED));
                            }
                            else
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_GUI_OPEN_MENU_REQUESTED));
                            }
                            App::GetGuiManager()->LoadingWindow.SetVisible(false);
                            failed_m = true;
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_SIM_UNLOAD_TERRN_REQUESTED:
                {
                    try
                    {
                        if (App::sim_state->getEnum<SimState>() == SimState::EDITOR_MODE)
                        {
                            App::GetGameContext()->GetTerrain()->GetTerrainEditor()->WriteSeparateOutputFile();
                        }
                        App::GetGameContext()->SaveScene("autosave.sav");
                        App::GetGameContext()->ChangePlayerActor(nullptr);
                        App::GetGameContext()->GetActorManager()->CleanUpSimulation();
                        App::GetGameContext()->GetCharacterFactory()->DeleteAllCharacters();
                        App::GetGameContext()->GetSceneMouse().DiscardVisuals();
                        App::DestroyOverlayWrapper();
                        App::GetCameraManager()->ResetAllBehaviors();
                        App::GetGuiManager()->CollisionsDebug.CleanUp();
                        App::GetGuiManager()->MainSelector.Close();
                        App::GetGuiManager()->LoadingWindow.SetVisible(false);
                        App::GetGuiManager()->MenuWallpaper->show();
                        App::GetGuiManager()->TopMenubar.ai_waypoints.clear();
                        App::sim_state->setVal((int)SimState::OFF);
                        App::app_state->setVal((int)AppState::MAIN_MENU);
                        App::GetGameContext()->UnloadTerrain();
                        App::GetGfxScene()->ClearScene();
                        App::sim_terrain_name->setStr("");
                        App::sim_terrain_gui_name->setStr("");
                        App::GetOutGauge()->Close();
                        App::GetSoundScriptManager()->SetListener(/*position:*/Ogre::Vector3::ZERO, /*direction:*/Ogre::Vector3::ZERO, /*up:*/Ogre::Vector3::UNIT_Y, /*velocity:*/Ogre::Vector3::ZERO);
                        App::GetSoundScriptManager()->getSoundManager()->CleanUp();
                        App::GetGameContext()->ResetRaceSystem();
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_SIM_LOAD_SAVEGAME_REQUESTED:
                {
                    try
                    {
                        std::string terrn_filename = App::GetGameContext()->ExtractSceneTerrain(m.description);
                        if (terrn_filename == "")
                        {
                            Str<400> msg; msg << _L("Could not read savegame file") << "'" << m.description << "'";
                            App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_ERROR, msg.ToCStr());
                            if (App::app_state->getEnum<AppState>() == AppState::MAIN_MENU)
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_GUI_OPEN_MENU_REQUESTED));
                            }
                        }
                        else if (terrn_filename == App::sim_terrain_name->getStr())
                        {
                            App::GetGameContext()->LoadScene(m.description);
                        }
                        else if (terrn_filename != App::sim_terrain_name->getStr() && App::mp_state->getEnum<MpState>() == MpState::CONNECTED)
                        {
                            Str<400> msg; msg << _L("Error while loading scene: Terrain mismatch");
                            App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_ERROR, msg.ToCStr());
                        }
                        else
                        {
                            if (App::sim_terrain_name->getStr() != "")
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_SIM_UNLOAD_TERRN_REQUESTED));
                            }

                            RoR::LogFormat("[RoR|Savegame] Loading terrain '%s' ...", terrn_filename.c_str());
                            App::GetGameContext()->PushMessage(Message(MSG_SIM_LOAD_TERRN_REQUESTED, terrn_filename));
                            // Loading terrain may produce actor-spawn requests; the savegame-request must be posted after them.
                            App::GetGameContext()->ChainMessage(Message(MSG_SIM_LOAD_SAVEGAME_REQUESTED, m.description));
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_SIM_SPAWN_ACTOR_REQUESTED:
                {
                    ActorSpawnRequest* rq = static_cast<ActorSpawnRequest*>(m.payload);
                    try
                    {
                        if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
                        {
                            App::GetGameContext()->SpawnActor(*rq);
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete rq;
                    break;
                }

                case MSG_SIM_MODIFY_ACTOR_REQUESTED:
                {
                    ActorModifyRequest* rq = static_cast<ActorModifyRequest*>(m.payload);
                    try
                    {
                        if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
                        {
                            App::GetGameContext()->ModifyActor(*rq);
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete rq;
                    break;
                }

                case MSG_SIM_DELETE_ACTOR_REQUESTED:
                {
                    ActorPtr* actor_ptr = static_cast<ActorPtr*>(m.payload);
                    try
                    {
                        ROR_ASSERT(actor_ptr);
                        if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
                        {
                            App::GetGameContext()->DeleteActor(*actor_ptr);
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete actor_ptr;
                    break;
                }

                case MSG_SIM_SEAT_PLAYER_REQUESTED:
                {
                    ActorPtr* actor_ptr = static_cast<ActorPtr*>(m.payload);
                    try
                    {
                        ROR_ASSERT(actor_ptr); // Even if leaving vehicle, the pointer must be valid.
                        if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
                        {
                            App::GetGameContext()->ChangePlayerActor(*actor_ptr);
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete actor_ptr;
                    break;
                }

                case MSG_SIM_TELEPORT_PLAYER_REQUESTED:
                {
                    Ogre::Vector3* pos = static_cast<Ogre::Vector3*>(m.payload);
                    try
                    {
                        if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
                        {
                            App::GetGameContext()->TeleportPlayer(pos->x, pos->z);
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete pos;
                    break;
                }

                case MSG_SIM_HIDE_NET_ACTOR_REQUESTED:
                {
                    ActorPtr* actor_ptr = static_cast<ActorPtr*>(m.payload);
                    try
                    {
                        ROR_ASSERT(actor_ptr);
                        if ((App::mp_state->getEnum<MpState>() == MpState::CONNECTED) &&
                            ((*actor_ptr)->ar_state == ActorState::NETWORKED_OK))
                        {
                            ActorPtr actor = *actor_ptr;
                            actor->ar_state = ActorState::NETWORKED_HIDDEN; // Stop net. updates
                            App::GetGfxScene()->RemoveGfxActor(actor->GetGfxActor()); // Remove visuals (also stops updating SimBuffer)
                            actor->GetGfxActor()->GetSimDataBuffer().simbuf_actor_state = ActorState::NETWORKED_HIDDEN; // Hack - manually propagate the new state to SimBuffer so Character can reflect it.
                            actor->GetGfxActor()->SetAllMeshesVisible(false);
                            actor->GetGfxActor()->SetCastShadows(false);
                            actor->muteAllSounds(); // Stop sounds
                            actor->forceAllFlaresOff();
                            actor->setSmokeEnabled(false);
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete actor_ptr;
                    break;
                }

                case MSG_SIM_UNHIDE_NET_ACTOR_REQUESTED:
                {
                    ActorPtr* actor_ptr = static_cast<ActorPtr*>(m.payload);
                    try
                    {
                        ROR_ASSERT(actor_ptr);
                        if (App::mp_state->getEnum<MpState>() == MpState::CONNECTED &&
                            ((*actor_ptr)->ar_state == ActorState::NETWORKED_HIDDEN))
                        {
                            ActorPtr actor = *actor_ptr;
                            actor->ar_state = ActorState::NETWORKED_OK; // Resume net. updates
                            App::GetGfxScene()->RegisterGfxActor(actor->GetGfxActor()); // Restore visuals (also resumes updating SimBuffer)
                            actor->GetGfxActor()->SetAllMeshesVisible(true);
                            actor->GetGfxActor()->SetCastShadows(true);
                            actor->unmuteAllSounds(); // Unmute sounds
                            actor->setSmokeEnabled(true);
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete actor_ptr;
                    break;
                }

                case MSG_SIM_MUTE_NET_ACTOR_REQUESTED:
                {
                    ActorPtr* actor_ptr = static_cast<ActorPtr*>(m.payload);
                    try
                    {
                        ROR_ASSERT(actor_ptr);
                        ActorPtr actor = *actor_ptr;
                        const bool valid_remote_actor = (App::mp_state->getEnum<MpState>() == MpState::CONNECTED) && actor->ar_state == ActorState::NETWORKED_OK;
                        const bool valid_ai_actor = (App::mp_state->getEnum<MpState>() == MpState::LOCAL_SCRIPT) && actor->ar_state == ActorState::LOCAL_SIMULATED && actor->ar_vehicle_ai;
                        if (valid_remote_actor || valid_ai_actor)
                        {
                            actor->ar_muted_by_peeropt = true;
                            actor->muteAllSounds();
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete actor_ptr;
                    break;
                }

                case MSG_SIM_UNMUTE_NET_ACTOR_REQUESTED:
                {
                    ActorPtr* actor_ptr = static_cast<ActorPtr*>(m.payload);
                    try
                    {
                        ROR_ASSERT(actor_ptr);
                        ActorPtr actor = *actor_ptr;
                        const bool valid_remote_actor = (App::mp_state->getEnum<MpState>() == MpState::CONNECTED) && actor->ar_state == ActorState::NETWORKED_OK;
                        const bool valid_ai_actor = (App::mp_state->getEnum<MpState>() == MpState::LOCAL_SCRIPT) && actor->ar_state == ActorState::LOCAL_SIMULATED && actor->ar_vehicle_ai;
                        if (valid_remote_actor || valid_ai_actor)
                        {
                            actor->ar_muted_by_peeropt = false;
                            actor->unmuteAllSounds();
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete actor_ptr;
                    break;
                }

                case MSG_SIM_SCRIPT_EVENT_TRIGGERED:
                {
                    ScriptEventArgs* args = static_cast<ScriptEventArgs*>(m.payload);
                    try
                    {
                        if (args->type == SE_GENERIC_FREEFORCES_ACTIVITY && args->arg1 == freeForcesActivityType::FREEFORCESACTIVITY_BROKEN)
                        {
                            App::GetGfxScene()->OnFreeForceBroken(args->arg2ex);
                        }
                        else if (args->type == SE_GENERIC_MODCACHE_ACTIVITY && args->arg1 == modCacheActivityType::MODCACHEACTIVITY_ENTRY_ADDED && App::mp_state->getEnum<MpState>() == MpState::CONNECTED)
                        {
                            // Catch up to other players who may already be driving this mod
                            App::GetGameContext()->GetActorManager()->RetryFailedStreamRegistrations(args);
                        }
                        App::GetScriptEngine()->triggerEvent(args->type, args->arg1, args->arg2ex, args->arg3ex, args->arg4ex, args->arg5ex, args->arg6ex, args->arg7ex, args->arg8ex);

                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete args;
                    break;
                }

                case MSG_SIM_SCRIPT_CALLBACK_QUEUED:
                {
                    ScriptCallbackArgs* args = static_cast<ScriptCallbackArgs*>(m.payload);
                    try
                    {
                        App::GetScriptEngine()->envokeCallback(args->eventsource->es_script_handler, args->eventsource, args->node);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete args;
                    break;
                }

                case MSG_SIM_ACTOR_LINKING_REQUESTED:
                {
                    // Estabilishing a physics linkage between 2 actors modifies a global linkage table
                    // and triggers immediate update of every actor's linkage tables,
                    // so it has to be done sequentially on main thread.
                    // ---------------------------------------------------------------------------------
                    ActorLinkingRequest* request = static_cast<ActorLinkingRequest*>(m.payload);
                    try
                    {
                        ActorPtr actor = App::GetGameContext()->GetActorManager()->GetActorById(request->alr_actor_instance_id);
                        if (actor)
                        {
                            switch (request->alr_type)
                            {
                            case ActorLinkingRequestType::HOOK_LOCK:
                            case ActorLinkingRequestType::HOOK_UNLOCK:
                            case ActorLinkingRequestType::HOOK_TOGGLE:
                                actor->hookToggle(request->alr_hook_group, request->alr_type);
                                break;

                            case ActorLinkingRequestType::HOOK_MOUSE_TOGGLE:
                                actor->hookToggle(request->alr_hook_group, request->alr_type, request->alr_hook_mousenode);
                                    TRIGGER_EVENT_ASYNC(SE_TRUCK_MOUSE_GRAB, request->alr_actor_instance_id);
                                break;

                            case ActorLinkingRequestType::TIE_TOGGLE:
                                actor->tieToggle(request->alr_tie_group);
                                break;

                            case ActorLinkingRequestType::ROPE_TOGGLE:
                                actor->ropeToggle(request->alr_rope_group);
                                break;

                            case ActorLinkingRequestType::SLIDENODE_TOGGLE:
                                actor->toggleSlideNodeLock();
                                break;
                            }
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_SIM_ADD_FREEFORCE_REQUESTED:
                {
                    FreeForceRequest* rq = static_cast<FreeForceRequest*>(m.payload);
                    try
                    {
                        App::GetGameContext()->GetActorManager()->AddFreeForce(rq);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete rq;
                    break;
                }

                case MSG_SIM_MODIFY_FREEFORCE_REQUESTED:
                {
                    FreeForceRequest* rq = static_cast<FreeForceRequest*>(m.payload);
                    try
                    {
                        App::GetGameContext()->GetActorManager()->ModifyFreeForce(rq);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete rq;
                    break;
                }

                case MSG_SIM_REMOVE_FREEFORCE_REQUESTED:
                {
                    FreeForceID_t* rq = static_cast<FreeForceID_t*>(m.payload);
                    try
                    {
                        App::GetGameContext()->GetActorManager()->RemoveFreeForce(*rq);
                        App::GetGfxScene()->OnFreeForceRemoved(*rq);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete rq;
                    break;
                }

                // -- GUI events ---

                case MSG_GUI_OPEN_MENU_REQUESTED:
                {
                    try
                    {
                        App::GetGuiManager()->GameMainMenu.SetVisible(true);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_GUI_CLOSE_MENU_REQUESTED:
                {
                    try
                    {
                        App::GetGuiManager()->GameMainMenu.SetVisible(false);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_GUI_OPEN_SELECTOR_REQUESTED:
                {
                    LoaderType* type = static_cast<LoaderType*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->MainSelector.Show(*type, m.description);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete type;
                    break;
                }

                case MSG_GUI_CLOSE_SELECTOR_REQUESTED:
                {
                    try
                    {
                        App::GetGuiManager()->MainSelector.Close();
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_GUI_MP_CLIENTS_REFRESH:
                {
                    try
                    {
                        App::GetGuiManager()->MpClientList.UpdateClients();
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_GUI_SHOW_MESSAGE_BOX_REQUESTED:
                {
                    GUI::MessageBoxConfig* conf = static_cast<GUI::MessageBoxConfig*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->ShowMessageBox(*conf);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete conf;
                    break;
                }

                case MSG_NET_DOWNLOAD_REPOFILE_PROGRESS:
                {
                    int* percentage = static_cast<int*>(m.payload);
                    try
                    {
                        if (percentage)
                        {
                            App::GetGuiManager()->LoadingWindow.SetProgress(*percentage, m.description, false);
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete percentage;
                    break;
                }

                case MSG_NET_DOWNLOAD_REPOFILE_SUCCESS:
                case MSG_NET_DOWNLOAD_REPOFILE_FAILURE:
                {
                    RepoFileInstallRequest* request = static_cast<RepoFileInstallRequest*>(m.payload);
                    try
                    {
                        App::GetGuiManager()->LoadingWindow.SetVisible(false);
                        App::GetGuiManager()->RepositorySelector.SetVisible(true);
                        App::GetGuiManager()->RepositorySelector.InstallDownloadedRepoFile(m.type, request);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_GUI_REFRESH_TUNING_MENU_REQUESTED:
                {
                    try
                    {
                        App::GetGuiManager()->TopMenubar.RefreshTuningMenu();
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_GUI_SHOW_CHATBOX_REQUESTED:
                {
                    try
                    {
                        App::GetGuiManager()->ChatBox.SetVisible(true);
                        if (m.description != "")
                        {
                            App::GetGuiManager()->ChatBox.AssignBuffer(m.description);
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_GUI_OPEN_MP_SETTINGS_REQUESTED:
                {
                    try
                    {
                        App::GetGuiManager()->GameMainMenu.SetVisible(false);
                        App::GetGuiManager()->MultiplayerSelector.SetVisible(true);
                        App::GetGuiManager()->MultiplayerSelector.SetSettingsTabSelected();
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                // -- Editing events --

                case MSG_EDI_MODIFY_GROUNDMODEL_REQUESTED:
                {
                    try
                    {
                        ground_model_t* modified_gm = static_cast<ground_model_t*>(m.payload);
                        ground_model_t* live_gm = App::GetGameContext()->GetTerrain()->GetCollisions()->getGroundModelByString(modified_gm->name);
                        *live_gm = *modified_gm; // Copy over
                        //DO NOT `delete` the payload - it's a weak pointer, the data are owned by `RoR::Collisions`; See `enum MsgType` in file 'Application.h'.
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_EDI_ENTER_TERRN_EDITOR_REQUESTED:
                {
                    try
                    {
                        if (App::sim_state->getEnum<SimState>() != SimState::EDITOR_MODE)
                        {
                            App::sim_state->setVal((int)SimState::EDITOR_MODE);
                            App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_NOTICE,
                                                          _L("Entered terrain editing mode"));

                            App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_NOTICE,
                                fmt::format(_L("Press {} or middle mouse click to select an object"),
                                    App::GetInputEngine()->getEventCommandTrimmed(EV_COMMON_ENTER_OR_EXIT_TRUCK)), "lightbulb.png");
                            
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_EDI_LEAVE_TERRN_EDITOR_REQUESTED:
                {
                    try
                    {
                        if (App::sim_state->getEnum<SimState>() == SimState::EDITOR_MODE)
                        {
                            App::GetGameContext()->GetTerrain()->GetTerrainEditor()->WriteSeparateOutputFile(); // Always write 'editor_out.log'
                            App::GetGameContext()->GetTerrain()->GetTerrainEditor()->ClearSelectedObject();
                            App::sim_state->setVal((int)SimState::RUNNING);
                            App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_NOTICE,
                                                          _L("Left terrain editing mode"));
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_EDI_SAVE_TERRN_CHANGES_REQUESTED:
                {
                    try
                    {
                        if (App::sim_state->getEnum<SimState>() == SimState::EDITOR_MODE
                            && App::GetGameContext()->GetTerrain()->getCacheEntry()->resource_bundle_type == "FileSystem")
                        {
                            // This is a project (unzipped mod) - update TOBJ files in place
                            App::GetGameContext()->GetTerrain()->GetTerrainEditor()->WriteEditsToTobjFiles();
                            App::GetConsole()->putMessage(Console::CONSOLE_MSGTYPE_INFO, Console::CONSOLE_SYSTEM_NOTICE,
                                _L("Terrain files have been updated"));
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_EDI_LOAD_BUNDLE_REQUESTED:
                {
                    CacheEntryPtr* entry_ptr = static_cast<CacheEntryPtr*>(m.payload);
                    try
                    {
                        App::GetCacheSystem()->LoadResource(*entry_ptr);
                        TRIGGER_EVENT_ASYNC(SE_GENERIC_MODCACHE_ACTIVITY,  
                            /*ints*/ MODCACHEACTIVITY_BUNDLE_LOADED, (*entry_ptr)->number, 0, 0,
                            /*strings*/ (*entry_ptr)->resource_group);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete entry_ptr;
                    break;
                }

                case MSG_EDI_RELOAD_BUNDLE_REQUESTED:
                {
                    // To reload the bundle, it's resource group must be destroyed and re-created. All actors using it must be deleted.
                    CacheEntryPtr* entry_ptr = static_cast<CacheEntryPtr*>(m.payload);
                    try
                    {
                        bool all_clear = true;
                        for (ActorPtr& actor: App::GetGameContext()->GetActorManager()->GetActors())
                        {
                            if (actor->GetGfxActor()->GetResourceGroup() == (*entry_ptr)->resource_group)
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_SIM_DELETE_ACTOR_REQUESTED, static_cast<void*>(new ActorPtr(actor))));
                                all_clear = false;
                            }
                        }

                        if (all_clear)
                        {
                            // Nobody uses the RG anymore -> destroy and re-create it.
                            App::GetCacheSystem()->ReLoadResource(*entry_ptr);

                            TRIGGER_EVENT_ASYNC(SE_GENERIC_MODCACHE_ACTIVITY,  
                                /*ints*/ MODCACHEACTIVITY_BUNDLE_RELOADED, (*entry_ptr)->number, 0, 0,
                                /*strings*/ (*entry_ptr)->resource_group);

                            delete entry_ptr;
                        }
                        else
                        {
                            // Re-post the same message again so that it's message chain is executed later.
                            App::GetGameContext()->PushMessage(m);
                            failed_m = true;
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_EDI_UNLOAD_BUNDLE_REQUESTED:
                {
                    // Unloading bundle means the resource group will be destroyed. All actors using it must be deleted.
                    CacheEntryPtr* entry_ptr = static_cast<CacheEntryPtr*>(m.payload);
                    try
                    {
                        bool all_clear = true;
                        for (ActorPtr& actor: App::GetGameContext()->GetActorManager()->GetActors())
                        {
                            ROR_ASSERT(actor);
                            ROR_ASSERT(actor->getUsedActorEntry());
                            const bool uses_actor_rg = (actor->getUsedActorEntry()->resource_group == (*entry_ptr)->resource_group);
                            // Skin entry is optional.
                            const bool uses_skin_rg = (actor->getUsedSkinEntry() && actor->getUsedSkinEntry()->resource_group == (*entry_ptr)->resource_group);
                            // Look for addonparts, too.
                            const bool uses_addonpart_rg = std::find_if(
                                actor->getUsedAddonpartEntries().begin(),
                                actor->getUsedAddonpartEntries().end(),
                                [entry_ptr](const CacheEntryPtr& ap_entry)
                                {
                                    return ap_entry->resource_group == (*entry_ptr)->resource_group;
                                }) != actor->getUsedAddonpartEntries().end();
                            // Finally look for assetpacks
                            const bool uses_assetpack_rg = std::find_if(
                                actor->getUsedAssetpackEntries().begin(),
                                actor->getUsedAssetpackEntries().end(),
                                [entry_ptr](const CacheEntryPtr& ap_entry)
                                {
                                    return ap_entry->resource_group == (*entry_ptr)->resource_group;
                                }) != actor->getUsedAssetpackEntries().end();
                            if (uses_actor_rg || uses_skin_rg || uses_addonpart_rg || uses_assetpack_rg)
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_SIM_DELETE_ACTOR_REQUESTED, static_cast<void*>(new ActorPtr(actor))));
                                all_clear = false;
                            }
                        }
                        // Check terrain, too! Could have been uninstalled via RepoUI.
                        if (App::GetGameContext()->GetTerrain()
                            && App::GetGameContext()->GetTerrain()->getCacheEntry()->resource_group == (*entry_ptr)->resource_group)
                        {
                            if (App::mp_state->getEnum<MpState>() == MpState::CONNECTED)
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_NET_DISCONNECT_REQUESTED));
                            }
                            else
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_SIM_UNLOAD_TERRN_REQUESTED));
                            }
                            all_clear = false;
                        }

                        if (all_clear)
                        {
                            // Nobody uses the RG anymore -> destroy it.
                            App::GetCacheSystem()->UnLoadResource(*entry_ptr);

                            TRIGGER_EVENT_ASYNC(SE_GENERIC_MODCACHE_ACTIVITY,  
                                /*ints*/ MODCACHEACTIVITY_BUNDLE_UNLOADED, (*entry_ptr)->number, 0, 0);

                            delete entry_ptr;
                        }
                        else
                        {
                            // Re-post the same message again so that it's message chain is executed later.
                            App::GetGameContext()->PushMessage(m);
                            failed_m = true;
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
  
                    break;
                }

                case MSG_EDI_DELETE_BUNDLE_REQUESTED:
                {
                    try
                    {
                        std::string bundle_filepath;
                        if (!App::GetCacheSystem()->IsRepoFileInstalled(m.description, /*[out]*/bundle_filepath))
                        {
                            break; // nothing to do
                        }

                        // make sure the bundle is unloaded
                        bool all_clear = true;
                        for (const CacheEntryPtr& entry: App::GetCacheSystem()->GetEntries())
                        {
                            if (entry->resource_bundle_path == bundle_filepath && entry->resource_group != "")
                            {
                                App::GetGameContext()->PushMessage(Message(MSG_EDI_UNLOAD_BUNDLE_REQUESTED, static_cast<void*>(new CacheEntryPtr(entry))));
                                all_clear = false;
                            }
                        }

                        if (all_clear)
                        {
                            std::string bundle_basename, bundle_dirpath;
                            Ogre::StringUtil::splitFilename(bundle_filepath, bundle_basename, bundle_dirpath);
                            App::GetCacheSystem()->DeleteResourceBundleByFilename(bundle_basename);
                            App::GetGuiManager()->RepositorySelector.NotifyRepoFileUninstalled(bundle_basename);
                        }
                        else
                        {
                            // Re-post the same message again so that it's message chain is executed later.
                            App::GetGameContext()->PushMessage(m);
                            failed_m = true;
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }

                case MSG_EDI_CREATE_PROJECT_REQUESTED:
                {
                    CreateProjectRequest* request = static_cast<CreateProjectRequest*>(m.payload);
                    try 
                    {
                        if (!App::GetCacheSystem()->CreateProject(request))
                        {
                            failed_m = true;
                        }
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_EDI_MODIFY_PROJECT_REQUESTED:
                {
                    ModifyProjectRequest* request = static_cast<ModifyProjectRequest*>(m.payload);
                    try
                    {
                        if (App::mp_state->getEnum<MpState>() != MpState::CONNECTED) // Do not allow tuning in multiplayer
                        {
                            App::GetCacheSystem()->ModifyProject(request);
                        }
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_EDI_DELETE_PROJECT_REQUESTED:
                {
                    CacheEntryPtr* entry_ptr = static_cast<CacheEntryPtr*>(m.payload);
                    try
                    {
                        App::GetCacheSystem()->DeleteProject(*entry_ptr);
                    }
                    catch (...) 
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete entry_ptr;
                    break;
                }

                case MSG_EDI_ADD_FREEBEAMGFX_REQUESTED:
                {
                    FreeBeamGfxRequest* request = static_cast<FreeBeamGfxRequest*>(m.payload);
                    try
                    {
                        App::GetGfxScene()->AddFreeBeamGfx(request);
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_EDI_MODIFY_FREEBEAMGFX_REQUESTED:
                {
                    FreeBeamGfxRequest* request = static_cast<FreeBeamGfxRequest*>(m.payload);
                    try
                    {
                        App::GetGfxScene()->ModifyFreeBeamGfx(request);
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_EDI_DELETE_FREEBEAMGFX_REQUESTED:
                {
                    FreeBeamGfxID_t* request = static_cast<FreeBeamGfxID_t*>(m.payload);
                    try
                    {
                        App::GetGfxScene()->RemoveFreeBeamGfx(*request);
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    delete request;
                    break;
                }

                case MSG_EDI_REINIT_SKY_REQUESTED:
                {
                    try
                    {
                        App::GetGameContext()->GetTerrain()->DestroySky();
                        App::GetGameContext()->GetTerrain()->CreateSky();
                    }
                    catch (...)
                    {
                        HandleMsgQueueException(m.type);
                    }
                    break;
                }
                
                default:;
                }

                // Process chained messages
                if (!failed_m)
                {
                    for (Message& chained_msg: m.chain)
                    {
                        App::GetGameContext()->PushMessage(chained_msg);
                    }
                }

            } // Game events block
            OgreProfileEnd("RoR message queue");

            // Check FPS limit
            if (App::gfx_fps_limit->getInt() > 0)
            {
                OgreProfile("RoR FPS limiter");
                const float min_frame_time = 1.0f / Ogre::Math::Clamp(App::gfx_fps_limit->getInt(), 5, 240);
                float dt = std::chrono::duration<float>(std::chrono::high_resolution_clock::now() - start_time).count();
                while (dt < min_frame_time)
                {
                    dt = std::chrono::duration<float>(std::chrono::high_resolution_clock::now() - start_time).count();
                }
            } // Check FPS limit block

            OgreProfileBegin("RoR Main Loop");
            // Calculate delta time
            const auto now = std::chrono::high_resolution_clock::now();
            const float dt = std::chrono::duration<float>(now - start_time).count();
            start_time = now;

            // Safety net against division by zero (doesn't normally happen)
            if (dt == 0.f)
            {
                continue;
            }

#ifdef USE_SOCKETW
            // Process incoming network traffic
            if (App::mp_state->getEnum<MpState>() == MpState::CONNECTED)
            {
                std::vector<RoR::NetRecvPacket> packets = App::GetNetwork()->GetIncomingStreamData();
                if (!packets.empty())
                {
                    RoR::ChatSystem::HandleStreamData(packets);
                    if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
                    {
                        App::GetGameContext()->GetActorManager()->HandleActorStreamData(packets);
                        App::GetGameContext()->GetCharacterFactory()->handleStreamData(packets); // Update characters last (or else beam coupling might fail)
                    }
                }
            }
#endif // USE_SOCKETW

            // Set arcade controls and hydro coupling settings for player actors
            // Default to false for other actors.
            if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
            {
                ActorPtr player_actor = App::GetGameContext()->GetPlayerActor();
                for (ActorPtr actor : App::GetGameContext()->GetActorManager()->GetActors())
                {
                    bool is_player_actor = player_actor != nullptr && actor->getInstanceId() == player_actor->getInstanceId();
                    actor->ar_arcade_controls = is_player_actor && App::io_arcade_controls->getBool();
                    actor->ar_hydro_speed_coupling_enabled = is_player_actor && App::io_hydro_coupling->getBool();
                }
            }

            // Process input events
            OgreProfileBegin("Input processing");

            App::GetInputEngine()->Capture();
            App::GetInputEngine()->updateKeyBounces(dt);

            if (!App::GetGuiManager()->GameControls.IsInteractiveKeyBindingActive())
            {
                if (!App::GetGuiManager()->MainSelector.IsVisible() && !App::GetGuiManager()->MultiplayerSelector.IsVisible() &&
                    !App::GetGuiManager()->GameSettings.IsVisible() && !App::GetGuiManager()->GameControls.IsVisible() &&
                    !App::GetGuiManager()->GameAbout.IsVisible() && !App::GetGuiManager()->RepositorySelector.IsVisible())
                {
                    App::GetGameContext()->HandleSavegameHotkeys();
                }
                App::GetGameContext()->UpdateGlobalInputEvents();
                App::GetGuiManager()->UpdateInputEvents(dt);

                if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
                {
                    if (App::sim_state->getEnum<SimState>() == SimState::EDITOR_MODE)
                    {
                        App::GetGameContext()->UpdateSkyInputEvents(dt);
                        App::GetGameContext()->GetTerrain()->GetTerrainEditor()->UpdateInputEvents(dt);
                    }
                    else
                    {
                        App::GetGameContext()->GetCharacterFactory()->Update(dt); // Character MUST be updated before CameraManager, otherwise camera position is always 1 frame behind the character position, causing stuttering.
                    }
                    App::GetCameraManager()->UpdateInputEvents(dt);
                    App::GetOverlayWrapper()->update(dt);
                    App::GetGameContext()->GetRepairMode().UpdateInputEvents(dt);
                    App::GetGameContext()->GetActorManager()->UpdateInputEvents(dt);
                    if (App::sim_state->getEnum<SimState>() == SimState::RUNNING)
                    {
                        if (App::GetCameraManager()->GetCurrentBehavior() != CameraManager::CAMERA_BEHAVIOR_FREE)
                        {
                            App::GetGameContext()->UpdateSimInputEvents(dt);
                        }

                        App::GetGameContext()->UpdateSkyInputEvents(dt);
                        for (ActorPtr actor : App::GetGameContext()->GetActorManager()->GetActors())
                        {
                            if (actor->ar_state != ActorState::NETWORKED_OK)
                            {
                                App::GetGameContext()->UpdateCommonInputEvents(dt, actor);
                                if (actor->ar_state != ActorState::LOCAL_REPLAY)
                                {
                                    if (actor->ar_driveable == TRUCK)
                                    {
                                        App::GetGameContext()->UpdateTruckInputEvents(dt, actor);
                                    }
                                    if (actor->ar_driveable == AIRPLANE)
                                    {
                                        App::GetGameContext()->UpdateAirplaneInputEvents(dt, actor);
                                    }
                                    if (actor->ar_driveable == BOAT)
                                    {
                                        App::GetGameContext()->UpdateBoatInputEvents(dt, actor);
                                    }
                                }

                                actor->UpdatePropAnimInputEvents();
                                for (ActorPtr linked_actor : actor->ar_linked_actors)
                                {
                                    linked_actor->UpdatePropAnimInputEvents();
                                }
                            }
                        }
                    }
                } // app state SIMULATION
            } // interactive key binding mode

            OgreProfileEnd("Input processing");

            // Update OutGauge device
            if (App::io_outgauge_mode->getInt() > 0)
            {
                OgreProfile("OutGauge");
                App::GetOutGauge()->Update(dt, App::GetGameContext()->GetPlayerActor());
            }

            // Early GUI updates which require halted physics
            App::GetGuiManager()->NewImGuiFrame(dt);
            if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
            {
                OgreProfile("Scene and GUI");
                App::GetGuiManager()->DrawSimulationGui(dt);
                for (ActorPtr& actor : App::GetGameContext()->GetActorManager()->GetActors())
                {
                    actor->GetGfxActor()->UpdateDebugView();
                }
                if (App::GetGameContext()->GetPlayerActor())
                {
                    App::GetGuiManager()->VehicleInfoTPanel.UpdateStats(dt, App::GetGameContext()->GetPlayerActor());
                    if (App::GetGuiManager()->FrictionSettings.IsVisible())
                    {
                        App::GetGuiManager()->FrictionSettings.setActiveCol(App::GetGameContext()->GetPlayerActor()->ar_last_fuzzy_ground_model);
                    }
                }
            }

#ifdef USE_MUMBLE
            if (App::GetMumble())
            {
                OgreProfile("Mumble");
                App::GetMumble()->Update(); // 3d voice over network
            }
#endif // USE_MUMBLE

#ifdef USE_OPENAL
            OgreProfileBegin("3D audio");
            App::GetSoundScriptManager()->update(dt); // update 3d audio listener position
            OgreProfileEnd("3D audio");
#endif // USE_OPENAL

#ifdef USE_ANGELSCRIPT
            OgreProfileBegin("Scripting");
            App::GetScriptEngine()->framestep(dt);
            OgreProfileEnd("Scripting");
#endif // USE_ANGELSCRIPT

            if (App::io_ffb_enabled->getBool() &&
                App::sim_state->getEnum<SimState>() == SimState::RUNNING)
            {
                OgreProfile("Force Feedback");
                App::GetAppContext()->GetForceFeedback().Update();
            }

            OgreProfileBegin("Simulation");
            if (App::sim_state->getEnum<SimState>() == SimState::RUNNING)
            {
                App::GetGameContext()->GetSceneMouse().UpdateSimulation();
            }

            // Create snapshot of simulation state for Gfx/GUI updates
            if (App::sim_state->getEnum<SimState>() == SimState::RUNNING ||   // Obviously
                App::sim_state->getEnum<SimState>() == SimState::PAUSED ||    // Avoid dangling (DISPOSED) pointers in simbuffer
                App::sim_state->getEnum<SimState>() == SimState::EDITOR_MODE) // Needed for character movement
            {
                App::GetGfxScene()->BufferSimulationData();
            }

            // Calculate elapsed simulation time (taking simulation speed and pause into account)
            float dt_sim = 0.f;
            if (App::sim_state->getEnum<SimState>() == SimState::RUNNING && !App::GetGameContext()->GetActorManager()->IsSimulationPaused())
            {
                dt_sim = dt * App::GetGameContext()->GetActorManager()->GetSimulationSpeed();
            }

            // Advance simulation
            if (App::sim_state->getEnum<SimState>() == SimState::RUNNING)
            {
                if (App::GetGameContext()->GetTerrain()->getWater())
                {
                    App::GetGameContext()->GetTerrain()->getWater()->FrameStepWaveField(dt_sim);
                }
                App::GetGameContext()->UpdateActors(); // *** Start new physics tasks. No reading from Actor N/B beyond this point.
            }
            OgreProfileEnd("Simulation");

            // Scene and GUI updates
            OgreProfileBegin("Scene and GUI"); // Adds up to existing profile
            if (App::app_state->getEnum<AppState>() == AppState::MAIN_MENU)
            {
                App::GetGuiManager()->DrawMainMenuGui();
            }
            else if (App::app_state->getEnum<AppState>() == AppState::SIMULATION)
            {
                App::GetGfxScene()->UpdateScene(dt_sim); // Draws GUI as well
            }
            OgreProfileEnd("Scene and GUI");

            OgreProfileEnd("RoR Main Loop");

            // Render!
            Ogre::RenderWindow* render_window = RoR::App::GetAppContext()->GetRenderWindow();
            if (render_window->isClosed())
            {
                App::GetGameContext()->PushMessage(Message(MSG_APP_SHUTDOWN_REQUESTED));
            }
            else
            {
                try
                {
                    App::GetAppContext()->GetOgreRoot()->renderOneFrame();
                    if (!render_window->isActive() && render_window->isVisible())
                    {
                        render_window->update(); // update even when in background !
                    }
                }
                catch (...)
                {
                    // e.g. a shader that fails to compile on this GPU
                    // instead of just crashing, we log it so we get something useful
                    HandleGenericException("Main: rendering a frame");
                    App::GetGameContext()->PushMessage(Message(MSG_APP_SHUTDOWN_REQUESTED));
                }
            } // Render block

            App::GetGuiManager()->ApplyGuiCaptureKeyboard();

            App::GetGuiManager()->UpdateMouseCursorVisibility();

        } // End of main rendering/input loop

#ifndef _DEBUG
    }
    catch (Ogre::Exception& e)
    {
        LOG(e.getFullDescription());
        ErrorUtils::ShowError(_L("An exception has occured!"), e.getFullDescription());
    }
    catch (std::runtime_error& e)
    {
        LOG(e.what());
        ErrorUtils::ShowError(_L("An exception (std::runtime_error) has occured!"), e.what());
    }
#endif

    return 0;
}

#if OGRE_PLATFORM == OGRE_PLATFORM_WIN32
INT WINAPI WinMain( HINSTANCE hInst, HINSTANCE, LPSTR strCmdLine, INT )
{
    return main(__argc, __argv);
}
#endif

#ifdef __cplusplus
}
#endif
