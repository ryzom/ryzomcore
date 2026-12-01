// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include <gtest/gtest.h>

#include "test_files.h"

#include "client_config_common/cfg_file.h"

#include "nel/misc/common.h"
#include "nel/misc/file.h"
#include "nel/misc/path.h"

using namespace NLMISC;

std::string makeTestDirectory(const std::string &name)
{
	std::string directory = CPath::standardizePath(std::string(CLIENT_CONFIG_TEST_SCRATCH) + name);
	if (CFile::isDirectory(directory))
	{
		std::vector<std::string> files;
		CPath::getPathContent(directory, false, false, true, files);
		for (size_t i = 0; i < files.size(); ++i)
			CFile::deleteFile(files[i]);
	}
	CFile::createDirectoryTree(directory);
	return directory;
}

void writeTestFile(const std::string &fileName, const std::string &content)
{
	FILE *fp = nlfopen(fileName, "wb");
	ASSERT_TRUE(fp != nullptr) << fileName;
	fwrite(content.data(), 1, content.size(), fp);
	fclose(fp);
}

std::string readTestFile(const std::string &fileName)
{
	std::string content;
	FILE *fp = nlfopen(fileName, "rb");
	if (fp == nullptr)
		return content;
	char buffer[4096];
	size_t read;
	while ((read = fread(buffer, 1, sizeof(buffer), fp)) > 0)
		content.append(buffer, read);
	fclose(fp);
	return content;
}

