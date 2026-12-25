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

/// @file CgSamplerLayout.h
/// @brief Texture slot layout of the Cg programs in mod materials, which OGRE 14 can't run.
///
/// A Cg shader takes its textures by slot. 'uniform sampler2D speculartex : register(s1)' reads the pass's
/// 2nd texture unit, whatever that unit is called. Reading the entry function of the mod's own .cg file tells
/// which unit is the color, the highlight mask, the damage texture or the environment map, so rescued
/// materials (RTSSManager::RescueMaterial) get the right textures without guessing from unit names.
///
/// OGRE drops 'entry_point' for programs of a language it doesn't have (its NullProgram ignores every
/// parameter), so CollectPrograms() records it while the script is parsed.

#pragma once

#include <OgreGpuProgram.h>
#include <OgreScriptCompiler.h>

#include <string>
#include <vector>

namespace RoR {
namespace CgSamplerLayout {

/// @addtogroup Gfx
/// @{

enum class SamplerRole
{
    UNKNOWN,
    DIFFUSE,  //!< Color texture ('diffusetex', 'diffuseTex')
    SPECULAR, //!< Highlight/reflection mask ('speculartex', 'specularTex')
    DAMAGE,   //!< Color when damaged ('diffusedmgtex')
    ENV,      //!< Environment cube map ('cubeMap', 'envMapTex')
};

struct Sampler
{
    std::string name;
    int unit = -1;     //!< Texture unit index in the pass
    bool cube = false;
    SamplerRole role = SamplerRole::UNKNOWN;
};

struct ProgramInfo
{
    std::string source;              //!< Cg file
    std::string entry;               //!< Entry function
    std::vector<Sampler> samplers;
    bool reads_vertex_color = false; //!< The entry function takes a COLOR input, the damage/wetness flags of flexbodies
    std::string layout_from;         //!< Where the layout comes from (for the log), empty if unknown
    bool parsed = false;             //!< The source was read, done on first use
};

/// Records source and entry point of every Cg program, call it from ScriptCompilerListener::postConversion
void CollectPrograms(const Ogre::AbstractNodeList& nodes, const std::string& group);

/// Program info with the texture layout, nullptr if the program isn't a recorded Cg program
const ProgramInfo* FindProgram(const Ogre::GpuProgramPtr& program);

/// Sampler parameters of the entry function, units from 'register(sN)', 'TEXUNITn' or declaration order
bool ParseEntrySamplers(const std::string& cg_source, const std::string& entry, std::vector<Sampler>& samplers,
    bool& reads_vertex_color, std::string& error);

/// @} // addtogroup Gfx

} // namespace CgSamplerLayout
} // namespace RoR
