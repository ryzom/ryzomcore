#!/usr/bin/env python3
#
# Report on the game data build
#
# 	build_report.py                    read ./logs
# 	build_report.py LOG_DIR            read another directory
# 	build_report.py [LOG_DIR] --shard  also report on the services of shard_dev
# 	build_report.py --json FILE        export everything to FILE, with the full lists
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
import re
import sys
import json
import stat
import signal
import argparse
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from datetime import datetime, timedelta, timezone
from pathlib import Path

sys.path.append("configuration")
try:
	from scripts import NeLRootDir
except ImportError:
	print(f"ERROR: The build pipeline has not been configured yet")
	sys.exit(1)


ROOT = Path(NeLRootDir)
PIPELINE = ROOT / "pipeline"
STEPS = ["setup", "export", "build", "install", "worldedit_data", "client_dev", "shard_data", "shard_dev"]
COPY_STEPS = ["install", "worldedit_data", "client_dev", "shard_data"]

# every file of the sources must have its output: process, sources, output
OUTPUTS = [
	("map", ["map_export/.png"], "map/.dds"),
	("map", ["map_export/.tga"], "map/.dds"),
	("shape", ["shape_not_optimized/.shape"], "shape_optimized/.shape"),
	("anim", ["anim_export/.anim"], "anim/.anim"),
	("zone", ["zone/.zone"], "zone_weld/.zonew"),
	("zone", ["zone/.zone"], "zone_depend/.depend"),
	("zone_light", ["zone_weld/.zonew"], "zone_lighted/.zonel"),
	("zone_light", ["ig_land/.ig", "zone/.zone"], "zone_lighted_ig_land/.ig"),
	("ig_light", ["ig_other/.ig"], "ig_other_lighted/.ig"),
	("rbank", ["zone_weld/.zonew"], "rbank_smooth/.lr"),
]

# the outputs have other names than the source: process, source, output, number of outputs
FOLDER_OUTPUTS = [
	("ai_wmap", "rbank_output/.rbank", "ai_wmap/.cwmap2", 3),
	("farbank", "smallbank/.smallbank", "farbank/.farbank", 4),
]

LEVELS = [
	("fail", re.compile(r"^FAIL|^TOOL NOT FOUND|Traceback|\bAbort|\bAST\b")),
	("error", re.compile(r"\bERR(OR)?\b|Exception will be")),
	("warn", re.compile(r"\bWRN\b|\bWARN(ING)?\b|^MISSING|^FILE NOT FOUND")),
]

SUSPECT = re.compile(r"FAIL|NOT FOUND|Traceback|Abort|Exception|AST|ERR|WRN|WARN|MISSING")
COLOR = re.compile(r"\x1b\[[\d;]*m")
NEL_HEADER = re.compile(r"^.*?\.(?:cpp|h) \d+ .*?: ")
FILE_NAME = re.compile(r"[\w\-]+\.(?:shape|clod|anim|skel|ig|cmb|ps|depend|tga|png|dds|pacs_prim|primitive)\b")
ZONE_NAME = re.compile(r"\d+_[a-z]{2}\.", re.I)
SECRET = re.compile(r"(?i)(passw\w*|pwd).*")
REPEATED = re.compile(r"\d{4}/\d\d/\d\d [\d:]{8} \S+ (DBG|INF|WRN|ERR|AST|STT) ")  # NeL logs some lines twice, in two formats
STAMP = re.compile(r"(\d{4}-\d\d-\d\d) (\d\d:\d\d)GMT$")
TOOK = re.compile(r"(?:DONE|FAIL) \S+ \S+ in (\d+):(\d\d)$")  # a project that was built together with others
SERVICE = re.compile(r"(\d{4}/\d\d/\d\d \d\d:\d\d:\d\d).*Starting Service '(\w+)'.*compiled (.+?)\s*$")


def level_of(line):
	if SUSPECT.search(line) and not REPEATED.match(line):
		return next((name for name, regex in LEVELS if regex.search(line)), None)


