#!/bin/env python3
#
# RyTransZulip - Translation counter
#
# Counts the translations of one target language, per channel and per origin ("ios" or "zulip"),
# in the file logs/YYYY/MM/DD_<lang>.json (local date) next to this script.
# Only the translator of that language writes its file. No message text is ever stored.
#

import os
import json

from datetime import date

LOGS_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "logs")

def statsPath(day, lang):
	return os.path.join(LOGS_DIR, f"{day:%Y}", f"{day:%m}", f"{day:%d}_{lang}.json")

class TranslationCounter():

	def __init__(self, lang):
		self.lang = lang
		self.day = None
		self.counts = {}
		self.error = ""
		self.error_printed = False

	def load(self, path):
		try:
			with open(path, encoding="utf-8") as f:
				counts = json.load(f)
			if not isinstance(counts, dict):
				raise ValueError("not a JSON object")
			return counts
		except FileNotFoundError:
			return {}
		except (OSError, ValueError) as e:
			print("Translation stats unreadable, kept as .corrupt:", path, repr(e))
			try:
				os.replace(path, path+".corrupt")
			except OSError:
				pass
			return {}

	def add(self, channel, source, characters):
		"""Count one successful translation. Never raises: the translation must go on."""
		try:
			today = date.today()
			if today != self.day:
				self.day = today
				self.counts = self.load(statsPath(today, self.lang))
			origin = self.counts.setdefault(str(channel), {}).setdefault(str(source), {"messages": 0, "characters": 0})
			origin["messages"] += 1
			origin["characters"] += int(characters or 0)
			self.save()
		except (OSError, TypeError, ValueError, AttributeError) as e:
			self.error = repr(e)
			if not self.error_printed:
				self.error_printed = True
				print("Translation stats error..."+self.error)

	def save(self):
		path = statsPath(self.day, self.lang)
		os.makedirs(os.path.dirname(path), exist_ok=True)
		tmp_path = path+".tmp"
		with open(tmp_path, "w", encoding="utf-8") as f:
			json.dump(self.counts, f, ensure_ascii=False, sort_keys=True)
		os.replace(tmp_path, path)
