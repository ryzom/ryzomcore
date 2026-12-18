
import sys, os
sys.path.append(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))

# Docker images

from quick_start.find_docker import *

print("Docker images:")
def printDockerImage(image):
	if not FoundDocker or not image in FoundDocker:
		print("  " + image + ": NOT FOUND")
	else:
		print("  " + image + ": " + FoundDocker[image]["IMAGE"] + " (" + FoundDocker[image]["CREATED"] + ", " + FoundDocker[image]["SIZE"] + ")")
printDockerImage("steamrt_scout_amd64")
printDockerImage("steamrt_scout_i386")
for image in FoundDockerImages:
	printDockerImage(image)

# Build targets

from quick_start.find_targets import *

def printBuildTarget(name, tn):
	if tn["Toolchain"]:
		tc = NeLToolchains[tn["Toolchain"]]
		addtl = ""
		if "Docker" in tc and tc["Docker"]:
			addtl += ", Docker"
		if "Wine" in tc and tc["Wine"]:
			addtl += ", Wine"
		if "Hunter" in tc and tc["Hunter"]:
			addtl += ", Hunter"
		if "LuaVersion" in tc:
			addtl += ", Lua " + str(tc["LuaVersion"])[0:1] + "." + str(int(str(tc["LuaVersion"])[1:], 10))
		if "HasMsQuic" in tc:
			addtl += ", MsQuic"
		if "Generator" in tc:
			print("  " + name + ": " + tc["DisplayName"] + " (" + tc["Generator"] + ", " + tc["Toolset"] + ", " + tc["Platform"] + ")" + addtl)
		else:
			print("  " + name + ": " + tc["DisplayName"] + addtl)
	else:
		print("  " + name + ": NOT FOUND")

print()
print("Build targets:")
printBuildTarget("client_dev", NeLTargetClientDev)
printBuildTarget("server_dev", NeLTargetServerDev)
for client in NeLTargetClient:
	printBuildTarget("client/" + client, NeLTargetClient[client])
printBuildTarget("server", NeLTargetServer)
printBuildTarget("tools", NeLTargetTools)
printBuildTarget("samples", NeLTargetSamples)
for pluginMax in NelTargetPluginMax:
	printBuildTarget("plugin_max/" + pluginMax, NelTargetPluginMax[pluginMax])
xplat = NeLTargets.get("XplatTools") if isinstance(NeLTargets, dict) else None
if xplat:
	print("  tools_xplat: " + xplat["Image"] + " (Docker, " + ", ".join(xplat["Tools"]) + ")")
else:
	print("  tools_xplat: NOT FOUND")

print()
if NeLConfig["Headless"] is True:
	print("Service dashboard: servdash_cli in the console (Headless)")
else:
	print("Service dashboard: servdash_gui (set Headless in .nel/config.json for servdash_cli)")

# Notifications

if not FoundDocker:
	print()
	print("NOTIFICATION: Docker Desktop is not running. It is recommended to install Docker Desktop, which is required to build server and client binaries for Linux targets. (Docker is not required if you only plan to develop locally on Windows.)")
elif NeedConfigureDocker():
	print()
	print("NOTIFICATION: There are Docker build environment images available for Ryzom Core which have not yet been built. Run the `configure_docker` script to build all available Docker images.")

# end of file