def kind_of(line):
	"""The message without its names and numbers, to group the similar ones"""
	if m := re.search(r"\bAST\b.* (\w+\.(?:cpp|h)) (\d+) .*?: (.*)", line):
		return f"assert {m[1]}:{m[2]} {m[3]}"

	line = SECRET.sub(r"\1 ***", NEL_HEADER.sub("", line))
	line = re.sub(r"'[^']*'|\"[^\"]*\"|\S*/\S+|[\w\-]+\.\w{2,9}\b", "*", line)
	line = re.sub(r"\b\d+_[A-Za-z]{2}\b", "ZONE", line)  # the letters too, or there is one kind for each column of zones
	return re.sub(r"\d+", "N", line).strip()


def count_line(found, level, line):
	"""Add a line to the levels and to the kinds of a section or of a service"""
	found["levels"][level] += 1
	kind = found["kinds"].setdefault((level, kind_of(line)), {"count": 0, "example": SECRET.sub(r"\1 ***", line)})
	kind["count"] += 1


def parse_run(job):
	"""Read one log: totals, and one section for each project and process"""
	path, step, end = job
	run = {"step": step, "log": path.name, "end": end, "start": None, "lines": 0, "levels": Counter(), "copies": {}, "skipped": 0, "projects": set()}
	sections = defaultdict(lambda: {"time": timedelta(), "took": None, "levels": Counter(), "kinds": {}, "names": set(), "copied": 0, "skipped": 0})
	project = process = last = None
	key = (None, None)
	with open(path, encoding="utf-8", errors="replace") as log:
		for line in log:
			run["lines"] += 1
			line = COLOR.sub("", line.rstrip())
			if line.startswith(("DONE ", "FAIL ")) and (m := TOOK.match(line)):
				sections[project, process]["took"] = timedelta(minutes=int(m[1]), seconds=int(m[2]))

			if line.startswith("PROJECT "):
				project, process = line[8:], None
				run["projects"].add(project)

			elif line.startswith("PROCESS "):
				process = line[8:]

			elif line.startswith("SKIP "):
				run["skipped"] += 1
				sections[project, process]["skipped"] += 1

			elif line.startswith("/") and " -> " in line:
				source, dest = line.split(" -> ", 1)
				run["copies"][source, dest] = None
				sections[project, process]["copied"] += 1

			elif stamp := STAMP.match(line):
				now = datetime.strptime(" ".join(stamp.groups()), "%Y-%m-%d %H:%M").replace(tzinfo=timezone.utc)
				run["start"] = run["start"] or now
				if last:
					sections[key]["time"] += now - last
				last, key = now, (project, process)

			elif level := level_of(line):
				run["levels"][level] += 1
				section = sections[project, process]
				count_line(section, level, line)
				section["names"].update(n for n in FILE_NAME.findall(line) if not ZONE_NAME.match(n))
	if last:
		sections[key]["time"] += max(end - last, timedelta())

	run["start"] = run["start"] or end
	run["copies"] = list(run["copies"])
	run["sections"] = {k: s for k, s in sections.items() if k[1]}
	return run


def latest_sections(runs):
	"""The latest section of each step, project and process, the ones that only skipped do not replace the others"""
	latest = {}
	for run in runs:
		for key, section in run["sections"].items():
			idle = section["skipped"] and not section["copied"] and not section["levels"]["fail"] + section["levels"]["error"]
			if not idle or (run["step"], *key) not in latest:
				latest[run["step"], *key] = section

	return latest


def parse_service(folder):
	"""Read the logs of one service, from its last start"""
	service = {"name": folder.name, "id": "", "start": None, "compiled": "", "last": None, "lines": 0, "levels": Counter(), "kinds": {}}
	service["state"] = next((f.read_text().strip() for f in folder.glob(folder.name + ".state")), "?")
	service["alive"] = any(Path("/proc", f.read_text().strip() or "none").is_dir() for f in folder.glob("pid.state"))
	for path in [*sorted(folder.glob("log[0-9]*.log")), folder / "log.log"]:
		with open(path, encoding="utf-8", errors="replace") as log:
			for line in log:
				if "Starting Service" in line and (m := SERVICE.match(line)):
					start = datetime.strptime(m[1], "%Y/%m/%d %H:%M:%S").astimezone(timezone.utc)
					service.update(start=start, id=m[2], compiled=m[3], lines=0, levels=Counter(), kinds={})

				service["lines"] += 1
				if level := level_of(line):
					count_line(service, level, line)

		service["last"] = datetime.fromtimestamp(path.stat().st_mtime, timezone.utc)
	return service


# display

def paint(text, color):
	return f"\x1b[{color}m{text}\x1b[0m" if sys.stdout.isatty() else str(text)


