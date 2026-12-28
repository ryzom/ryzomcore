#!/usr/bin/python
# 
# \file 2_build.py
# \brief Run all build processes
# \date 2009-02-18 09:22GMT
# \author Jan Boon (Kaetemi)
# Python port of game data build pipeline.
# Run all build processes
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

import time, sys, os, shutil, subprocess, argparse, runpy
sys.path.append("configuration")

parser = argparse.ArgumentParser(description='Ryzom Core - Build Gamedata - Build')
# parser.add_argument('--haltonerror', '-eh', action='store_true')
parser.add_argument('--includeproject', '-ipj', nargs='+')
parser.add_argument('--excludeproject', '-epj', nargs='+')
parser.add_argument('--includeprocess', '-ipc', nargs='+')
parser.add_argument('--excludeprocess', '-epc', nargs='+')
args = parser.parse_args()

if not args.includeproject == None and not args.excludeproject == None:
	print("ERROR --includeproject cannot be combined with --excludeproject, exit.")
	sys.exit()

if not args.includeprocess == None and not args.excludeprocess == None:
	print("ERROR --includeprocess cannot be combined with --excludeprocess, exit.")
	sys.exit()

if os.path.isfile("log.log"):
	os.remove("log.log")
log = open("log.log", "w")
from scripts import *
from buildsite_local import *
from tools import *

sys.path.append(WorkspaceDirectory)
from projects import *

NeLWorkspaceDir = None
if NeLConfigDir:
	NeLWorkspaceDir = os.path.join(NeLConfigDir, "workspace")

# Log error
printLog(log, "")
printLog(log, "-------")
printLog(log, "--- Run the build processes")
printLog(log, "-------")
printLog(log, time.strftime("%Y-%m-%d %H:%MGMT", time.gmtime(time.time())))
printLog(log, "")

# The projects build one after the other, but one ligo, zone or ig uses 1 thread and one ai_wmap 1 to 3: they are taken out
# of the projects, and run for all of them together.
# - ligo, zone and ig: the continents stop before each of them, and go on when it is built for all. The ecosystems have ligo
#   too, but it does nothing there, and the continents read their files: they are built before.
# - ai_wmap: when the rest is built. The processes that read its files come after it.
# - cartographer: after ai_wmap, a map draws its islands with 1 thread.
ContinentProcesses = [ "ligo", "zone", "ig" ]
ContinentProjects = "continents/"
AiWmapProcess = "ai_wmap"
CartographerProcess = "cartographer"
CartographerMemory = 9500 # MB for one map, r2_lakes takes 9000
LateProcesses = [ "pz" ]

def isProcessIncluded(processName):
	return (args.includeprocess == None or processName in args.includeprocess) and (args.excludeprocess == None or not processName in args.excludeprocess)

def getProjectDirectory(projectName):
	if os.path.isfile(os.path.join(os.path.join(NeLWorkspaceDir, projectName), "process.py")):
		return os.path.abspath(os.path.join(NeLWorkspaceDir, projectName).replace("\\", "/"))
	return os.path.abspath(WorkspaceDirectory + "/" + projectName)

def getProjectProcesses(projectName):
	try:
		return runpy.run_path(os.path.join(getProjectDirectory(projectName), "process.py")).get("ProcessToComplete", [ ])
	except Exception as e:
		printLog(log, "<" + projectName + "> " + str(e))
		return [ ]

def appendLog(projectName, path):
	try:
		projectLog = open(path, "r", errors="replace")
		projectLogData = projectLog.read()
		projectLog.close()
		log.write(projectLogData)
	except Exception as e:
		printLog(log, "<" + projectName + "> " + str(e))

def buildProject(projectName, processArgs):
	printLog(log, "PROJECT " + projectName)
	os.putenv("NELBUILDACTIVEPROJECT", getProjectDirectory(projectName))
	os.chdir("processes")
	try:
		subprocess.call([ sys.executable, "2_build.py" ] + processArgs)
	except Exception as e:
		printLog(log, "<" + projectName + "> " + str(e))
	os.chdir("..")
	appendLog(projectName, "processes/log.log")

# Build the processes of a project that come before this one, and return those that are left
def buildUntil(projectName, processNames, untilProcess):
	index = len(processNames)
	if untilProcess in processNames:
		index = processNames.index(untilProcess)
	if index > 0:
		buildProject(projectName, [ "--includeprocess" ] + processNames[:index])
	return processNames[index:]

# The size of the global retriever is a good measure of the work, zorai and tryker take 40 times longer than kitiniere
def getMapSize(projectName):
	size = 0
	try:
		dirPath = ExportBuildDirectory + "/" + projectName + "/rbank_output"
		for fileName in os.listdir(dirPath):
			if fileName.lower().endswith(".gr"):
				size += os.stat(dirPath + "/" + fileName).st_size
	except OSError:
		pass
	return size

# The memory that programs can still use, in MB
def getAvailableMemory():
	try:
		with open("/proc/meminfo", "r") as f:
			for line in f:
				if line.startswith("MemAvailable:"):
					return int(line.split()[1]) // 1024
	except OSError:
		pass
	return 0 # not known: one project at a time