std::string getTestDefaultConfig()
{
	// The variables of client_default.cfg the tools read, with values of their kind. The presets are those the tests
	// expect, not a copy of the ones the game ships.
	return "SaveConfig = 1;\n"
	       "ProcessPriority = 0;\n"
	       "LanguageCode = \"en\";\n"
	       "Driver3D = \"Auto\";\n"
	       "FullScreen = 1;\n"
	       "Width = 0;\n"
	       "Height = 0;\n"
	       "PositionX = 0;\n"
	       "PositionY = 0;\n"
	       "Frequency = 0;\n"
	       "Depth = 32;\n"
	       "LandscapeTileNear = 50.0; LandscapeTileNear_ps0 = 20.0; LandscapeTileNear_ps1 = 40.0; LandscapeTileNear_ps2 = 50.0; LandscapeTileNear_ps3 = 80.0;\n"
	       "LandscapeThreshold = 1000.0; LandscapeThreshold_ps0 = 100.0; LandscapeThreshold_ps1 = 500.0; LandscapeThreshold_ps2 = 1000.0; LandscapeThreshold_ps3 = 2000.0;\n"
	       "Vision = 500.0; Vision_ps0 = 200.0; Vision_ps1 = 400.0; Vision_ps2 = 500.0; Vision_ps3 = 800.0;\n"
	       "MicroVeget = 1; MicroVeget_ps0 = 0; MicroVeget_ps1 = 1; MicroVeget_ps2 = 1; MicroVeget_ps3 = 1;\n"
	       "MicroVegetDensity = 80.0; MicroVegetDensity_ps0 = 10.0; MicroVegetDensity_ps1 = 30.0; MicroVegetDensity_ps2 = 80.0; MicroVegetDensity_ps3 = 100.0;\n"
	       "FxNbMaxPoly = 20000; FxNbMaxPoly_ps0 = 2000; FxNbMaxPoly_ps1 = 12000; FxNbMaxPoly_ps2 = 20000; FxNbMaxPoly_ps3 = 32000;\n"
	       "Cloud = 1; Cloud_ps0 = 0; Cloud_ps1 = 1; Cloud_ps2 = 1; Cloud_ps3 = 1;\n"
	       "CloudQuality = 160.0; CloudQuality_ps0 = 80.0; CloudQuality_ps1 = 80.0; CloudQuality_ps2 = 160.0; CloudQuality_ps3 = 320.0;\n"
	       "CloudUpdate = 1; CloudUpdate_ps0 = 1; CloudUpdate_ps1 = 1; CloudUpdate_ps2 = 1; CloudUpdate_ps3 = 3;\n"
	       "Shadows = 1; Shadows_ps0 = 0; Shadows_ps1 = 1; Shadows_ps2 = 1; Shadows_ps3 = 1;\n"
	       "FXAA = 1; FXAA_ps0 = 0; FXAA_ps1 = 1; FXAA_ps2 = 1; FXAA_ps3 = 1;\n"
	       "Bloom = 0; Bloom_ps0 = 0; Bloom_ps1 = 1; Bloom_ps2 = 1; Bloom_ps3 = 1;\n"
	       "SquareBloom = 1; SquareBloom_ps0 = 0; SquareBloom_ps1 = 1; SquareBloom_ps2 = 1; SquareBloom_ps3 = 1;\n"
	       "DensityBloom = 255.0; DensityBloom_ps0 = 255.0; DensityBloom_ps1 = 255.0; DensityBloom_ps2 = 255.0; DensityBloom_ps3 = 255.0;\n"
	       "MaxWaterReflections = 3; MaxWaterReflections_ps0 = 0; MaxWaterReflections_ps1 = 1; MaxWaterReflections_ps2 = 3; MaxWaterReflections_ps3 = 6;\n"
	       "SkinNbMaxPoly = 100000; SkinNbMaxPoly_ps0 = 10000; SkinNbMaxPoly_ps1 = 70000; SkinNbMaxPoly_ps2 = 100000; SkinNbMaxPoly_ps3 = 200000;\n"
	       "NbMaxSkeletonNotCLod = 60; NbMaxSkeletonNotCLod_ps0 = 10; NbMaxSkeletonNotCLod_ps1 = 30; NbMaxSkeletonNotCLod_ps2 = 60; NbMaxSkeletonNotCLod_ps3 = 125;\n"
	       "CharacterFarClip = 200.0; CharacterFarClip_ps0 = 50.0; CharacterFarClip_ps1 = 100.0; CharacterFarClip_ps2 = 200.0; CharacterFarClip_ps3 = 500.0;\n"
	       "GPUSkinning = 1; GPUSkinning_ps0 = 1; GPUSkinning_ps1 = 1; GPUSkinning_ps2 = 1; GPUSkinning_ps3 = 1;\n"
	       "ForceDXTC = 1;\n"
	       "DivideTextureSizeBy2 = 0;\n"
	       "DisableVtxProgram = 0;\n"
	       "DisableVtxAGP = 0;\n"
	       "DisableTextureShdr = 0;\n"
	       "HDEntityTexture = 1;\n"
	       "HDTextureInstalled = 1;\n"
	       "DriverSound = \"Auto\";\n"
	       "SoundForceSoftwareBuffer = 1;\n"
	       "SoundOn = 1;\n"
	       "UseEax = 0;\n"
	       "MaxTrack = 32; MaxTrack_min = 4; MaxTrack_max = 32; MaxTrack_step = 4;\n"
	       "PreDataPath = { \"user\", \"patch\", \"data\", \"examples\" };\n";
}

std::string makeTestConfig(const std::string &name, const std::string &clientLines)
{
	std::string directory = makeTestDirectory(name);
	writeTestFile(directory + "client_default.cfg", getTestDefaultConfig());
	writeTestFile(directory + "client.cfg", "RootConfigFilename = \"" + directory + "client_default.cfg\";\n" + clientLines);
	return directory + "client.cfg";
}

void loadTestConfig(CLIENT_CONFIG::CCfgFile &config, const std::string &name, const std::string &clientLines)
{
	std::string fileName = makeTestConfig(name, clientLines);
	std::string error;
	ASSERT_TRUE(config.load(fileName, error)) << error;
}

void reloadTestConfig(CLIENT_CONFIG::CCfgFile &config, CLIENT_CONFIG::CCfgFile &reloaded)
{
	std::string error;
	ASSERT_TRUE(config.save(error)) << error;
	ASSERT_TRUE(reloaded.load(config.getFileName(), error)) << error;
}

/* end of file */
