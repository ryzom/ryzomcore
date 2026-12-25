// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010-2022  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013-2014  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include "stdpch.h"
#include "main_loop_utilities.h"

#include <nel/3d/u_driver.h>
#include <nel/3d/u_cloud_scape.h>
#include <nel/3d/fxaa.h>
#include <nel/3d/stereo_display.h>

#include "game_share/scenario_entry_points.h"

#include "client_cfg.h"
#include "misc.h"
#include "global.h"
#include "world_database_manager.h"
#include "continent_manager.h"
#include "user_entity.h"
#include "view.h"
#include "ig_client.h"
#include "entities.h"
#include "input.h"
#include "sound_manager.h"
#include "camera.h"
#include "interface_v3/interface_manager.h"

using namespace NLMISC;
using namespace NL3D;

void updateVRDevicesComboUI(); // from action_handler_game.cpp
void updateDriversInUseConfigUI(); // from action_handler_game.cpp
void initStereoDisplayDevice(); // from init.cpp
void releaseStereoDisplayDevice(); // from release.cpp

//---------------------------------------------------
// Reset the sound manager. It makes its mixer again, and that fails as at startup when the sound
// driver or the device of 'SoundDevice' is gone: the sound is off then, the warning tells why.
//---------------------------------------------------
static void resetSoundManager()
{
	try
	{
		SoundMngr->reset();
	}
	catch(const Exception &e)
	{
		nlwarning("reset : Error when creating 'SoundMngr' : %s", e.what());
		delete SoundMngr;
		SoundMngr = NULL;
	}

	// the configuration window tells which sound driver and device are in use
	updateDriversInUseConfigUI();
}

