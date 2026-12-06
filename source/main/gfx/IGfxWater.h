/*
    This source file is part of Rigs of Rods
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer
    Copyright 2017-2020 Petr Ohlidal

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

#include "ForwardDeclarations.h"
#include <Ogre.h>

namespace RoR {

/// @addtogroup Gfx
/// @{

class IGfxWater
{
public:
    IGfxWater()
    {
    }

    virtual ~IGfxWater()
    {
    }

    virtual void           SetWaterBottomHeight(float) {};
    virtual void           SetWaterVisible(bool value) = 0;
    virtual void           WaterSetSunPosition(Ogre::Vector3) {}
    virtual void           FrameStepWater(float dt) = 0;
    virtual void           SetReflectionPlaneHeight(float) {}
    virtual void           UpdateReflectionPlane(float) {}
    virtual void           WaterPrepareShutdown() {}
    virtual void           UpdateWater() = 0;

    /// Visible wave surface height at (x, z); lets physics (character, vehicles) follow the rendered waves. Returns false if not supported.
    virtual bool           GetWaveHeightAt(float /*x*/, float /*z*/, float& /*out_height*/) { return false; }
    /// Upper bound of |GetWaveHeightAt() - static water level|, lets physics skip the lookup far above/below the surface. Negative = unknown.
    virtual float          GetMaxWaveAmplitude() { return -1.f; }

    // Only used by class Water for SurveyMap texture creation
    virtual void           SetForcedCameraTransform(Ogre::Radian /*fovy*/, Ogre::Vector3 /*pos*/, Ogre::Quaternion /*rot*/) {};
    virtual void           ClearForcedCameraTransform() {};
    /// Survey map texture: called right before (true) and after (false) the top-down render. Water that can't be drawn
    /// from that camera (Hydrax: the projected grid follows the main camera) shows a simple stand-in instead.
    virtual void           SetSurveyMapRenderMode(bool /*active*/) {};
};

/// @} // addtogroup Gfx

} // namespace RoR
