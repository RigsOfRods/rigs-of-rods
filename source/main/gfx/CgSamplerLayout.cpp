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

#include "CgSamplerLayout.h"

#include <OgreResourceGroupManager.h>
#include <OgreStringConverter.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <stdexcept>

using namespace RoR;
using namespace RoR::CgSamplerLayout;

namespace {

// Group + program name
std::map<std::pair<std::string, std::string>, ProgramInfo> g_programs;

struct KnownLayout
{
    const char* entry;
    bool reads_vertex_color;
    std::vector<std::pair<const char*, bool>> samplers; // Name and cube, units in order
};

// Used when the source can't be read, the entry points of nicemetal.cg, SpecmapShader.cg and AurigaMatPaint.cg
const KnownLayout KNOWN_LAYOUTS[] =
{
    { "main_nicemetal_fp",               true,  {{"diffusetex", false}, {"speculartex", false}, {"diffusedmgtex", false}} },
    { "main_nicemetal_transp_fp",        true,  {{"diffusetex", false}, {"speculartex", false}, {"diffusedmgtex", false}} },
    { "main_nicemetal_fp_nodmg",         true,  {{"diffusetex", false}, {"speculartex", false}} },
    { "main_nicemetal_transp_fp_nodmg",  true,  {{"diffusetex", false}, {"speculartex", false}} },
    { "reflect_nicemetal_fp",            true,  {{"speculartex", false}, {"cubeMap", true}} },
    { "reflect_nicemetal_nocolor_fp",    false, {{"speculartex", false}, {"cubeMap", true}} },
    { "main_simplemetal_fp",             false, {{"diffusetex", false}, {"speculartex", false}} },
    { "main_simplemetal_transp_fp",      false, {{"diffusetex", false}, {"speculartex", false}} },
    { "main_specmap_fp",                 false, {{"diffusetex", false}, {"speculartex", false}} },
    { "main_AurigaMatPaint_FP",          false, {{"diffuseTex", false}, {"specularTex", false}, {"envMapTex", true}} },
};

// RoR's own programs are 'null' stubs now (resources/actor_materials/nicemetal.program), these were their entry points
const std::pair<const char*, const char*> ROR_NICEMETAL_STUBS[] =
{
    { "NiceMetal_PS",                 "main_nicemetal_fp" },
    { "NiceMetal_transp_PS",          "main_nicemetal_transp_fp" },
    { "NiceMetal_PS_nodmg",           "main_nicemetal_fp_nodmg" },
    { "NiceMetal_transp_PS_nodmg",    "main_nicemetal_fp_nodmg" }, // Not a typo, the old program pointed to the opaque one
    { "NiceMetal_Reflect_PS",         "reflect_nicemetal_fp" },
    { "NiceMetal_Reflect_nocolor_PS", "reflect_nicemetal_nocolor_fp" },
    { "SimpleMetal_PS",               "main_simplemetal_fp" },
    { "SimpleMetal_transp_PS",        "main_simplemetal_transp_fp" },
};

bool IsIdChar(char c) { return std::isalnum((unsigned char)c) || c == '_'; }

SamplerRole RoleOf(const Sampler& s)
{
    if (s.cube)
        return SamplerRole::ENV;
    std::string name = s.name;
    Ogre::StringUtil::toLowerCase(name);
    if (name.find("dmg") != std::string::npos || name.find("damage") != std::string::npos)
        return SamplerRole::DAMAGE;
    if (name.find("spec") != std::string::npos)
        return SamplerRole::SPECULAR;
    if (name.find("diff") != std::string::npos || name.find("albedo") != std::string::npos || name.find("base") != std::string::npos)
        return SamplerRole::DIFFUSE;
    return SamplerRole::UNKNOWN;
}

// Blanks out comments so offsets stay the same
std::string StripComments(const std::string& src)
{
    std::string out = src;
    for (size_t i = 0; i + 1 < out.size(); ++i)
    {
        if (out[i] == '/' && out[i + 1] == '/')
        {
            while (i < out.size() && out[i] != '\n')
                out[i++] = ' ';
        }
        else if (out[i] == '/' && out[i + 1] == '*')
        {
            out[i++] = ' ';
            out[i++] = ' ';
            while (i < out.size() && !(out[i] == '*' && i + 1 < out.size() && out[i + 1] == '/'))
            {
                if (out[i] != '\n')
                    out[i] = ' ';
                ++i;
            }
            if (i + 1 < out.size())
            {
                out[i] = ' ';
                out[i + 1] = ' ';
            }
        }
    }
    return out;
}

// Index of the bracket closing the one at `open`, npos if none
size_t MatchBracket(const std::string& s, size_t open, char opening, char closing)
{
    int depth = 0;
    for (size_t i = open; i < s.size(); ++i)
    {
        if (s[i] == opening)
            depth++;
        else if (s[i] == closing && --depth == 0)
            return i;
    }
    return std::string::npos;
}

std::vector<std::string> Words(const std::string& s)
{
    std::vector<std::string> words;
    size_t i = 0;
    while (i < s.size())
    {
        if (IsIdChar(s[i]))
        {
            size_t b = i;
            while (i < s.size() && IsIdChar(s[i]))
                ++i;
            words.push_back(s.substr(b, i - b));
        }
        else
        {
            ++i;
        }
    }
    return words;
}

bool ParseSamplerParam(const std::string& param, Sampler& sampler)
{
    const size_t colon = param.find(':');
    const std::vector<std::string> decl = Words(param.substr(0, colon));
    for (size_t i = 0; i + 1 < decl.size(); ++i)
    {
        std::string type = decl[i];
        Ogre::StringUtil::toLowerCase(type);
        if (type.compare(0, 7, "sampler") != 0)
            continue;
        sampler.name = decl[i + 1];
        sampler.cube = (type == "samplercube");
        sampler.unit = -1;
        if (colon != std::string::npos)
        {
            std::string binding;
            for (char c : param.substr(colon + 1))
            {
                if (!std::isspace((unsigned char)c))
                    binding += (char)std::tolower((unsigned char)c);
            }
            if (binding.compare(0, 10, "register(s") == 0)
                sampler.unit = Ogre::StringConverter::parseInt(binding.substr(10), -1);
            else if (binding.compare(0, 7, "texunit") == 0)
                sampler.unit = Ogre::StringConverter::parseInt(binding.substr(7), -1);
        }
        return true;
    }
    return false;
}

// Name of an input parameter with the COLOR or COLOR0 semantic, like 'float4 incol : COLOR', empty if it's another one
std::string VertexColorParam(const std::string& param)
{
    const size_t colon = param.find(':');
    if (colon == std::string::npos)
        return "";
    const std::vector<std::string> decl = Words(param.substr(0, colon));
    for (const std::string& word : decl)
    {
        if (word == "out" || word == "uniform")
            return "";
    }
    const std::vector<std::string> semantic = Words(param.substr(colon + 1));
    if (semantic.empty() || decl.empty())
        return "";
    std::string sem = semantic.front();
    Ogre::StringUtil::toUpperCase(sem);
    return (sem == "COLOR" || sem == "COLOR0") ? decl.back() : "";
}

std::string LowerCase(std::string s)
{
    Ogre::StringUtil::toLowerCase(s);
    return s;
}

void ReadLayout(ProgramInfo& info, const std::string& group)
{
    info.parsed = true;
    std::string error;
    try
    {
        if (info.source.empty())
            throw std::runtime_error("no source");
        Ogre::DataStreamPtr stream = Ogre::ResourceGroupManager::getSingleton().openResource(info.source, group);
        if (ParseEntrySamplers(stream->getAsString(), info.entry, info.samplers, info.reads_vertex_color, error))
        {
            info.layout_from = info.source;
            return;
        }
    }
    catch (std::exception& e)
    {
        error = e.what();
    }

    info.samplers.clear();
    for (const KnownLayout& known : KNOWN_LAYOUTS)
    {
        if (LowerCase(known.entry) != LowerCase(info.entry))
            continue;
        for (size_t unit = 0; unit < known.samplers.size(); ++unit)
        {
            Sampler s;
            s.name = known.samplers[unit].first;
            s.cube = known.samplers[unit].second;
            s.unit = (int)unit;
            s.role = RoleOf(s);
            info.samplers.push_back(s);
        }
        info.reads_vertex_color = known.reads_vertex_color;
        info.layout_from = "known entry point";
        return;
    }
}

} // namespace

