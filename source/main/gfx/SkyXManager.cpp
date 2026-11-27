/*
	This source file is part of Rigs of Rods
	Copyright 2005-2012 Pierre-Michel Ricordel
	Copyright 2007-2012 Thomas Fischer
	Copyright 2013-2014 Petr Ohlidal

	For more information, see http://www.rigsofrods.com/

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

#include "SkyXManager.h"

#include "Actor.h"
#include "AppContext.h"
#include "CameraManager.h"
#include "GameContext.h"
#include "GfxScene.h"
#include "HydraxWater.h"
#include "Terrain.h"
#include "TerrainGeometryManager.h"

#include <algorithm>

using namespace Ogre;
using namespace RoR;

SkyXManager::SkyXManager(Ogre::String configFile)
{
	InitLight();

	//Ogre::ResourceGroupManager::getSingleton().addResourceLocation("..\\resource\\SkyX\\","FileSystem", "SkyX",true); //Temp

	mBasicController = new SkyX::BasicController(/*deleteBySkyX=*/false); // deleted in ~SkyXManager()
	mSkyX = new SkyX::SkyX(App::GetGfxScene()->GetSceneManager(), mBasicController);

	mCfgFileManager = new SkyX::CfgFileManager(mSkyX, mBasicController, App::GetCameraManager()->GetCamera());
	mCfgFileManager->load(configFile);

	mSkyX->create();

	// No Ogre frame listener: SkyX is updated once per frame from SkyXManager::update() (via GfxScene).
	// With both, SkyX::update() ran twice per frame - the day passed twice as fast as configured.
	RoR::App::GetAppContext()->GetRenderWindow()->addListener(mSkyX);

	// Lightning bolts should end on the ground (terrain or water), not in mid-air
	if (mSkyX->getVCloudsManager()->getVClouds() != nullptr)
	{
		mSkyX->getVCloudsManager()->getVClouds()->getLightningManager()->setGroundHeightFunction(
			[](Ogre::Real x, Ogre::Real z) -> Ogre::Real
			{
				const TerrainPtr& terrain = App::GetGameContext()->GetTerrain();
				if (terrain == nullptr)
				{
					return 0.f;
				}
				float h = terrain->getHeightAt(x, z);
				if (terrain->getWater() != nullptr)
				{
					h = std::max(h, terrain->getWater()->GetStaticWaterHeight());
				}
				return h;
			});
	}
}

SkyXManager::~SkyXManager()
{
    // Restore the viewport background and the fog of the map
    this->UpdateUnderwaterView(false);

    RoR::App::GetAppContext()->GetRenderWindow()->removeListener(mSkyX);
    mSkyX->remove();

    delete mCfgFileManager;
    mCfgFileManager = nullptr;

    delete mSkyX;
    mSkyX = nullptr;

    delete mBasicController;
    mBasicController = nullptr;
}

Vector3 SkyXManager::getMainLightDirection()
{
	if (mBasicController != nullptr)
		return mBasicController->getSunDirection();
	return Ogre::Vector3(0.0,0.0,0.0);
}

Light *SkyXManager::getMainLight()
{
	return mLight1;
}

bool SkyXManager::update(float dt)
{
	UpdateSkyLight();
	mSkyX->update(dt);

	const auto water = App::GetGameContext()->GetTerrain()->getWater();
	const Ogre::Vector3 camPos = App::GetCameraManager()->GetCameraNode()->_getDerivedPosition();
	this->UpdateUnderwaterView((water != nullptr) && water->IsUnderWater(camPos));
	return true;
}