def title(text):
	print("\n" + paint(f"== {text} ".ljust(100, "="), 1))


def table(header, rows):
	"""Print the columns, the first one on the left and the numbers on the right"""
	rows = [[f"{c:,}" if isinstance(c, int) else str(c) for c in row] for row in rows]
	widths = [max(map(len, column)) for column in zip(header, *rows)]
	for i, row in enumerate([header, *rows]):
		line = "  ".join(c.ljust(w) if n == 0 else c.rjust(w) for n, (c, w) in enumerate(zip(row, widths)))
		print("  " + (paint(line, 2) if i == 0 else line))


def duration(time):
	minutes = int(time.total_seconds() // 60)
	return f"{minutes // 60}h{minutes % 60:02}" if minutes >= 60 else f"{minutes}m" if minutes else "<1m"


def date(time):
	return f"{time:%Y-%m-%d %H:%M}" if time else "-"


def some(names, count=4):
	names = sorted(names)
	return ", ".join(names[:count]) + (f" and {len(names) - count} more" if len(names) > count else "")


def levels(counter):
	return {level: counter[level] for level, _ in LEVELS}


def files_of(paths):
	"""The regular files with their stat, a running build may remove some meanwhile"""
	for path in paths:
		try:
			info = path.stat()
		except FileNotFoundError:
			continue
		if stat.S_ISREG(info.st_mode):
			yield path, info


class Checks:
	COLORS = {"FAIL": 31, "WARN": 33, "OK": 32, "INFO": 36}

	def __init__(self):
		self.done = []

	def add(self, level, area, text, items=(), show=4):
		"""Print a check with the first items, and keep them all"""
		items = sorted(items)
		self.done.append({"level": level, "area": area, "text": text, "items": items})
		print(f"  {paint(level.ljust(4), self.COLORS[level])}  {area}: {text}" + (f": {some(items, show)}" if items else ""))

	def count(self):
		return {level: sum(check["level"] == level for check in self.done) for level in self.COLORS}


# reports

def find_runs(log_dir):
	"""The logs of snapshots/<step>, those at the root of the logs are copies of the latest ones"""
	return [(path, path.parent.name, datetime.strptime(path.name[:16], "%Y-%m-%d-%H-%M").replace(tzinfo=timezone.utc))
		for path in sorted(log_dir.glob("snapshots/*/????-??-??-??-??-GMT_*.log"))]


def steps_of(runs):
	latest = {run["step"]: run for run in runs}
	return [{
		"step": run["step"], "log": run["log"], "latest": run is latest[run["step"]], "start": run["start"], "end": run["end"],
		"time": run["end"] - run["start"], "projects": sorted(run["projects"]), "lines": run["lines"], **levels(run["levels"]),
		"copied": len(run["copies"]), "skipped": run["skipped"],
	} for run in runs]


def processes_of(runs, sections):
	"""The time of each process over the runs, and the levels of its latest sections

	The times between the stamps add up to the time of the process, also when its projects are built together. The time
	of one project is then the one written at its end."""
	times = defaultdict(list)
	for run in runs:
		spent = defaultdict(timedelta)
		for (_, process), section in run["sections"].items():
			spent[process] += section["time"]

		for process, time in spent.items():
			times[run["step"], process].append((run["end"], time))

	rows = []
	for (step, process), history in times.items():
		found = {project: s for (st, project, pr), s in sections.items() if (st, pr) == (step, process)}
		end, time = max(history)
		rows.append({
			"step": step, "process": process, "longest": max(time for _, time in history), "last": time, "last_run": end,
			**levels(sum((s["levels"] for s in found.values()), Counter())),
			"projects": [{"project": project, "time": s["time"] if s["took"] is None else s["took"], **levels(s["levels"])} for project, s in found.items()],
		})
	return sorted(rows, key=lambda row: row["longest"], reverse=True)


def messages_of(found):
	"""All the kinds of messages of (where, project, kinds), the worst first"""
	messages = {}
	for where, project, kinds in found:
		for (level, kind), seen in kinds.items():
			message = messages.setdefault((where, level, kind), {
				"where": where, "level": level, "message": kind, "count": 0, "projects": set(), "example": seen["example"]})
			message["count"] += seen["count"]
			message["projects"].update([project] if project else [])

	rank = [level for level, _ in LEVELS]
	return sorted(messages.values(), key=lambda m: (rank.index(m["level"]), -m["count"]))


def disk_usage():
	rows = []
	for name in ["export", "install", "shard", "shard_dev", "client_dev"]:
		found = [info for _, info in files_of((PIPELINE / name).rglob("*"))]
		if found:
			newest = datetime.fromtimestamp(max(info.st_mtime for info in found), timezone.utc)
			rows.append({"directory": name, "files": len(found), "bytes": sum(info.st_size for info in found), "newest": newest})
	return rows


def print_steps(steps):
	title("STEPS, latest run")
	runs = Counter(step["step"] for step in steps)
	table(["step", "finished", "time", "runs", "projects", "lines", "fail", "error", "warn", "copied", "skipped"], [
		[s["step"], date(s["end"]), duration(s["time"]), runs[s["step"]], len(s["projects"]) or "-", s["lines"], s["fail"], s["error"], s["warn"], s["copied"], s["skipped"]]
		for s in sorted(steps, key=lambda s: STEPS.index(s["step"]) if s["step"] in STEPS else 99) if s["latest"]])


def print_processes(processes):
	title("TIME OF EACH PROCESS")
	shown = [p for p in processes if p["longest"] >= timedelta(minutes=1) or p["fail"] + p["error"]]
	table(["process", "longest", "last", "last run", "projects", "fail", "error", "warn"], [
		[f"{p['step']} {p['process']}", duration(p["longest"]), duration(p["last"]), date(p["last_run"]), len(p["projects"]), p["fail"], p["error"], p["warn"]]
		for p in shown])
	print(f"  {len(processes) - len(shown)} more took under a minute without any error")


def print_messages(messages, name):
	title(f"{name}, main failures and errors")
	messages = [m for m in messages if m["level"] != "warn"]
	for m in messages[:12]:
		print(f"  {m['count']:7,}  {paint(m['level'].ljust(5), 31)}  {m['where']:15}  {m['message'][:84]}")
	print(f"  {max(len(messages) - 12, 0)} more kinds" if messages else "  none")


def print_disk(rows):
	title("FILES ON DISK")
	table(["directory", "files", "size", "newest file"], [
		[row["directory"], row["files"], f"{row['bytes'] / 1e9:.1f} GB", date(row["newest"])] for row in rows])


def print_services(services):
	title("SHARD SERVICES, since their last start")
	table(["service", "id", "state", "started", "last log", "compiled", "lines", "fail", "error", "warn"], [
		[s["name"], s["id"], s["state"], date(s["start"]), date(s["last"]), s["compiled"], s["lines"], *levels(s["levels"]).values()] for s in services])


def check_steps(checks, latest):
	for step in STEPS:
		if step not in latest:
			checks.add("WARN", "steps", f"no log of {step}, it did not run to the end")

	for before, step in [("export", "build"), ("build", "install"), *(("install", s) for s in STEPS[4:7])]:
		if before in latest and step in latest and latest[step]["end"] < latest[before]["end"]:
			checks.add("WARN", "steps", f"{step} ({date(latest[step]['end'])}) is older than {before} ({date(latest[before]['end'])})")


def check_outputs(checks):
	def files(project, kind):
		folder, extension = kind.split("/")
		found = (f for f in (project / folder).glob("*") if f.name.lower().endswith(extension))
		return {path.name[:-len(extension)]: info.st_mtime for path, info in files_of(found)}

	def projects(kind):
		return sorted(folder.parent for folder in PIPELINE.glob(f"export/*/*/{kind.split('/')[0]}"))

	for project in projects("zone/.zone"):
		if project.parent.name == "continents" and not files(project, "zone/.zone"):
			checks.add("FAIL", "zone", f"{project.name} has no zone at all")

	for process, sources, output in OUTPUTS:
		total, good, stale = 0, True, []
		for project in projects(sources[0]):
			made, *needed = [files(project, kind) for kind in [output, *sources]]
			wanted = set.intersection(*map(set, needed))
			missing = wanted - set(made)
			lower = set(map(str.lower, made))
			case = {name for name in missing if name.lower() in lower}
			total += len(wanted)
			stale += [f"{project.name}/{name}" for name in wanted & set(made) if made[name] < max(source[name] for source in needed)]
			for names, problem in [(missing - case, "misses"), (case, "has in another case")]:
				if names:
					good = False
					checks.add("FAIL", process, f"{project.name} {problem} {len(names)} of {len(wanted)} {output}", names)

		if total == 0:
			checks.add("FAIL", process, f"no {sources[0]} for any project")

		elif stale:
			where = some({name.split("/")[0] for name in stale}, 8)
			checks.add("WARN", process, f"{len(stale):,} {output} are older than their source, not rebuilt, in {where}", stale, 2)

		elif good:
			checks.add("OK", process, f"{total:,} {sources[0]} -> {output}")

	for process, source, output, count in FOLDER_OUTPUTS:
		found = {project.name: (files(project, source), files(project, output)) for project in projects(source)}
		found = {name: (needed, made) for name, (needed, made) in found.items() if needed}
		missing = [name for name, (_, made) in found.items() if len(made) < count]
		stale = [name for name, (needed, made) in found.items() if made and min(made.values()) < max(needed.values())]
		if missing:
			checks.add("FAIL", process, f"less than {count} {output}", missing, 8)

		if stale:
			checks.add("WARN", process, f"{output} older than {source}, not rebuilt", stale, 8)

		if found and not missing and not stale:
			checks.add("OK", process, f"{len(found)} projects have their {count} {output}")


def check_names(checks, sections):
	"""The files that a tool did not find: is it the case of the name, or is there no such file?"""
	index = defaultdict(set)
	for root in [PIPELINE / "export", PIPELINE / "install", ROOT / "graphics", ROOT / "leveldesign"]:
		for _, folders, files in os.walk(root):
			folders[:] = [f for f in folders if f != ".git"]
			for name in files:
				index[name.lower()].add(name)

	case, absent = defaultdict(set), defaultdict(set)
	for (_, _, process), section in sections.items():
		for name in section["names"]:
			found = index.get(name.lower())
			if not found:
				absent[process].add(name)

			elif name not in found:
				case[process].add(f"{name} is {min(found)}")

	for process, found in sorted(case.items()):
		checks.add("WARN", process, f"{len(found)} names with another case on disk", found, 2)

	for process, found in sorted(absent.items()):
		checks.add("INFO", process, f"{len(found)} names in warnings are nowhere on disk", found, 3)


def check_copies(checks, runs):
	for step in COPY_STEPS:
		pairs = {pair for run in runs if run["step"] == step for pair in run["copies"]}
		missing, stale, seen = [], [], 0
		for source, dest in pairs:
			source, dest = Path(source), Path(dest)
			if dest.is_dir():
				dest /= source.name

			needed, made = [next((info.st_mtime for _, info in files_of([path])), None) for path in (source, dest)]
			seen += bool(needed)
			if needed and not made:
				missing.append(str(dest))

			elif needed and made < needed:
				stale.append(str(dest))

		for level, dests, problem in [("FAIL", missing, "copied files are gone"), ("WARN", stale, "files are older than their source, run it again")]:
			if dests:
				where = some({Path(dest).parent.name for dest in dests})
				checks.add(level, step, f"{len(dests):,} {problem}, in {where}", dests, 1)

		if pairs and not seen:
			checks.add("WARN", step, f"the {len(pairs):,} copied files are not checked, the paths of the logs do not exist here: run it where the build ran")

		elif seen and not missing and not stale:
			checks.add("OK", step, f"{seen:,} copied files are up to date")


def check_install(checks):
	empty = [folder.name for folder in PIPELINE.glob("install/*") if folder.is_dir() and not any(folder.iterdir())]
	if empty:
		checks.add("INFO", "install", f"{len(empty)} empty folders", empty, 12)


def check_services(checks, services, latest):
	stopped = [s["name"] for s in services if s["state"] != "RUNNING"]
	killed = [s["name"] for s in services if s["state"] == "RUNNING" and not s["alive"]]
	failed = [s["name"] for s in services if s["levels"]["fail"]]
	data = latest.get("shard_data")
	old = [s["name"] for s in services if data and s["start"] and s["start"] < data["end"]]
	running = f"{len(services) - len(stopped)} of {len(services)} running"
	checks.add("WARN" if stopped else "OK", "services", running + (", not running" if stopped else ""), stopped)
	if killed and len(killed) == len(services) - len(stopped):
		checks.add("INFO", "services", "no process seen from here, the state is the one they wrote")

	elif killed:
		checks.add("FAIL", "services", "marked as running without a process", killed)

	if failed:
		checks.add("FAIL", "services", "assert or abort", failed)

	if old:
		checks.add("WARN", "services", "started before the last shard_data, restart them", old)


def to_json(value):
	"""What json does not know: times in minutes, dates in ISO 8601, sets as lists"""
	if isinstance(value, timedelta):
		return value.total_seconds() / 60
	return value.isoformat() if isinstance(value, datetime) else sorted(value)


def main():
	parser = argparse.ArgumentParser(description="Report on the game data build")
	parser.add_argument("log_dir", metavar="LOG_DIR", nargs="?", type=Path, default=Path("logs"), help="collected logs (default: ./logs)")
	parser.add_argument("--shard", action="store_true", help="also report on the services of shard_dev")
	parser.add_argument("--json", metavar="FILE", type=Path, help="also write everything to FILE, with the full lists")
	args = parser.parse_args()

	jobs = find_runs(args.log_dir)
	if not jobs:
		sys.exit(f"ERROR no log in {args.log_dir.absolute()}/snapshots/<step>, run build_logs.py collect first")

	if args.json and not args.json.absolute().parent.is_dir():
		sys.exit(f"ERROR {args.json.absolute().parent} is not a directory")

	folders = sorted(f.parent for f in PIPELINE.glob("shard_dev/*/log.log")) if args.shard else []
	with ProcessPoolExecutor() as pool:
		services = pool.map(parse_service, folders)
		runs = sorted(pool.map(parse_run, jobs), key=lambda r: r["end"])
		services = list(services)

	latest = {run["step"]: run for run in runs}
	sections = latest_sections(runs)
	if hasattr(signal, "SIGPIPE") and not args.json:
		signal.signal(signal.SIGPIPE, signal.SIG_DFL)  # end quietly when piped to head

	logs = [info.st_size for _, info in files_of(args.log_dir.rglob("*.log"))]
	report = {
		"generated": datetime.now(timezone.utc), "log_dir": str(args.log_dir.absolute()), "pipeline": str(PIPELINE),
		"logs": {"files": len(logs), "bytes": sum(logs), "runs": len(runs), "lines": sum(run["lines"] for run in runs)},
		"steps": steps_of(runs),
		"processes": processes_of(runs, sections),
		"messages": messages_of((process, project, s["kinds"]) for (_, project, process), s in sections.items()),
	}
	title(f"BUILD REPORT, {date(report['generated'])} GMT")
	print(f"  {report['log_dir']}: {len(logs)} logs, {sum(logs) / 1e6:.0f} MB")
	print(f"  {len(runs)} runs read, {report['logs']['lines']:,} lines, from {date(runs[0]['start'])} to {date(runs[-1]['end'])}")
	print_steps(report["steps"])
	print_processes(report["processes"])
	print_messages(report["messages"], "BUILD")

	checks = Checks()
	exported = (PIPELINE / "export").is_dir()
	if exported:
		report["disk"] = disk_usage()
		print_disk(report["disk"])

	title("CHECKS")
	check_steps(checks, latest)
	if exported:
		check_outputs(checks)
		check_names(checks, sections)
		check_copies(checks, runs)
		check_install(checks)
	else:
		checks.add("FAIL", "pipeline", f"{PIPELINE} not found, the data is not checked: source .nel/path_config.sh first")

	if services:
		report["services"] = [{**{k: v for k, v in s.items() if k not in ("levels", "kinds")}, **levels(s["levels"])} for s in services]
		report["shard_messages"] = messages_of((s["name"], None, s["kinds"]) for s in services)
		print_services(services)
		print_messages(report["shard_messages"], "SHARD")
		title("SHARD CHECKS")
		check_services(checks, services, latest)

	elif args.shard:
		checks.add("FAIL", "services", f"no service log in {PIPELINE / 'shard_dev'}")

	report["checks"], report["result"] = checks.done, checks.count()
	title("RESULT")
	print("  " + ", ".join(f"{count} {level}" for level, count in report["result"].items()))
	if args.json:
		args.json.write_text(json.dumps(report, default=to_json, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
		print(f"  exported to {args.json.absolute()}")
	return 1 if report["result"]["FAIL"] else 0


if __name__ == "__main__":
	try:
		sys.exit(main())
	except OSError as error:
		sys.exit(f"ERROR {error}")