//---------------------------------------------------
// Compare ClientCfg and LastClientCfg to know what we must update
//---------------------------------------------------
void updateFromClientCfg()
{
	CClientConfig::setValues();
	ClientCfg.IsInvalidated = false;
	
	if ((ClientCfg.VREnable != LastClientCfg.VREnable)
		|| (ClientCfg.VREnable && (
			ClientCfg.VRDisplayDevice != LastClientCfg.VRDisplayDevice
			|| ClientCfg.VRDisplayDeviceId != LastClientCfg.VRDisplayDeviceId
			)))
	{
		nldebug("Apply VR device change");
		// detach display mode
		if (StereoDisplayAttached)
			StereoDisplay->detachFromDisplay();
		StereoDisplayAttached = false;
		// re-init
		releaseStereoDisplayDevice();
		initStereoDisplayDevice();
		// try attach display mode
		StereoDisplayAttached = StereoDisplay->attachToDisplay();
		// set latest config display mode if not attached
		if (!StereoDisplayAttached)
			setVideoMode(UDriver::CMode(ClientCfg.Width, ClientCfg.Height, (uint8)ClientCfg.Depth,
				ClientCfg.Windowed, ClientCfg.Frequency, -1, ClientCfg.MonitorName));
		// force software cursor when attached
		InitMouseWithCursor(ClientCfg.HardwareCursor && !StereoDisplayAttached);
	}

	// GRAPHICS - GENERAL
	//---------------------------------------------------
	if ((ClientCfg.Windowed != LastClientCfg.Windowed)	||
		(ClientCfg.Width != LastClientCfg.Width)		||
		(ClientCfg.Height != LastClientCfg.Height)		||
		(ClientCfg.Depth != LastClientCfg.Depth)		||
		(ClientCfg.Frequency != LastClientCfg.Frequency)||
		(ClientCfg.MonitorName != LastClientCfg.MonitorName))
	{
		if (!StereoDisplayAttached)
		{
			setVideoMode(UDriver::CMode(ClientCfg.Width, ClientCfg.Height, (uint8)ClientCfg.Depth,
				ClientCfg.Windowed, ClientCfg.Frequency, -1, ClientCfg.MonitorName));
		}
	}

	if (ClientCfg.DivideTextureSizeBy2 != LastClientCfg.DivideTextureSizeBy2)
	{
		if (ClientCfg.DivideTextureSizeBy2)
			Driver->forceTextureResize(2);
		else
			Driver->forceTextureResize(1);
	}

	if (ClientCfg.InterfaceScale != LastClientCfg.InterfaceScale || ClientCfg.InterfaceScaleAuto != LastClientCfg.InterfaceScaleAuto)
		CInterfaceManager::getInstance()->setInterfaceScale(ClientCfg.InterfaceScale, ClientCfg.InterfaceScaleAuto);

	if (ClientCfg.BilinearUI != LastClientCfg.BilinearUI)
		CViewRenderer::getInstance()->setBilinearFiltering(ClientCfg.BilinearUI);

	CWidgetManager::getInstance()->setWindowSnapInvert(ClientCfg.WindowSnapInvert);
	CWidgetManager::getInstance()->setWindowSnapDistance(ClientCfg.WindowSnapDistance);

	//---------------------------------------------------
	if (ClientCfg.WaitVBL != LastClientCfg.WaitVBL)
	{
		if(ClientCfg.WaitVBL)
			Driver->setSwapVBLInterval(1);
		else
			Driver->setSwapVBLInterval(0);
	}

	// GRAPHICS - LANDSCAPE
	//---------------------------------------------------
	if (ClientCfg.LandscapeThreshold != LastClientCfg.LandscapeThreshold)
	{
		if (Landscape) Landscape->setThreshold(ClientCfg.getActualLandscapeThreshold());
	}

	//---------------------------------------------------
	if (ClientCfg.LandscapeTileNear != LastClientCfg.LandscapeTileNear)
	{
		if (Landscape) Landscape->setTileNear(ClientCfg.LandscapeTileNear);
	}

	//---------------------------------------------------
	if (Landscape)
	{
		if (ClientCfg.Vision != LastClientCfg.Vision)
		{
			if (!ClientCfg.Light)
			{
				// Not in an indoor ?
				if (ContinentMngr.cur() && !ContinentMngr.cur()->Indoor)
				{
					// Refresh All Zone in streaming according to the refine position
					std::vector<string>		zonesAdded;
					std::vector<string>		zonesRemoved;
					const R2::CScenarioEntryPoints::CCompleteIsland *ci = R2::CScenarioEntryPoints::getInstance().getCompleteIslandFromCoords(CVector2f((float) UserEntity->pos().x, (float) UserEntity->pos().y));
					Landscape->refreshAllZonesAround(View.refinePos(), ClientCfg.Vision + ExtraZoneLoadingVision, zonesAdded, zonesRemoved, ProgressBar, ci ? &(ci->ZoneIDs) : nullptr);
					LandscapeIGManager.unloadArrayZoneIG(zonesRemoved);
					LandscapeIGManager.loadArrayZoneIG(zonesAdded);
				}
			}
		}
	}

	//---------------------------------------------------
	if (ClientCfg.Vision != LastClientCfg.Vision || ClientCfg.FoV!=LastClientCfg.FoV ||
		ClientCfg.Windowed != LastClientCfg.Windowed || ClientCfg.ScreenAspectRatio != LastClientCfg.ScreenAspectRatio )
	{
		updateCameraPerspective();
	}

	//---------------------------------------------------
	if (Landscape)
	{
		if (ClientCfg.MicroVeget != LastClientCfg.MicroVeget)
		{
			if(ClientCfg.MicroVeget)
			{
				// if configured, enable the vegetable and load the texture.
				Landscape->enableVegetable(true);
				// Default setup. TODO later by gameDev.
				Landscape->setVegetableWind(CVector(0.5, 0.5, 0).normed(), 0.5, 1, 0);
				// Default setup. should work well for night/day transition in 30 minutes.
				// Because all vegetables will be updated every 20 seconds => 90 steps.
				Landscape->setVegetableUpdateLightingFrequency(1/20.f);
				// Density (percentage to ratio)
				Landscape->setVegetableDensity(ClientCfg.MicroVegetDensity/100.f);
			}
			else
			{
				Landscape->enableVegetable(false);
			}
		}
	}

	//---------------------------------------------------
	if (ClientCfg.MicroVegetDensity != LastClientCfg.MicroVegetDensity)
	{
		// Density (percentage to ratio)
		if (Landscape) Landscape->setVegetableDensity(ClientCfg.MicroVegetDensity/100.f);
	}

	// GRAPHICS - SPECIAL EFFECTS
	//---------------------------------------------------
	// Water reflections
	if (ClientCfg.MaxWaterReflections != LastClientCfg.MaxWaterReflections)
		Scene->setMaxRealtimeWaterReflections(ClientCfg.MaxWaterReflections);
	if (ClientCfg.MaxWaterReflectionTextures != LastClientCfg.MaxWaterReflectionTextures)
		Scene->setWaterReflectionMaxTextures(ClientCfg.MaxWaterReflectionTextures);
	if (ClientCfg.ForceWaterReflections != LastClientCfg.ForceWaterReflections)
		Scene->setForceRealtimeWaterReflections(ClientCfg.ForceWaterReflections);
	if (ClientCfg.WaterReflectionShapes != LastClientCfg.WaterReflectionShapes)
		Scene->setRealtimeWaterReflectionShapes(ClientCfg.WaterReflectionShapes);
	if (ClientCfg.WaterReflections != LastClientCfg.WaterReflections)
		Scene->setRealtimeWaterReflectionsEnabled(ClientCfg.WaterReflections);
	// WaterReflectionEnvMapFallback is applied every frame, with the continent (updateWaterEnvMap)

	if (ClientCfg.FxNbMaxPoly != LastClientCfg.FxNbMaxPoly)
	{
		if (Scene->getGroupLoadMaxPolygon("Fx") != ClientCfg.FxNbMaxPoly)
			Scene->setGroupLoadMaxPolygon("Fx", ClientCfg.FxNbMaxPoly);
	}

	//---------------------------------------------------
	if (ClientCfg.Cloud != LastClientCfg.Cloud)
	{
		if (ClientCfg.Cloud)
		{
			InitCloudScape = true;
			CloudScape = Scene->createCloudScape();
		}
		else
		{
			if (CloudScape != nullptr)
				Scene->deleteCloudScape(CloudScape);
			CloudScape = nullptr;
		}
	}

	//---------------------------------------------------
	if (ClientCfg.CloudQuality != LastClientCfg.CloudQuality)
	{
		if (CloudScape != nullptr)
			CloudScape->setQuality(ClientCfg.CloudQuality);
	}

	//---------------------------------------------------
	if (ClientCfg.CloudUpdate != LastClientCfg.CloudUpdate)
	{
		if (CloudScape != nullptr)
			CloudScape->setNbCloudToUpdateIn80ms(ClientCfg.CloudUpdate);
	}

	//---------------------------------------------------
	if (ClientCfg.Shadows != LastClientCfg.Shadows)
	{
		// Enable/Disable Receive on Landscape
		if(Landscape)
		{
			Landscape->enableReceiveShadowMap(ClientCfg.Shadows);
		}
		// Enable/Disable Cast for all entities
		for(uint i=0;i<EntitiesMngr.entities().size();i++)
		{
			CEntityCL	*ent= EntitiesMngr.entities()[i];
			if(ent)
				ent->updateCastShadowMap();
		}
	}

	//---------------------------------------------------
	if (ClientCfg.AnisotropicFilter != LastClientCfg.AnisotropicFilter)
	{
		Driver->setAnisotropicFilter(ClientCfg.AnisotropicFilter);
	}

	//---------------------------------------------------
	if (ClientCfg.FXAA != LastClientCfg.FXAA)
	{
		if (ClientCfg.FXAA)
		{
			nlassert(!FXAA);
			FXAA = new NL3D::CFXAA(Driver);
		}
		else
		{
			nlassert(FXAA);
			delete FXAA;
			FXAA = nullptr;
		}
	}

	// GRAPHICS - CHARACTERS
	//---------------------------------------------------
	if (ClientCfg.SkinNbMaxPoly != LastClientCfg.SkinNbMaxPoly)
	{
		if (Scene->getGroupLoadMaxPolygon("Skin") != ClientCfg.SkinNbMaxPoly)
			Scene->setGroupLoadMaxPolygon("Skin", ClientCfg.SkinNbMaxPoly);
	}

	//---------------------------------------------------
	if (ClientCfg.NbMaxSkeletonNotCLod != LastClientCfg.NbMaxSkeletonNotCLod )
	{
		Scene->setMaxSkeletonsInNotCLodForm(ClientCfg.NbMaxSkeletonNotCLod);
	}

	//---------------------------------------------------
	if (ClientCfg.CharacterFarClip != LastClientCfg.CharacterFarClip)
	{
		// Nothing to do
	}

	//---------------------------------------------------
	if (ClientCfg.HDEntityTexture != LastClientCfg.HDEntityTexture)
	{
		// Don't reload Texture, will be done at next Game Start
	}

	//---------------------------------------------------
	if (ClientCfg.GPUSkinning != LastClientCfg.GPUSkinning)
	{
		if (Scene)
			Scene->enableGPUSkinning(ClientCfg.GPUSkinning && Driver->supportGPUSkinning());
	}

	// INTERFACE works


	// INPUTS
	//---------------------------------------------------
	if (ClientCfg.HardwareCursor != LastClientCfg.HardwareCursor)
	{
		if (ClientCfg.HardwareCursor != IsMouseCursorHardware())
		{
			InitMouseWithCursor (ClientCfg.HardwareCursor && !StereoDisplayAttached);
		}
	}

	if (ClientCfg.HardwareCursorScale != LastClientCfg.HardwareCursorScale || ClientCfg.HardwareCursorScaleAuto != LastClientCfg.HardwareCursorScaleAuto)
		CViewRenderer::hwCursorScale = ClientCfg.HardwareCursorScaleAuto ? 0.f : ClientCfg.HardwareCursorScale;

	// SOUND
	//---------------------------------------------------
	bool	mustReloadSoundMngrContinent= false;
	// a sound manager that is made here has read every option: it is not reset for one of them after that
	bool	soundMngrMade= false;

	// disable/enable sound?
	if (ClientCfg.SoundOn != LastClientCfg.SoundOn || ClientCfg.DriverSound != LastClientCfg.DriverSound
		|| ClientCfg.SoundDevice != LastClientCfg.SoundDevice)
	{
		// changing sound driver or output device
		if (ClientCfg.DriverSound != LastClientCfg.DriverSound || ClientCfg.SoundDevice != LastClientCfg.SoundDevice)
		{
			if (SoundMngr)
			{
				nlwarning("Changing sound driver...");
				delete SoundMngr;
				SoundMngr = nullptr;
			}
		}

		if (SoundMngr && !ClientCfg.SoundOn)
		{
			nlwarning("Deleting sound manager...");
			delete SoundMngr;
			SoundMngr = nullptr;
		}
		else if (SoundMngr == nullptr && ClientCfg.SoundOn)
		{
			nlwarning("Creating sound manager...");
			SoundMngr = new CSoundManager();
			soundMngrMade= true;
			try
			{
				SoundMngr->init(nullptr);
			}
			catch(const Exception &e)
			{
				nlwarning("init : Error when creating 'SoundMngr' : %s", e.what());
				delete SoundMngr;
				SoundMngr = nullptr;
			}

			// re-init with good SFX/Music Volume
			if(SoundMngr)
			{
				SoundMngr->setSFXVolume(ClientCfg.SoundSFXVolume);
				SoundMngr->setGameMusicVolume(ClientCfg.SoundGameMusicVolume);
				// and the MP3 player's, which the interface only sets when its slider moves
				CCDBNodeLeaf *mp3Volume = NLGUI::CDBManager::getInstance()->getDbProp("UI:SAVE:MP3_VOLUME", false);
				if (mp3Volume)
				{
					float volume = mp3Volume->getValue32() / 255.f;
					clamp(volume, 0.f, 1.f);
					SoundMngr->setUserMusicVolume(volume);
				}
			}
		}
		else if (SoundMngr)
		{
			// no manager and the sound off is a change of the driver or the device while the sound is off
			nlwarning("Sound config error !");
		}

		// the configuration window tells which sound driver and device are in use
		updateDriversInUseConfigUI();

		mustReloadSoundMngrContinent= true;
	}

	// change EAX or SoundForceSoftwareBuffer? One reset makes the mixer again with both.
	if ( SoundMngr && LastClientCfg.SoundOn && !soundMngrMade &&
		(ClientCfg.UseEax != LastClientCfg.UseEax
		|| ClientCfg.SoundForceSoftwareBuffer != LastClientCfg.SoundForceSoftwareBuffer) )
	{
		resetSoundManager();

		mustReloadSoundMngrContinent= true;
	}

	// change MaxTrack? don't reset
	if ( SoundMngr && LastClientCfg.SoundOn &&
		(ClientCfg.MaxTrack != LastClientCfg.MaxTrack))
	{
		SoundMngr->getMixer()->changeMaxTrack(ClientCfg.MaxTrack);
	}

	// change SoundFX Volume? don't reset
	if (SoundMngr && ClientCfg.SoundSFXVolume != LastClientCfg.SoundSFXVolume)
	{
		SoundMngr->setSFXVolume(ClientCfg.SoundSFXVolume);
	}

	// change Game Music Volume? don't reset
	if (SoundMngr && ClientCfg.SoundGameMusicVolume != LastClientCfg.SoundGameMusicVolume)
	{
		SoundMngr->setGameMusicVolume(ClientCfg.SoundGameMusicVolume);
	}

	// reload only if active and reseted
	if (mustReloadSoundMngrContinent && SoundMngr)
	{
		// the interface loads the sample bank of its sounds once, at its init in game (CInterfaceManager::initInGame):
		// a mixer that is made after that does not have it
		SoundMngr->getMixer()->loadSampleBank(false, "ui_ingame");

		if (ContinentMngr.cur() && !ContinentMngr.cur()->Indoor && UserEntity)
			SoundMngr->loadContinent(ContinentMngr.getCurrentContinentSelectName(), UserEntity->pos());
	}

	// Ok backup the new clientcfg
	LastClientCfg = ClientCfg;
}

/* end of file */