void SkyXManager::UpdateUnderwaterView(bool isCameraUnderwater)
{
	Ogre::Camera* cam = App::GetCameraManager() ? App::GetCameraManager()->GetCamera() : nullptr;
	Ogre::Viewport* vp = cam ? cam->getViewport() : nullptr;
	Ogre::SceneManager* sm = App::GetGfxScene()->GetSceneManager();
	if (vp == nullptr || sm == nullptr)
	{
		return;
	}

	if (isCameraUnderwater)
	{
		if (!mIsUnderwaterViewActive)
		{
			mUwSavedBackground = vp->getBackgroundColour();
			mUwSavedFogMode = sm->getFogMode();
			mUwSavedFogColour = sm->getFogColour();
			mUwSavedFogDensity = sm->getFogDensity();
			mUwSavedFogStart = sm->getFogStart();
			mUwSavedFogEnd = sm->getFogEnd();
			mIsUnderwaterViewActive = true;
		}
		const float point = (getMainLightDirection().y + 1.0f) / 2.0f; // same as in UpdateSkyLight()
		const Ogre::Vector3 c = mHasWaterColorOverride ? mWaterColorOverride : mWaterGradient.getColor(point);
		const Ogre::ColourValue water(std::min(c.x, 1.f), std::min(c.y, 1.f), std::min(c.z, 1.f));
		vp->setBackgroundColour(water);
		const Ogre::Real end = (mUwSavedFogMode == Ogre::FOG_LINEAR && mUwSavedFogEnd > 0.f) ? std::min<Ogre::Real>(mUwSavedFogEnd, 250.f) : 250.f;
		// Keep the fog MODE of the map: shader generators (RTSS) bake the fog mode into the generated shaders,
		// so changing it regenerates the materials (lag on every dive/surface). Colour/density/range are constants.
		switch (mUwSavedFogMode)
		{
		case Ogre::FOG_EXP:  sm->setFog(Ogre::FOG_EXP,  water, 4.f / end, 0.f, end); break; // exp(-4)   ~ 2% at 'end'
		case Ogre::FOG_EXP2: sm->setFog(Ogre::FOG_EXP2, water, 2.f / end, 0.f, end); break; // exp(-2^2) ~ 2% at 'end'
		default:             sm->setFog(Ogre::FOG_LINEAR, water, 0.f, 0.f, end); break;
		}
	}
	else if (mIsUnderwaterViewActive)
	{
		vp->setBackgroundColour(mUwSavedBackground);
		if (mUwSavedFogMode == Ogre::FOG_NONE)
		{
			// Map without fog: stay in FOG_LINEAR (set while underwater) with a range that is never reached,
			// so the generated shaders don't change on every surface/dive switch.
			sm->setFog(Ogre::FOG_LINEAR, mUwSavedFogColour, 0.f, 1.0e7f, 2.0e7f);
		}
		else
		{
			sm->setFog(mUwSavedFogMode, mUwSavedFogColour, mUwSavedFogDensity, mUwSavedFogStart, mUwSavedFogEnd);
		}
		mIsUnderwaterViewActive = false;
	}
}