bool CgSamplerLayout::ParseEntrySamplers(const std::string& cg_source, const std::string& entry, std::vector<Sampler>& samplers,
    bool& reads_vertex_color, std::string& error)
{
    samplers.clear();
    reads_vertex_color = false;
    const std::string src = StripComments(cg_source);

    // Find the definition, `entry (...)` then maybe `: SEMANTIC` and a `{`. Calls and prototypes have no body
    size_t params_begin = std::string::npos, params_end = std::string::npos, body_begin = std::string::npos;
    for (size_t pos = src.find(entry); pos != std::string::npos; pos = src.find(entry, pos + 1))
    {
        if ((pos > 0 && IsIdChar(src[pos - 1])) || (pos + entry.size() < src.size() && IsIdChar(src[pos + entry.size()])))
            continue;
        size_t open = src.find_first_not_of(" \t\r\n", pos + entry.size());
        if (open == std::string::npos || src[open] != '(')
            continue;
        size_t close = MatchBracket(src, open, '(', ')');
        if (close == std::string::npos)
            break;
        size_t after = src.find_first_not_of(" \t\r\n", close + 1);
        if (after != std::string::npos && src[after] == ':')
            after = src.find_first_of("{;", after);
        if (after != std::string::npos && src[after] == '{')
        {
            params_begin = open + 1;
            params_end = close;
            body_begin = after;
            break;
        }
    }
    if (params_begin == std::string::npos)
    {
        error = "entry function '" + entry + "' not found";
        return false;
    }

    // SpecmapShader.cg takes the color but the lines using it are commented out, so check the body too
    const std::vector<std::string> body = Words(src.substr(body_begin, MatchBracket(src, body_begin, '{', '}') - body_begin));

    // Top level commas split the parameters
    int depth = 0;
    size_t start = params_begin;
    for (size_t i = params_begin; i <= params_end; ++i)
    {
        if (i < params_end && src[i] == '(')
            depth++;
        else if (i < params_end && src[i] == ')')
            depth--;
        else if (i == params_end || (src[i] == ',' && depth == 0))
        {
            const std::string param = src.substr(start, i - start);
            Sampler s;
            if (ParseSamplerParam(param, s))
                samplers.push_back(s);
            else if (std::find(body.begin(), body.end(), VertexColorParam(param)) != body.end())
                reads_vertex_color = true;
            start = i + 1;
        }
    }
    if (samplers.empty())
    {
        error = "entry function '" + entry + "' has no sampler parameters";
        return false;
    }

    // Without a binding, Cg gives samplers the free units in declaration order
    std::set<int> taken;
    for (const Sampler& s : samplers)
    {
        if (s.unit >= 0)
            taken.insert(s.unit);
    }
    int next = 0;
    for (Sampler& s : samplers)
    {
        if (s.unit < 0)
        {
            while (taken.count(next))
                ++next;
            s.unit = next;
            taken.insert(next);
        }
        s.role = RoleOf(s);
    }
    return true;
}

