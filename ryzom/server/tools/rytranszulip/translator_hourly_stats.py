#!/bin/env python3
#
# RyTransZulip - Messages handled by the translators, per hour and per language
#
# Counts the lines of the translator logs (.translator_<lang>.out): each "💬 <id> = <initials>" line is
# one message handled by the translator of that language, failures of DeepL included. The lines have
# no channel and no characters: only the counters of translator.py (translation_stats.py) give them.
#
# Usage: translator_hourly_stats.py [DAY | FROM TO] [--dir DIR] [-o FILE]
#   DAY, FROM and TO are YYYY-MM-DD; without them every day of the logs is shown.
#   --dir: folder of the .translator_<lang>.out files (default: the current folder).
#   -o: the HTML page is written to FILE instead of the standard output.
#

import argparse
import glob
import html
import os
import re
import sys

from collections import defaultdict
from datetime import date

FILE_PATTERN = re.compile(r"^\.translator_(.+)\.out$")
LINE_PATTERN = re.compile(r"(\d{4}-\d{2}-\d{2}) (\d{2}):\d{2}:\d{2}\D.*?💬 \d+ = ")

STYLE = """
body { font-family: sans-serif; margin: 2em; }
table { border-collapse: collapse; margin-bottom: 2em; }
th, td { border: 1px solid #999; padding: 0.2em 0.8em; text-align: right; }
th:first-child, td:first-child { text-align: left; }
tr.total td { font-weight: bold; }
"""

def readCounts(directory, first_day, last_day):
	"""{day: {hour: {lang: count}}} from the translator logs of the folder"""
	counts = defaultdict(lambda: defaultdict(lambda: defaultdict(int)))
	languages = set()
	for path in sorted(glob.glob(os.path.join(directory, ".translator_*.out"))):
		match = FILE_PATTERN.match(os.path.basename(path))
		if not match:
			continue
		lang = match.group(1)
		try:
			with open(path, encoding="utf-8", errors="replace") as f:
				for line in f:
					found = LINE_PATTERN.search(line)
					if found and first_day <= found.group(1) <= last_day:
						counts[found.group(1)][found.group(2)][lang] += 1
						languages.add(lang)
		except OSError as e:
			print("Cannot read", path, repr(e), file=sys.stderr)
	return counts, sorted(languages)

def renderPage(counts, languages):
	page = ["<!DOCTYPE html>", "<html><head><meta charset=\"utf-8\">",
		"<title>Messages handled by the translators</title>",
		"<style>"+STYLE+"</style></head><body>",
		"<h1>Messages handled by the translators, per hour</h1>"]
	if not counts:
		page.append("<p>No data.</p>")
	for day in sorted(counts):
		page.append(f"<h2>{html.escape(day)}</h2>")
		page.append("<table><tr><th>Hour</th>"+"".join(f"<th>{html.escape(lang)}</th>" for lang in languages)+"<th>Total</th></tr>")
		totals = defaultdict(int)
		for hour in sorted(counts[day]):
			row = counts[day][hour]
			cells = "".join(f"<td>{row.get(lang, 0)}</td>" for lang in languages)
			page.append(f"<tr><td>{html.escape(hour)}h</td>{cells}<td>{sum(row.values())}</td></tr>")
			for lang, count in row.items():
				totals[lang] += count
		cells = "".join(f"<td>{totals[lang]}</td>" for lang in languages)
		page.append(f"<tr class=\"total\"><td>Total</td>{cells}<td>{sum(totals.values())}</td></tr></table>")
	page.append("</body></html>")
	return "\n".join(page)+"\n"

def checkDay(value):
	try:
		return date.fromisoformat(value).isoformat()
	except ValueError:
		sys.exit(f"Invalid day {value!r}, expected YYYY-MM-DD")

def main():
	parser = argparse.ArgumentParser(description="Messages handled by the translators, per hour and per language")
	parser.add_argument("days", nargs="*", help="DAY or FROM TO (YYYY-MM-DD)")
	parser.add_argument("--dir", default=".", help="folder of the .translator_<lang>.out files")
	parser.add_argument("-o", dest="output", help="write the HTML page to this file")
	options = parser.parse_args()
	if len(options.days) > 2:
		parser.error("expected DAY or FROM TO")
	days = [checkDay(day) for day in options.days]
	first_day = days[0] if days else "0000-00-00"
	last_day = days[-1] if days else "9999-99-99"
	counts, languages = readCounts(options.dir, first_day, last_day)
	page = renderPage(counts, languages)
	if options.output:
		with open(options.output, "w", encoding="utf-8") as f:
			f.write(page)
	else:
		sys.stdout.write(page)

if __name__ == "__main__":
	main()