# Run one process for all these projects, several together, each one in its own folder
def buildParallel(processName, projectNames):
	processDir = os.path.abspath("processes/" + processName)
	workDir = processDir + "/work"
	# A map uses 2 threads on average in ai_wmap, and ligo writes 3 GB: more together would wait for the disk
	limit = max(1, processLimit // 2)
	if processName == CartographerProcess: # it loads the landscape and all the textures
		limit = max(1, min(limit, getAvailableMemory() // CartographerMemory))
	def start(projectName, scriptArgs, output, startDir):
		# the scripts look for the configuration from their own folder
		env = dict(os.environ, NELBUILDACTIVEPROJECT=getProjectDirectory(projectName), PYTHONPATH=os.path.abspath("configuration"))
		if processName != AiWmapProcess: # the jobs of all the maps together stay under the limit
			env["RC_PARALLEL_FILES"] = str(max(1, processLimit // limit))
		return subprocess.Popen([ sys.executable, processDir + "/2_build.py" ] + scriptArgs, cwd=startDir, env=env, stdout=output, stderr=subprocess.STDOUT)

	printLog(log, "PARALLEL PROCESS " + processName + ": " + str(len(projectNames)) + " projects, " + str(limit) + " together")
	shutil.rmtree(workDir, ignore_errors=True)
	os.makedirs(workDir)

	if processName == AiWmapProcess: # the packed sheets are the same for all, only one may write them
		start(projectNames[0], [ "--sheets" ], None, processDir).wait()

	waiting = sorted(projectNames, key=getMapSize, reverse=True) # the longest first, or the end waits for them alone
	running = [ ]
	finished = [ ]
	while waiting or running:
		while waiting and len(running) < limit:
			projectName = waiting.pop(0)
			projectWorkDir = workDir + "/" + projectName.replace("/", "_")
			os.makedirs(projectWorkDir)
			output = open(projectWorkDir + "/output.log", "w")
			print("START " + projectName + " " + processName, flush=True)
			if processName == AiWmapProcess: # it goes to its folder itself
				proc = start(projectName, [ "--work", projectWorkDir ], output, processDir)
			else:
				proc = start(projectName, [ ], output, projectWorkDir)
			running.append([ projectName, projectWorkDir, output, time.time(), proc ])
		for job in running[:]:
			projectName, projectWorkDir, output, startTime, proc = job
			if proc.poll() is None:
				continue
			running.remove(job)
			output.close()
			seconds = int(time.time() - startTime)
			result = "DONE"
			if proc.returncode != 0:
				result = "FAIL"
			finished.append([ startTime, projectName, projectWorkDir, proc.returncode, "%s %s %s in %d:%02d" % (result, projectName, processName, seconds // 60, seconds % 60) ])
			print("%s (%d/%d)" % (finished[-1][4], len(finished), len(projectNames)), flush=True)
		time.sleep(0.05)

	for startTime, projectName, projectWorkDir, returnCode, result in sorted(finished):
		log.write("PROJECT " + projectName + "\nPROCESS " + processName + "\n")
		appendLog(projectName, projectWorkDir + "/log.log")
		log.write(result + "\n")
		if returnCode == 0:
			shutil.rmtree(projectWorkDir, ignore_errors=True)
		else:
			printLog(log, "FAIL " + projectName + " " + processName + " (exit code " + str(returnCode) + "), see " + projectWorkDir)

# The processes left for after the projects
delayed = [ ]
if isProcessIncluded(AiWmapProcess):
	delayed = [ AiWmapProcess ] + LateProcesses
if isProcessIncluded(CartographerProcess):
	delayed += [ CartographerProcess ]

processArgs = [ ]
if not args.includeprocess == None:
	processArgs = [ "--includeprocess" ] + [ processName for processName in args.includeprocess if not processName in delayed ]
elif not args.excludeprocess == None or delayed:
	processArgs = [ "--excludeprocess" ] + (args.excludeprocess or [ ]) + delayed

# For each project
projects = [ ]
continents = [ ] # those that wait for ligo, zone or ig, and the processes that they still have to build
for projectName in ProjectsToProcess:
	if ((args.includeproject == None or projectName in args.includeproject) and (args.excludeproject == None or not projectName in args.excludeproject)):
		projects.append(projectName)
		projectProcesses = [ ]
		if projectName.startswith(ContinentProjects):
			projectProcesses = [ processName for processName in getProjectProcesses(projectName) if isProcessIncluded(processName) and not processName in delayed ]
		firstProcesses = [ processName for processName in ContinentProcesses if processName in projectProcesses ]
		if firstProcesses:
			continents.append([ projectName, buildUntil(projectName, projectProcesses, firstProcesses[0]) ])
		elif processArgs != [ "--includeprocess" ]: # there is something else than the processes left for later
			buildProject(projectName, processArgs)
	else:
		printLog(log, "IGNORE PROJECT " + projectName)

for processName in ContinentProcesses:
	parallelProjects = [ ]
	for continent in continents:
		if processName in continent[1]:
			parallelProjects.append(continent[0])
			continent[1] = buildUntil(continent[0], continent[1], processName)[1:]
	if parallelProjects:
		buildParallel(processName, parallelProjects)
for projectName, nextProcesses in continents:
	buildUntil(projectName, nextProcesses, None)

if delayed:
	projectProcesses = { projectName: getProjectProcesses(projectName) for projectName in projects }
	for processName in [ AiWmapProcess, CartographerProcess ]:
		parallelProjects = [ projectName for projectName in projects if processName in delayed and processName in projectProcesses[projectName] ]
		if parallelProjects:
			buildParallel(processName, parallelProjects)
	for projectName in projects:
		late = [ processName for processName in LateProcesses if processName in delayed and processName in projectProcesses[projectName] and isProcessIncluded(processName) ]
		if late:
			buildProject(projectName, [ "--includeprocess" ] + late)
printLog(log, "")

log.close()
if os.path.isfile("2_build.log"):
	os.remove("2_build.log")
shutil.copy("log.log", time.strftime("%Y-%m-%d-%H-%M-GMT", time.gmtime(time.time())) + "_build.log")
shutil.move("log.log", "2_build.log")
