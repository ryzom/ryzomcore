#!/usr/bin/python
# 
# \file b2_shard_data.py
# \brief Install shard data
# \date 2009-02-18 16:19GMT
# \author Jan Boon (Kaetemi)
# Python port of game data build pipeline.
# Install shard data
# 
# NeL - MMORPG Framework <https://wiki.ryzom.dev/>
# Copyright (C) 2009-2014  by authors
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU Affero General Public License as
# published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU Affero General Public License for more details.
#
# You should have received a copy of the GNU Affero General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.
# 

import time, sys, os, shutil, subprocess, re
sys.path.append("configuration")

if os.path.isfile("log.log"):
	os.remove("log.log")
log = open("log.log", "w")
from scripts import *
from buildsite_local import *
from tools import *

sys.path.append(WorkspaceDirectory)
from projects import *

# Log error
printLog(log, "")
printLog(log, "-------")
printLog(log, "--- Install to shard dev")
printLog(log, "-------")
printLog(log, time.strftime("%Y-%m-%d %H:%MGMT", time.gmtime(time.time())))
printLog(log, "")

# Find tools
PatchmanService = findTool(log, ToolDirectories, PatchmanServiceTool, ToolSuffix)
printLog(log, "")

mkPath(log, ShardDevDirectory)
mkPath(log, ShardDevDirectory + "/local")

printLog(log, ">>> Read development MySQL password from rc_mysql_password.txt <<<")
password = "shard"
passwordFile = os.path.join(ShardDevDirectory, "rc_mysql_password.txt")
if os.path.isfile(passwordFile):
	fi = open(passwordFile, 'r')
	password = fi.readline().strip()
	fi.close()

printLog(log, ">>> Generate shard dev local_db.cfg <<<")
cfg = open(ShardDevDirectory + "/local_db.cfg", "w")
cfg.write("DBNelUser = \"shard_dev\";\n")
cfg.write("DBNelPass = \"" + password + "\";\n")
cfg.write("DBRingUser = \"shard_dev\";\n")
cfg.write("DBRingPass = \"" + password + "\";\n")
cfg.flush()
cfg.close()
printLog(log, "")

printLog(log, ">>> Generate shard dev local.cfg <<<")
# rrdtool of the externals package, RC_RRDTOOL_DIR comes from .nel/path_config.bat
if os.name != "nt":
	# the rrdtool of the host (the rrdtool package), found in the PATH
	rrdToolPath = shutil.which("rrdtool")
	if not rrdToolPath:
		printLog(log, "WARNING rrdtool was not found in the PATH (install the rrdtool package), the services do not draw their graphs")
		rrdToolPath = ""
else:
	rrdToolDir = os.getenv("RC_RRDTOOL_DIR")
	if not rrdToolDir:
		printLog(log, "ERROR RC_RRDTOOL_DIR is not set, run this from the quick start (call .nel/path_config.bat first)")
		log.close()
		sys.exit(1)
	rrdToolPath = os.path.join(rrdToolDir, "bin", "rrdtool.exe").replace("\\", "/")
	if not os.path.isfile(rrdToolPath):
		printLog(log, "ERROR rrdtool was not found at " + rrdToolPath)
		log.close()
		sys.exit(1)
cfg = open(ShardDevDirectory + "/local.cfg", "w")
cfg.write("WindowStyle = \"WIN\";\n")
cfg.write("Paths += {\n")
cfg.write("	\"" + toCfgPath(ShardDevDirectory + "/local") + "\",\n")
cfg.write("	\"" + toCfgPath(DataCommonDirectory) + "\",\n")
cfg.write("	\"" + toCfgPath(DataShardDirectory) + "\",\n")
cfg.write("	\"" + toCfgPath(LeveldesignDirectory) + "\",\n")
cfg.write("	\"" + toCfgPath(WorldEditorFilesDirectory) + "\",\n")
for dir in InstallShardDataDirectories:
	mkPath(log, ShardInstallDirectory + "/" + dir)
	cfg.write("	\"" + toCfgPath(ShardInstallDirectory + "/" + dir) + "\",\n")
for multiDir in InstallShardDataMultiDirectories:
	dstDir = multiDir[0]
	mkPath(log, ShardInstallDirectory + "/" + dstDir)
	cfg.write("	\"" + toCfgPath(ShardInstallDirectory + "/" + dstDir) + "\",\n")
cfg.write("};\n")
if rrdToolPath != "":
	cfg.write("RRDToolPath = \"" + rrdToolPath + "\";\n")
