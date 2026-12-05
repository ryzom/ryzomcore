
from .common_root import *

import os, json, socket, sys

NeLHostName = socket.gethostname()

# Path-safe ID from hostname
# Used for separating build directories in multiboot development scenario
# Release builds should always be done from the same box, ideally
NeLHostId = NeLHostName.lower()
NeLPlatformId = sys.platform.lower()

fi = open(os.path.join(NeLQuickStartDir, "config_default.json"), "r")
NeLConfig = json.load(fi)
fi.close()

# Merges the entries of a local toolchain section into the default ones key by key: a local entry changes only the keys
# it names (a list, such as Filter, Qt or CMake, replaces the default one whole), and a new entry is added
def MergeToolchainEntries(base, local):
	for name in local:
		if name in base and isinstance(base[name], dict) and isinstance(local[name], dict):
			base[name].update(local[name])
		else:
			base[name] = local[name]

def MergeConfig(file):
	global NeLConfig
	fn = os.path.join(NeLConfigDir, file)
	if not os.path.isfile(fn):
		return
	fi = open(fn, "r")
	config = json.load(fi)
	if not "Paths" in config:
		config["Paths"] = {}
	if not "WorkingDirs" in config:
		config["WorkingDirs"] = {}
	if not "DebuggerArguments" in config:
		config["DebuggerArguments"] = {}
	if not "Toolchain" in config:
		config["Toolchain"] = {}
	if not "Client" in config["Toolchain"]:
		config["Toolchain"]["Client"] = {}
	NeLConfig["Paths"].update(config["Paths"])
	config["Paths"] = NeLConfig["Paths"]
	NeLConfig["WorkingDirs"].update(config["WorkingDirs"])
	config["WorkingDirs"] = NeLConfig["WorkingDirs"]
	NeLConfig["DebuggerArguments"].update(config["DebuggerArguments"])
	config["DebuggerArguments"] = NeLConfig["DebuggerArguments"]
	MergeToolchainEntries(NeLConfig["Toolchain"]["Client"], config["Toolchain"]["Client"])
	config["Toolchain"]["Client"] = NeLConfig["Toolchain"]["Client"]
	MergeToolchainEntries(NeLConfig["Toolchain"], config["Toolchain"])
	config["Toolchain"] = NeLConfig["Toolchain"]
	NeLConfig.update(config)
	fi.close()

MergeConfig("config.json")

if "HostId" in NeLConfig:
	# Override if specified
	NeLHostId = NeLConfig["HostId"]

MergeConfig("config_" + NeLHostId + "_" + NeLPlatformId + "_default.json")
MergeConfig("config_" + NeLHostId + "_" + NeLPlatformId + ".json")

#print(str(NeLConfig))

if os.path.isfile(os.path.join(NeLConfigDir, "toolchains_" + NeLHostId + "_" + NeLPlatformId + "_default.json")):
	fi = open(os.path.join(NeLConfigDir, "toolchains_" + NeLHostId + "_" + NeLPlatformId + "_default.json"), "r")
	NeLToolchains = json.load(fi)
	fi.close()
else:
	NeLToolchains = {}

if os.path.isfile(os.path.join(NeLConfigDir, "toolchains_" + NeLHostId + "_" + NeLPlatformId + ".json")):
	fi = open(os.path.join(NeLConfigDir, "toolchains_" + NeLHostId + "_" + NeLPlatformId + ".json"), "r")
	NeLToolchains.update(json.load(fi))
	fi.close()

if os.path.isfile(os.path.join(NeLConfigDir, "targets_" + NeLHostId + "_" + NeLPlatformId + ".json")):
	fi = open(os.path.join(NeLConfigDir, "targets_" + NeLHostId + "_" + NeLPlatformId + ".json"), "r")
	NeLTargets = json.load(fi)
	fi.close()
else:
	NeLTargets = {}

del MergeConfig
del fi
