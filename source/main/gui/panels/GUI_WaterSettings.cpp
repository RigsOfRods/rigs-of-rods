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
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Rigs of Rods. If not, see <http://www.gnu.org/licenses/>.
*/

#include <string>
#include "GUI_WaterSettings.h"

#include "Application.h"
#include "GameContext.h"
#include "GUIManager.h"
#include "GUIUtils.h"
#include "HydraxWater.h"
#include "Language.h"
#include "SkyXManager.h"
#include "Terrain.h"

#include "Hydrax.h"
#include "Perlin.h"

namespace HX = Hydrax;

using namespace RoR;
using namespace GUI;

namespace {

/// Disables and dims all widgets between BeginGreyed() and EndGreyed() (call both with the same value).
void BeginGreyed(bool is_greyed)
{
    if (is_greyed)
    {
        ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.5f);
    }
}

void EndGreyed(bool is_greyed)
{
    if (is_greyed)
    {
        ImGui::PopStyleVar();
        ImGui::PopItemFlag();
    }
}

} // anonymous namespace

void WaterControlsPanel::Draw()
{
    ImGui::SetNextWindowPosCenter(ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 34.f, ImGui::GetFontSize() * 30.f), ImGuiCond_FirstUseEver);
    bool keep_open = true;
    ImGui::Begin(_LC("WaterSettings", "Water settings"), &keep_open, ImGuiWindowFlags_NoCollapse);
    ImGui::PushItemWidth(ImGui::GetFontSize() * 12.5f);

    // --- Which water is active? ---
    const TerrainPtr& terrain = App::GetGameContext()->GetTerrain();
    Wavefield* wavefield = (terrain != nullptr) ? terrain->getWater() : nullptr;
    HydraxWater* hx_water = (terrain != nullptr) ? terrain->getHydraxManager() : nullptr;
    HX::Hydrax* hx = (hx_water != nullptr) ? hx_water->GetHydrax() : nullptr;
    const bool is_hydrax_active = (hx != nullptr) && hx->isCreated();
    const bool is_standard_active = (terrain != nullptr) && !is_hydrax_active && (terrain->getGfxWater() != nullptr);

    std::string active_name = _LC("WaterSettings", "None");
    if (terrain == nullptr)
    {
        active_name = _LC("WaterSettings", "none (no map loaded)");
    }
    else if (is_hydrax_active)
    {
        active_name = "Hydrax";
    }
    else if (is_standard_active)
    {
        active_name = ToLocalizedString(App::gfx_water_mode->getEnum<GfxWaterMode>());
    }
    ImGui::Text("%s", _LC("WaterSettings", "Active water:"));
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.5f, 0.8f, 1.f, 1.f), "%s", active_name.c_str());
    if (is_hydrax_active)
    {
        ImGui::SameLine();
        if (ImGui::Button(_LC("WaterSettings", "Reset Hydrax to map values")))
        {
            hx_water->ResetToMapDefaults();
            m_are_components_valid = false;
            m_is_grid_complexity_valid = false;
        }
    }
    ImGui::Separator();

    HX::Module::ProjectedGrid* grid = is_hydrax_active ? hx_water->GetProjectedGrid() : nullptr;
    HX::Noise::Perlin* perlin = (grid != nullptr) ? hx_water->GetPerlinNoise() : nullptr;

    // --- Shared controls (Hydrax and standard water) ---
    const bool can_level = (wavefield != nullptr) && (is_hydrax_active || is_standard_active);
    BeginGreyed(!can_level);
    {
        float level = can_level ? wavefield->GetStaticWaterHeight() : 0.f;
        if (ImGui::DragFloat(_LC("WaterSettings", "Water level (m):"), &level, 0.1f, -500.f, 5000.f, "%.2f") && can_level)
        {
            wavefield->SetStaticWaterHeight(level);
        }
    }
    EndGreyed(!can_level);

    // Wave height: Hydrax = visual wave strength, standard water = wave field height.
    const bool has_standard_waves = is_standard_active && (wavefield != nullptr) && App::gfx_water_waves->getBool()
        && (App::mp_state->getEnum<MpState>() != MpState::CONNECTED);
    const bool has_hydrax_waves = (grid != nullptr);

    BeginGreyed(!is_standard_active);
    {
        DrawGCheckbox(App::gfx_water_waves, _LC("WaterSettings", "Waves enabled"));
    }
    EndGreyed(!is_standard_active);

    BeginGreyed(!(has_standard_waves || has_hydrax_waves));
    {
        float wave_height = 0.f;
        if (has_hydrax_waves)
        {
            wave_height = grid->getOptions().Strength;
        }
        else if (has_standard_waves)
        {
            wave_height = wavefield->GetWavesHeight();
        }
        const float wave_max = has_hydrax_waves ? 10.f : 4.f;
        if (ImGui::SliderFloat(_LC("WaterSettings", "Wave height:"), &wave_height, 0.f, wave_max, "%.2f"))
        {
            if (has_hydrax_waves)
            {
                HX::Module::ProjectedGrid::Options go = grid->getOptions();
                go.Strength = wave_height;
                grid->setOptions(go);
            }
            else if (has_standard_waves)
            {
                wavefield->SetWavesHeight(wave_height);
            }
        }
    }
    EndGreyed(!(has_standard_waves || has_hydrax_waves));

    // --- Hydrax: appearance ---
    if (ImGui::CollapsingHeader(_LC("WaterSettings", "Appearance"), ImGuiTreeNodeFlags_DefaultOpen))
    {
        if (!is_hydrax_active)
        {
            ImGui::TextDisabled("%s", _LC("WaterSettings", "(Hydrax only)"));
        }
        BeginGreyed(!is_hydrax_active);
        {
            float transparency = is_hydrax_active ? hx->getGlobalTransparency() : 0.f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Global transparency:"), &transparency, 0.f, 1.f) && is_hydrax_active)
            {
                hx->setGlobalTransparency(transparency);
            }

            float distortion = is_hydrax_active ? hx->getNormalDistortion() : 0.075f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Normal distortion:"), &distortion, 0.f, 0.3f, "%.3f") && is_hydrax_active)
            {
                hx->setNormalDistortion(distortion);
            }

            const Ogre::Vector3 wc = is_hydrax_active ? hx->getWaterColor() : Ogre::Vector3(0.089f, 0.204f, 0.239f);
            float color[3] = { wc.x, wc.y, wc.z };
            if (ImGui::ColorEdit3(_LC("WaterSettings", "Water color:"), color) && is_hydrax_active)
            {
                hx->setWaterColor(Ogre::Vector3(color[0], color[1], color[2]));
                // SkyX recomputes the water color from the time of day every frame, unless told to keep this one
                SkyXManager* skyx_mgr = terrain->getSkyXManager();
                if (skyx_mgr != nullptr)
                {
                    skyx_mgr->SetWaterColorOverride(Ogre::Vector3(color[0], color[1], color[2]));
                }
            }

            float planes_error = is_hydrax_active ? hx->getPlanesError() : 10.5f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Planes error:"), &planes_error, 0.f, 12.f, "%.1f") && is_hydrax_active)
            {
                hx->setPlanesError(planes_error);
            }

            bool is_wireframe = is_hydrax_active && (hx->getPolygonMode() == Ogre::PM_WIREFRAME);
            if (ImGui::Checkbox(_LC("WaterSettings", "Wireframe"), &is_wireframe) && is_hydrax_active)
            {
                hx->setPolygonMode(is_wireframe ? Ogre::PM_WIREFRAME : Ogre::PM_SOLID);
            }

            // Same setting as in Settings > Graphics
            DrawGCheckbox(App::gfx_water_multithread, _LC("WaterSettings", "Hydrax multithreading"));
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", _LC("WaterSettings", "Computes the wave heights on several CPU cores. Turn off if it slows down scenes with many vehicles."));
            }
        }
        EndGreyed(!is_hydrax_active);
    }

    // --- Hydrax: foam ---
    const bool is_foam_on = is_hydrax_active && hx->isComponent(HX::HYDRAX_COMPONENT_FOAM);
    if (ImGui::CollapsingHeader(_LC("WaterSettings", "Foam")))
    {
        if (!is_foam_on)
        {
            ImGui::TextDisabled("%s", is_hydrax_active ? _LC("WaterSettings", "(component disabled in config)") : _LC("WaterSettings", "(Hydrax only)"));
        }
        BeginGreyed(!is_foam_on);
        {
            float scale = is_foam_on ? hx->getFoamScale() : 0.1f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Foam scale:"), &scale, 0.f, 1.f, "%.3f") && is_foam_on)
            {
                hx->setFoamScale(scale);
            }

            float start = is_foam_on ? hx->getFoamStart() : 0.f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Foam start:"), &start, 0.f, 1.f, "%.3f") && is_foam_on)
            {
                hx->setFoamStart(start);
            }

            float transp = is_foam_on ? hx->getFoamTransparency() : 1.f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Foam transparency:"), &transp, 0.f, 1.f, "%.3f") && is_foam_on)
            {
                hx->setFoamTransparency(transp);
            }

            float max_dist = is_foam_on ? hx->getFoamMaxDistance() : 7.5e6f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Foam max distance:"), &max_dist, 0.f, 2.0e7f, "%.0f", 4.f) && is_foam_on)
            {
                hx->setFoamMaxDistance(max_dist);
            }
        }
        EndGreyed(!is_foam_on);
    }

    // --- Hydrax: depth, shore, caustics ---
    const bool is_depth_on = is_hydrax_active && hx->isComponent(HX::HYDRAX_COMPONENT_DEPTH);
    const bool is_smooth_on = is_hydrax_active && hx->isComponent(HX::HYDRAX_COMPONENT_SMOOTH);
    const bool is_caustics_on = is_hydrax_active && hx->isComponent(HX::HYDRAX_COMPONENT_CAUSTICS);
    if (ImGui::CollapsingHeader(_LC("WaterSettings", "Depth, shore and caustics")))
    {
        if (!is_hydrax_active)
        {
            ImGui::TextDisabled("%s", _LC("WaterSettings", "(Hydrax only)"));
        }

        // Paged vegetation (grass, bushes, trees) is kept out of the depth map by default, it only distorts the water depth there
        BeginGreyed(!is_hydrax_active);
        {
            const Ogre::uint32 veg_bit = static_cast<Ogre::uint32>(DEPTHMAP_VEGETATION);
            const Ogre::uint32 depth_mask = is_hydrax_active ? hx->getDepthVisibilityMask() : 0u;
            bool is_veg_in_depth = (depth_mask & veg_bit) != 0;
            if (ImGui::Checkbox(_LC("WaterSettings", "Vegetation in depth map"), &is_veg_in_depth) && is_hydrax_active)
            {
                hx->setDepthVisibilityMask(is_veg_in_depth ? (depth_mask | veg_bit) : (depth_mask & ~veg_bit));
            }
        }
        EndGreyed(!is_hydrax_active);

        BeginGreyed(!is_depth_on);
        {
            float depth_limit = is_depth_on ? hx->getDepthLimit() : 70.f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Depth limit:"), &depth_limit, 1.f, 200.f, "%.1f") && is_depth_on)
            {
                hx->setDepthLimit(depth_limit);
            }

            float dist_limit = is_depth_on ? hx->getDistLimit() : 90.f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Distance limit:"), &dist_limit, 1.f, 300.f, "%.1f") && is_depth_on)
            {
                hx->setDistLimit(dist_limit);
            }
        }
        EndGreyed(!is_depth_on);

        BeginGreyed(!is_smooth_on);
        {
            float power = is_smooth_on ? hx->getSmoothPower() : 5.f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Smooth power:"), &power, 0.f, 20.f, "%.2f") && is_smooth_on)
            {
                hx->setSmoothPower(power);
            }
        }
        EndGreyed(!is_smooth_on);

        BeginGreyed(!is_caustics_on);
        {
            float scale = is_caustics_on ? hx->getCausticsScale() : 8.5f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Caustics scale:"), &scale, 0.f, 20.f, "%.2f") && is_caustics_on)
            {
                hx->setCausticsScale(scale);
            }

            float power = is_caustics_on ? hx->getCausticsPower() : 5.5f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Caustics power:"), &power, 0.f, 20.f, "%.2f") && is_caustics_on)
            {
                hx->setCausticsPower(power);
            }

            float end = is_caustics_on ? hx->getCausticsEnd() : 0.7f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Caustics end:"), &end, 0.f, 1.f, "%.2f") && is_caustics_on)
            {
                hx->setCausticsEnd(end);
            }
        }
        EndGreyed(!is_caustics_on);
    }

    // --- Hydrax: components. Sun reflection and god rays are usually switched off in the map's Hydrax config ---
    if (ImGui::CollapsingHeader(_LC("WaterSettings", "Components")))
    {
        if (!is_hydrax_active)
        {
            ImGui::TextDisabled("%s", _LC("WaterSettings", "(Hydrax only)"));
        }
        if (is_hydrax_active && !m_are_components_valid)
        {
            m_components = static_cast<int>(hx->getComponents());
            m_are_components_valid = true;
        }
        BeginGreyed(!is_hydrax_active);
        {
            struct { const char* name; HX::HydraxComponent bit; } const comps[] = {
                { "Sun reflection", HX::HYDRAX_COMPONENT_SUN },
                { "Foam", HX::HYDRAX_COMPONENT_FOAM },
                { "Depth", HX::HYDRAX_COMPONENT_DEPTH },
                { "Smooth shore", HX::HYDRAX_COMPONENT_SMOOTH },
                { "Caustics", HX::HYDRAX_COMPONENT_CAUSTICS },
                { "Underwater", HX::HYDRAX_COMPONENT_UNDERWATER },
                { "Underwater reflections", HX::HYDRAX_COMPONENT_UNDERWATER_REFLECTIONS },
                { "God rays", HX::HYDRAX_COMPONENT_UNDERWATER_GODRAYS },
            };
            for (const auto& c : comps)
            {
                bool is_on = (m_components & c.bit) != 0;
                // '##comp' keeps the ID unique: the 'Foam' header above uses the same label and would swallow the clicks
                const std::string label = std::string(c.name) + "##comp";
                if (ImGui::Checkbox(label.c_str(), &is_on))
                {
                    m_components = is_on ? (m_components | c.bit) : (m_components & ~c.bit);
                }
            }
            ImGui::TextDisabled("%s", _LC("WaterSettings", "Smooth/Caustics need Depth, God rays need Depth, Underwater and Sun."));
            if (ImGui::Button(_LC("WaterSettings", "Apply components (rebuilds the water shaders)")) && is_hydrax_active)
            {
                hx_water->ApplyComponents(static_cast<HX::HydraxComponent>(m_components));
                m_components = static_cast<int>(hx->getComponents()); // dependencies may have switched some off
            }
        }
        EndGreyed(!is_hydrax_active);
    }

    // --- Hydrax: sun reflection and god rays (components off by default, broken with OpenGL) ---
    const bool is_sun_on = is_hydrax_active && hx->isComponent(HX::HYDRAX_COMPONENT_SUN);
    const bool is_rays_on = is_hydrax_active && hx->isComponent(HX::HYDRAX_COMPONENT_UNDERWATER_GODRAYS);
    if (ImGui::CollapsingHeader(_LC("WaterSettings", "Sun reflection and god rays")))
    {
        if (!is_hydrax_active)
        {
            ImGui::TextDisabled("%s", _LC("WaterSettings", "(Hydrax only)"));
        }
        BeginGreyed(!is_sun_on);
        {
            float strength = is_sun_on ? hx->getSunStrength() : 1.75f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Sun strength:"), &strength, 0.f, 10.f, "%.2f") && is_sun_on)
            {
                hx->setSunStrength(strength);
            }

            float area = is_sun_on ? hx->getSunArea() : 150.f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "Sun area:"), &area, 1.f, 1000.f, "%.0f", 3.f) && is_sun_on)
            {
                hx->setSunArea(area);
            }

            const Ogre::Vector3 sc = is_sun_on ? hx->getSunColor() : Ogre::Vector3(1.f, 0.9f, 0.6f);
            float sun_color[3] = { sc.x, sc.y, sc.z };
            if (ImGui::ColorEdit3(_LC("WaterSettings", "Sun color:"), sun_color) && is_sun_on)
            {
                hx->setSunColor(Ogre::Vector3(sun_color[0], sun_color[1], sun_color[2]));
            }
        }
        EndGreyed(!is_sun_on);

        BeginGreyed(!is_rays_on);
        {
            const Ogre::Vector3 ev = is_rays_on ? hx->getGodRaysExposure() : Ogre::Vector3(0.76f, 2.46f, 2.29f);
            float exposure[3] = { ev.x, ev.y, ev.z };
            if (ImGui::SliderFloat3(_LC("WaterSettings", "God rays exposure:"), exposure, 0.f, 5.f, "%.2f") && is_rays_on)
            {
                hx->setGodRaysExposure(Ogre::Vector3(exposure[0], exposure[1], exposure[2]));
            }

            float intensity = is_rays_on ? hx->getGodRaysIntensity() : 0.015f;
            if (ImGui::SliderFloat(_LC("WaterSettings", "God rays intensity:"), &intensity, 0.f, 0.1f, "%.4f") && is_rays_on)
            {
                hx->setGodRaysIntensity(intensity);
            }
        }
        EndGreyed(!is_rays_on);
    }

    // --- Hydrax: wave shape (projected grid + Perlin noise, as created by RoR) ---
    if (ImGui::CollapsingHeader(_LC("WaterSettings", "Wave shape")))
    {
        if (grid == nullptr)
        {
            ImGui::TextDisabled("%s", is_hydrax_active ? _LC("WaterSettings", "(unsupported water module)") : _LC("WaterSettings", "(Hydrax only)"));
        }
        BeginGreyed(grid == nullptr);
        {
            HX::Module::ProjectedGrid::Options go;
            if (grid != nullptr)
            {
                go = grid->getOptions();
            }
            bool is_grid_dirty = false;
            is_grid_dirty |= ImGui::Checkbox(_LC("WaterSettings", "Choppy waves"), &go.ChoppyWaves);
            is_grid_dirty |= ImGui::SliderFloat(_LC("WaterSettings", "Choppy strength:"), &go.ChoppyStrength, 0.f, 2.f, "%.3f");
            is_grid_dirty |= ImGui::Checkbox(_LC("WaterSettings", "Smooth geometry"), &go.Smooth);
            if (is_grid_dirty && grid != nullptr)
            {
                grid->setOptions(go);
            }

            // Complexity rebuilds the grid -> edit field + button
            if (grid != nullptr && !m_is_grid_complexity_valid)
            {
                m_grid_complexity = grid->getOptions().Complexity;
                m_is_grid_complexity_valid = true;
            }
            ImGui::SliderInt(_LC("WaterSettings", "Grid complexity:"), &m_grid_complexity, 50, 400);
            if (ImGui::Button(_LC("WaterSettings", "Apply complexity (rebuilds grid)")) && grid != nullptr)
            {
                go = grid->getOptions();
                go.Complexity = m_grid_complexity;
                grid->setOptions(go);
            }
        }
        EndGreyed(grid == nullptr);

        BeginGreyed(perlin == nullptr);
        {
            HX::Noise::Perlin::Options po;
            if (perlin != nullptr)
            {
                po = perlin->getOptions();
            }
            bool is_noise_dirty = false;
            is_noise_dirty |= ImGui::SliderFloat(_LC("WaterSettings", "Wave scale:"), &po.Scale, 0.05f, 2.f, "%.3f");
            is_noise_dirty |= ImGui::SliderFloat(_LC("WaterSettings", "Falloff:"), &po.Falloff, 0.1f, 0.9f, "%.2f");
            is_noise_dirty |= ImGui::SliderFloat(_LC("WaterSettings", "Animation speed:"), &po.Animspeed, 0.f, 5.f, "%.2f");
            is_noise_dirty |= ImGui::SliderFloat(_LC("WaterSettings", "Time multiplier:"), &po.Timemulti, 0.f, 5.f, "%.2f");
            if (is_noise_dirty && perlin != nullptr)
            {
                perlin->setOptions(po);
            }
        }
        EndGreyed(perlin == nullptr);
    }

    ImGui::PopItemWidth();

    m_is_hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
    App::GetGuiManager()->RequestGuiCaptureKeyboard(m_is_hovered);

    ImGui::End();

    if (!keep_open)
    {
        this->SetVisible(false);
    }
}