bool SkyXManager::UpdateSkyLight()
{
	Ogre::Vector3 lightDir = -getMainLightDirection();
	const Ogre::Vector3 camPos = App::GetCameraManager()->GetCameraNode()->_getDerivedPosition();
	Ogre::Vector3 sunPos = camPos - lightDir*mSkyX->getMeshManager()->getSkydomeRadius(App::GetCameraManager()->GetCamera());

	// Calculate current color gradients point
	float point = (-lightDir.y + 1.0f) / 2.0f;

    if (App::GetGameContext()->GetTerrain()->getHydraxManager ()) 
    {
        // A colour picked in the 'Water settings' window is kept, the gradient would overwrite it every frame
        App::GetGameContext()->GetTerrain()->getHydraxManager ()->GetHydrax ()->setWaterColor (
            mHasWaterColorOverride ? mWaterColorOverride : mWaterGradient.getColor (point));
        App::GetGameContext()->GetTerrain()->getHydraxManager ()->GetHydrax ()->setSunPosition (sunPos*0.1);
    }
		

	mLight0 = App::GetGfxScene()->GetSceneManager()->getLight("Light0");
	mLight1 = App::GetGfxScene()->GetSceneManager()->getLight("Light1");

	mLight0->setPosition(sunPos*0.02);
	mLight1->setDirection(lightDir);
    if (App::GetGameContext()->GetTerrain()->getWater())
    {
        App::GetGameContext()->GetTerrain()->getGfxWater()->WaterSetSunPosition(sunPos*0.1);
    }

	//setFadeColour was removed with https://github.com/RigsOfRods/rigs-of-rods/pull/1459
/*	Ogre::Vector3 sunCol = mSunGradient.getColor(point);
	mLight0->setSpecularColour(sunCol.x, sunCol.y, sunCol.z);
	if (App::GetGameContext()->GetTerrain()->getWater()) App::GetGameContext()->GetTerrain()->getWater()->setFadeColour(Ogre::ColourValue(sunCol.x, sunCol.y, sunCol.z));
	*/
	Ogre::Vector3 ambientCol = mAmbientGradient.getColor(point);

	// Water surface: reflection, refraction and sun glint are not lit by the scene lights, so the water
	// stayed bright at night. Dim it while the sun is below the horizon (point 0.5 = horizon, below = night).
	if (App::GetGameContext()->GetTerrain()->getHydraxManager())
	{
		float nightWeight = 1.f - std::min(std::max((point - 0.42f) / 0.08f, 0.f), 1.f);
		nightWeight = nightWeight * nightWeight * (3.f - 2.f * nightWeight); // smoothstep
		const float WATER_NIGHT_BRIGHTNESS = 0.15f;
		App::GetGameContext()->GetTerrain()->getHydraxManager()->GetHydrax()->setBrightness(1.f + (WATER_NIGHT_BRIGHTNESS - 1.f) * nightWeight);
	}
	mLight1->setDiffuseColour(ambientCol.x, ambientCol.y, ambientCol.z);
	mLight1->setPosition(100,100,100);

	if (mBasicController->getTime().x > 12)
	{
		if (mBasicController->getTime().x > mBasicController->getTime().z)
			mLight0->setVisible(false);
		else
			mLight0->setVisible(true);
	} 
    else
    {
        if (mBasicController->getTime ().x < mBasicController->getTime ().z)
            mLight0->setVisible (false);
        else
            mLight0->setVisible (true);
    }
	
    if (round (mBasicController->getTime ().x) != mLastHour)
    {
        TerrainGeometryManager* gm = App::GetGameContext()->GetTerrain()->getGeometryManager ();
        if (gm)
            gm->updateLightMap ();

        mLastHour = round (mBasicController->getTime ().x);
    }

	return true;
}

bool SkyXManager::InitLight()
{
	// Water
	mWaterGradient = SkyX::ColorGradient();
	mWaterGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.058209,0.535822,0.779105)*0.4, 1));
	mWaterGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.058209,0.535822,0.729105)*0.3, 0.8));
	mWaterGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.058209,0.535822,0.679105)*0.25, 0.6));
	mWaterGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.058209,0.535822,0.679105)*0.2, 0.5));
	mWaterGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.058209,0.535822,0.679105)*0.1, 0.45));
	mWaterGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.058209,0.535822,0.679105)*0.025, 0));
	// Sun
	mSunGradient = SkyX::ColorGradient();
	mSunGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.8,0.75,0.55)*1.5, 1.0f));
	mSunGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.8,0.75,0.55)*1.4, 0.75f));
	mSunGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.8,0.75,0.55)*1.3, 0.5625f));
	mSunGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.6,0.5,0.2)*1.5, 0.5f));
	mSunGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.5,0.5,0.5)*0.25, 0.45f));
	mSunGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(0.5,0.5,0.5)*0.01, 0.0f));
	// Ambient
	mAmbientGradient = SkyX::ColorGradient();
	mAmbientGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(1,1,1)*1, 1.0f));
	mAmbientGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(1,1,1)*1, 0.6f));
	mAmbientGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(1,1,1)*0.6, 0.5f));
	mAmbientGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(1,1,1)*0.3, 0.45f));
	mAmbientGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(1,1,1)*0.1, 0.35f));
	mAmbientGradient.addCFrame(SkyX::ColorGradient::ColorFrame(Ogre::Vector3(1,1,1)*0.05, 0.0f));

	App::GetGfxScene()->GetSceneManager()->setAmbientLight(ColourValue(0.35,0.35,0.35)); //Not needed because terrn2 has ambientlight settings

	// Light
	mLight0 = App::GetGfxScene()->GetSceneManager()->createLight("Light0");
	mLight0->setDiffuseColour(1, 1, 1);
	mLight0->setCastShadows(false);

	mLight1 = App::GetGfxScene()->GetSceneManager()->createLight("Light1");
	mLight1->setType(Ogre::Light::LT_DIRECTIONAL);

	return true;
}

size_t SkyXManager::getMemoryUsage()
{
	//TODO
	return 0;
}

void SkyXManager::freeResources()
{
	//TODO
}
