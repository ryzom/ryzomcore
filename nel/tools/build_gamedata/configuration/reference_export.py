#!/usr/bin/python
#
# \file reference_export.py
# \brief Fetch the reference export made with the modelling program
#
# NeL - MMORPG Framework <https://wiki.ryzom.dev/>
# Copyright (C) 2009-2022  by authors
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

# Where no export tool for the max files is enabled (no modelling program and Experimental.DirectMaxExporters
# off in .nel/config.json), the pipeline uses the exports that are already in pipeline/export. This fetches a
# reference export (214 MiB to download, 1.1 GiB extracted, 27046 files) and extracts it there. The archive
# holds the layout of the export folder: common/, ecosystems/ and continents/ at the top.
# Existing files are never overwritten.

import os, sys, shutil, subprocess, urllib.request

ReferenceExportUrl = "http://cdn.ryzom.dev/core/reference_export_max9_e0f3c7f04e.7z"
ReferenceExportName = "reference_export_max9_e0f3c7f04e.7z"

def findSevenZip():
	for name in [ "7zz", "7z", "7za", "7zr" ]:
		path = shutil.which(name)
		if path:
			return path
	for path in [ "C:/Program Files/7-Zip/7z.exe", "C:/Program Files (x86)/7-Zip/7z.exe" ]:
		if os.path.isfile(path):
			return path
	return None

# True when the export folder holds nothing of the exports made from the max files
def exportHasMaxExports(exportDir):
	return os.path.isdir(os.path.join(exportDir, "common", "characters", "shape_not_optimized")) or os.path.isdir(os.path.join(exportDir, "ecosystems"))

def fetchReferenceExport(log, exportDir, downloadDir):
	sevenZip = findSevenZip()
	if not sevenZip:
		log.write("ERROR 7-Zip was not found (7z, 7zz or 7za in the PATH; on Debian and Ubuntu: apt install p7zip-full)\n")
		print("ERROR 7-Zip was not found (7z, 7zz or 7za in the PATH; on Debian and Ubuntu: apt install p7zip-full)")
		return False
	os.makedirs(downloadDir, exist_ok=True)
	archive = os.path.join(downloadDir, ReferenceExportName)
	if not os.path.isfile(archive):
		print("Downloading " + ReferenceExportUrl)
		urllib.request.urlretrieve(ReferenceExportUrl, archive + ".part")
		os.replace(archive + ".part", archive)
	os.makedirs(exportDir, exist_ok=True)
	print("Extracting " + archive + " to " + exportDir)
	# -aos: skip the files that exist
	res = subprocess.call([ sevenZip, "x", "-aos", "-y", "-o" + exportDir, archive ])
	return res == 0
