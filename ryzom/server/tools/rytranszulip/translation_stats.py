#!/bin/env python3
#
# RyTransZulip - Translation statistics
#
# Builds one self-contained HTML page from the files logs/YYYY/MM/DD_<lang>.json written by translator.py.
# Read-only on the stats files.
#
# Usage: translation_stats.py [DAY | FROM TO] [-o FILE] [--logs DIR]
#   no date     today
#   DAY         one day (YYYY-MM-DD)
#   FROM TO     every day from FROM to TO included (YYYY-MM-DD)
#   -o FILE     write the page in FILE (default: standard output)
#   --logs DIR  read DIR instead of the logs/ folder next to this script
#

import os
import re
import sys
import json
import argparse

from html import escape
from datetime import date, timedelta

from translation_counter import LOGS_DIR

ORIGINS = (("ios", "Game"), ("zulip", "Zulip"))

CSS = """
body { font-family: sans-serif; margin: 1em 2em; color: #222; }
h2 { margin-top: 1.5em; border-bottom: 2px solid #888; }
h3 { margin-bottom: 0.3em; }
table { border-collapse: collapse; margin-bottom: 1em; }
th, td { border: 1px solid #aaa; padding: 0.2em 0.6em; }
th { background: #eee; }
td.num { text-align: right; }
tr.total td { font-weight: bold; background: #f4f4f4; }
.empty { color: #777; font-style: italic; }
.error { color: #a00; }
"""

def listLanguages(logs_dir, day):
	"""The languages having a stats file for this day"""
	folder = os.path.join(logs_dir, f"{day:%Y}", f"{day:%m}")
	pattern = re.compile(r"^"+f"{day:%d}"+r"_(.+)\.json$")
	try:
		names = sorted(os.listdir(folder))
	except OSError:
		return []
	return [m.group(1) for m in (pattern.match(name) for name in names) if m]

def readStats(logs_dir, day, lang):
	"""Returns (stats, error): a malformed file gives (None, message)"""
	path = os.path.join(logs_dir, f"{day:%Y}", f"{day:%m}", f"{day:%d}_{lang}.json")
	try:
		with open(path, encoding="utf-8") as f:
			stats = json.load(f)
		if not isinstance(stats, dict):
			raise ValueError("not a JSON object")
		for channel, origins in stats.items():
			for origin, counts in origins.items():
				int(counts["messages"]), int(counts["characters"])
		return (stats, "")
	except (OSError, ValueError, TypeError, KeyError, AttributeError) as e:
		return (None, f"{path}: {e!r}")

def numbers(counts):
	return (int(counts.get("messages", 0)), int(counts.get("characters", 0)))

def renderTable(stats):
	rows = []
	totals = {origin: [0, 0] for origin, label in ORIGINS}
	for channel in sorted(stats):
		cells = ""
		for origin, label in ORIGINS:
			messages, characters = numbers(stats[channel].get(origin, {}))
			totals[origin][0] += messages
			totals[origin][1] += characters
			cells += f'<td class="num">{messages}</td><td class="num">{characters}</td>'
		rows.append(f"<tr><td>{escape(channel)}</td>{cells}</tr>")
	cells = "".join(f'<td class="num">{totals[origin][0]}</td><td class="num">{totals[origin][1]}</td>' for origin, label in ORIGINS)
	rows.append(f'<tr class="total"><td>Total</td>{cells}</tr>')
	head = "".join(f'<th colspan="2">{escape(label)}</th>' for origin, label in ORIGINS)
	sub = "<th>Messages</th><th>Characters</th>" * len(ORIGINS)
	table = f"<table><tr><th rowspan=\"2\">Channel</th>{head}</tr><tr>{sub}</tr>{''.join(rows)}</table>"
	return (table, totals)

def renderDay(logs_dir, day):
	out = [f"<h2>{day:%Y-%m-%d}</h2>"]
	langs = listLanguages(logs_dir, day)
	if not langs:
		out.append('<p class="empty">No data</p>')
		return "\n".join(out)
	day_totals = {origin: [0, 0] for origin, label in ORIGINS}
	for lang in langs:
		stats, error = readStats(logs_dir, day, lang)
		out.append(f"<h3>{escape(lang)}</h3>")
		if stats is None:
			print("Unreadable stats file, skipped:", error, file=sys.stderr)
			out.append(f'<p class="error">Unreadable stats file: {escape(error)}</p>')
			continue
		table, totals = renderTable(stats)
		out.append(table)
		for origin in totals:
			day_totals[origin][0] += totals[origin][0]
			day_totals[origin][1] += totals[origin][1]
	rows = "".join(
		f'<tr><td>{escape(label)}</td><td class="num">{day_totals[origin][0]}</td><td class="num">{day_totals[origin][1]}</td></tr>'
		for origin, label in ORIGINS)
	rows += (f'<tr class="total"><td>Total</td><td class="num">{sum(t[0] for t in day_totals.values())}</td>'
		f'<td class="num">{sum(t[1] for t in day_totals.values())}</td></tr>')
	out.append(f"<h3>Total of the day (all languages)</h3><table><tr><th>Origin</th><th>Messages</th><th>Characters</th></tr>{rows}</table>")
	return "\n".join(out)

def buildPage(logs_dir, first, last):
	title = f"Translations {first:%Y-%m-%d}" + (f" - {last:%Y-%m-%d}" if last != first else "")
	days = []
	day = first
	while day <= last:
		days.append(renderDay(logs_dir, day))
		day += timedelta(days=1)
	return (f'<!DOCTYPE html>\n<html><head><meta charset="utf-8"><title>{escape(title)}</title>'
		f"<style>{CSS}</style></head><body>\n<h1>{escape(title)}</h1>\n" + "\n".join(days) + "\n</body></html>\n")

def main():
	parser = argparse.ArgumentParser(description="HTML page of the translations counted by translator.py")
	parser.add_argument("days", nargs="*", metavar="DAY", help="DAY, or FROM TO (YYYY-MM-DD); default: today")
	parser.add_argument("-o", "--output", metavar="FILE", help="write the page in FILE instead of the standard output")
	parser.add_argument("--logs", metavar="DIR", default=LOGS_DIR, help="folder of the stats files")
	args = parser.parse_args()
	if len(args.days) > 2:
		parser.error("expected DAY or FROM TO")
	try:
		dates = [date.fromisoformat(d) for d in args.days] or [date.today()]
	except ValueError as e:
		parser.error(str(e))
	first, last = dates[0], dates[-1]
	if last < first:
		parser.error("FROM must not be after TO")
	page = buildPage(args.logs, first, last)
	if args.output:
		with open(args.output, "w", encoding="utf-8") as f:
			f.write(page)
	else:
		sys.stdout.write(page)

if __name__ == "__main__":
	main()