void CgSamplerLayout::CollectPrograms(const Ogre::AbstractNodeList& nodes, const std::string& group)
{
    for (const Ogre::AbstractNodePtr& node : nodes)
    {
        if (node->type != Ogre::ANT_OBJECT)
            continue;
        auto* obj = static_cast<Ogre::ObjectAbstractNode*>(node.get());
        if (obj->cls != "fragment_program" || obj->values.empty() || obj->values.front()->type != Ogre::ANT_ATOM)
            continue;
        const std::string& language = static_cast<Ogre::AtomAbstractNode*>(obj->values.front().get())->value;
        if (language == "null")
        {
            for (const auto& stub : ROR_NICEMETAL_STUBS)
            {
                if (obj->name == stub.first)
                {
                    ProgramInfo info;
                    info.entry = stub.second;
                    g_programs.emplace(std::make_pair(group, obj->name), info);
                }
            }
            continue;
        }
        if (language != "cg")
            continue;

        ProgramInfo info;
        info.entry = "main"; // Cg's default
        for (const Ogre::AbstractNodePtr& child : obj->children)
        {
            if (child->type != Ogre::ANT_PROPERTY)
                continue;
            auto* prop = static_cast<Ogre::PropertyAbstractNode*>(child.get());
            if (prop->values.empty() || prop->values.front()->type != Ogre::ANT_ATOM)
                continue;
            const std::string& value = static_cast<Ogre::AtomAbstractNode*>(prop->values.front().get())->value;
            if (prop->name == "source")
                info.source = value;
            else if (prop->name == "entry_point")
                info.entry = value;
        }
        if (!info.source.empty())
            g_programs.emplace(std::make_pair(group, obj->name), info); // OGRE keeps the first of duplicate names too
    }
}

const ProgramInfo* CgSamplerLayout::FindProgram(const Ogre::GpuProgramPtr& program)
{
    if (!program)
        return nullptr;
    auto found = g_programs.find({program->getGroup(), program->getName()});
    if (found == g_programs.end())
        return nullptr;
    if (!found->second.parsed)
        ReadLayout(found->second, program->getGroup());
    return &found->second;
}
