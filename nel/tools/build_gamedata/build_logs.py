#!/usr/bin/python
#
# Collect, back up or clean the logs of the game data build
#
# 	build_logs.py collect             copy the logs to ./logs
# 	build_logs.py backup              archive ./logs
# 	build_logs.py backup --snapshots  archive ./logs/snapshots only
# 	build_logs.py clean               list the logs that would be removed
# 	build_logs.py clean --apply       remove them from the build directory
#
# 	logs/                        latest log of each step
# 	logs/snapshots/<step>/       YYYY-MM-DD-HH-MM-GMT_<step>.log
# 	logs/processes/<process>/    logs of each process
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

import os
import sys
import time
import shutil
import argparse
from pathlib import Path

sys.path.append("configuration")
import scripts
try:
    from buildsite_local import ScriptDirectory
except ImportError:
    print(f"ERROR: The build pipeline has not been configured yet")
    sys.exit(1)


LOGS = Path.cwd() / "logs"
BUILD = Path(ScriptDirectory)


def find_logs():
	if not BUILD.is_dir():
		sys.exit(f"ERROR {BUILD} not found, source path_config inside .nel directory first")

	return sorted([*BUILD.glob("*.log"), *BUILD.glob("processes/**/*.log")])


def collect():
	logs = [log for log in find_logs() if log != BUILD / "log.log"]
	missed = 0
	for log in logs:
		folder = log.parent.relative_to(BUILD)
		if log.match("????-??-??-??-??-GMT_*.log"):
			folder = Path("snapshots", log.stem.split("-GMT_")[1])

		dst = LOGS / folder / log.name
		dst.parent.mkdir(parents=True, exist_ok=True)
		try:
			shutil.copy2(log, dst)
		except FileNotFoundError:
			missed += 1

	print(f"{len(logs) - missed} logs collected in {LOGS}")

	if missed or (BUILD / "log.log").exists():
		print("WARNING a build is running, collect again when it is finished")


def backup(snapshots):
	src = LOGS / "snapshots" if snapshots else LOGS
	if not src.is_dir():
		sys.exit(f"ERROR {src} not found, collect the logs first")

	name = time.strftime("%Y-%m-%d-%H-%M-GMT", time.gmtime()) + f"_{src.name}"
	print(shutil.make_archive(LOGS.with_name(name), "gztar", LOGS.parent, src.relative_to(LOGS.parent)))


def clean(apply):
	logs = find_logs()
	# safeguard against running build
	if apply and (BUILD / "log.log").exists():
		sys.exit(f"ERROR a build is running, if not remove {BUILD / 'log.log'}")

	for log in logs:
		print(log)
		if apply:
			log.unlink(missing_ok=True)

	print(f"{len(logs)} logs removed" if apply else f"{len(logs)} logs to remove, use --apply")


if __name__ == "__main__":
	parser = argparse.ArgumentParser(description="Collect, back up or clean the logs of the game data build")
	actions = parser.add_subparsers(dest="action", required=True)
	actions.add_parser("collect", help="copy the logs to ./logs")
	actions.add_parser("backup", help="archive ./logs").add_argument("--snapshots", action="store_true", help="only ./logs/snapshots")
	actions.add_parser("clean", help="list the logs to remove").add_argument("--apply", action="store_true", help="remove them")
	args = parser.parse_args()

	os.umask(0o027)

	if args.action == "collect":
		collect()
	elif args.action == "backup":
		backup(args.snapshots)
	else:
		clean(args.apply)
