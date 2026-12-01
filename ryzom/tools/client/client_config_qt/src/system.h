// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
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

#ifndef SYSTEM_H
#define SYSTEM_H

#include "client_config_common/cfg_file.h"
#include "client_config_common/hardware.h"
#include "client_config_common/startup.h"

/**
 @brief Singleton class that holds what the tool works on: how it was started, the configuration, the hardware
 @details All of it is the library the Qt tool and the MFC tool share (client_config_common).
*/
class CSystem
{
public:
	static CSystem &GetInstance()
	{
		static CSystem sInstance;
		return sInstance;
	}

	CLIENT_CONFIG::CStartup Startup;
	CLIENT_CONFIG::CCfgFile Config;
	CLIENT_CONFIG::CHardware Hardware;

	/**
	 @brief Looks at the computer (CHardware::detect)
	 @details Where the library does not read the OpenGL information itself (outside Windows), it is the one of
	          an OpenGL context of Qt.
	*/
	void detectHardware();

private:
	CSystem();
	~CSystem();
};

#endif // SYSTEM_H