cfg.write("StartCommands += {\n")
cfg.write("	// \"gw_aes.transportRemove aes_l3c\",\n")
cfg.write("};\n")
cfg.write("NegFiltersWarning += {\n")
cfg.write("	\"already inserted from\",\n")
cfg.write("};\n")
cfg.write("// Allow player to stay connected to FS when services go down\n")
cfg.write("DontNeedBackend = 1;\n")
cfg.flush()
cfg.close()
printLog(log, "")

if not os.path.exists(ShardDevDirectory  + "/aes_state.txt"):
	printLog(log, ">>> Generate shard dev aes_state.txt <<<")
	f = open(ShardDevDirectory + "/aes_state.txt", "w")
	f.write("ShardOrders unifier so_autostart_off\n")
	f.write("ShardOrders mainland so_autostart_off\n")
	f.write("ShardOrders ring so_autostart_off\n")
	f.flush()
	f.close()
	printLog(log, "")

mkPath(log, ShardDevDirectory + "/ras")
if not os.path.exists(ShardDevDirectory  + "/ras/as_state.txt"):
	printLog(log, ">>> Generate shard dev as_state.txt <<<")
	f = open(ShardDevDirectory + "/ras/as_state.txt", "w")
	f.write("ShardOrders unifier so_autostart_off\n")
	f.write("ShardOrders mainland so_autostart_off\n")
	f.write("ShardOrders ring so_autostart_off\n")
	f.flush()
	f.close()
	printLog(log, "")

for execDir in InstallShardDataExecutables:
	dstDir = execDir[0]
	mkPath(log, PatchmanCfgDefaultDirectory)
	mkPath(log, InstallDirectory)
	mkPath(log, ShardDevDirectory + "/live/" + dstDir)
	printLog(log, "SHARD PACKAGE " + dstDir)
	copyFileListNoTreeIfNeeded(log, PatchmanCfgDefaultDirectory, ShardDevDirectory + "/live/" + dstDir, execDir[2])
	copyFileListNoTreeIfNeeded(log, InstallDirectory, ShardDevDirectory + "/live/" + dstDir, execDir[3])
	for cfgName in execDir[2]:
		cfgPath = ShardDevDirectory + "/live/" + dstDir + "/" + cfgName
		found = False
		with open(cfgPath, "r", encoding="utf-8", errors="surrogateescape") as f:
			for l in f:
				if "Paths += {" in l:
					found = True
		if not found:
			with open(cfgPath, "a", encoding="utf-8", errors="surrogateescape") as cfg:
				cfg.write("\n")
				cfg.write("Paths += {\n")
				cfg.write("	\"" + toCfgPath(ShardDevDirectory + "/live/" + dstDir) + "\",\n")
				cfg.write("};\n")
				cfg.write("\n")
				cfg.flush()
		elif os.name != "nt":
			# the Paths entry of an earlier run names the folder with the real path of the host that made it
			wanted = toCfgPath(ShardDevDirectory + "/live/" + dstDir)
			with open(cfgPath, "rb") as f:
				cfgData = f.read()
			newCfgData = re.sub(rb'"[^"\r\n]*/pipeline/shard_dev/live/' + re.escape(dstDir.encode("utf-8")) + rb'"', b'"' + wanted.encode("utf-8") + b'"', cfgData)
			if newCfgData != cfgData:
				printLog(log, "REWRITE " + cfgPath)
				with open(cfgPath, "wb") as f:
					f.write(newCfgData)
printLog(log, "")


if PatchmanService == "":
	toolLogFail(log, PatchmanServiceTool, ToolSuffix)
else:
	mkPath(log, PatchmanDevDirectory)
	cwDir = os.getcwd().replace("\\", "/")
	os.chdir(PatchmanDevDirectory)
	if os.path.isfile("log.log"):
		os.remove("log.log")
	subprocess.call([ PatchmanService, "-C.", "-L." ])
	if os.path.isfile("log.log"):
		f = open("log.log", "r", encoding="utf-8", errors="replace")
		for l in f:
			printLog(log, l.rstrip())
		f.close()
	os.chdir(cwDir)
	printLog(log, "")

log.close()
if os.path.isfile("b3_shard_dev.log"):
	os.remove("b3_shard_dev.log")
shutil.copy("log.log", time.strftime("%Y-%m-%d-%H-%M-GMT", time.gmtime(time.time())) + "_shard_dev.log")
shutil.move("log.log", "b3_shard_dev.log")
