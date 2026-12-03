#!/bin/env python3
#############################################
#  _______________________________
#  \______   \__    ___/\____    /
#   |       _/ |    |     /     /
#   |    |   \ |    |    /     /_
#   |____|_  / |____|   /_______ \
#          \/                   \/
#
# RyTransZulip - with delicious M.A.R.G.U.E.Z
# Copyright (C) 2025 Nuneo (nuno@troispetits.net)
# This program is free software (GPLv3): read https://www.gnu.org/licenses/gpl-3.0.en.html for more details
#
# -== Ryzom Zulip Presence ==-
#
# Every minute, marks as active in Zulip the players that are connected to the game
#
 
import json
import os
import shlex
import subprocess
import sys
import traceback

from time import sleep, time

from zulip_service import ZulipClient, getZulipCredentials, PLAYER_EMAIL_DOMAIN
from ryzom_service import RyzomService

# Zulip shows a user as offline 200 seconds after the last presence update
PRESENCE_INTERVAL = 60
COMMAND_TIMEOUT = 30

class ZulipPresence(RyzomService):

	def __init__(self):
		super().__init__()
		# The command depends on the installation, it has no default
		self.command = self.config.get("presence", "command", fallback="")
		if not self.command:
			print("Missing \"command\" in the [presence] section of /etc/ryzom/rtz.ini")
			sys.exit(1)
		while True:
			try:
				self.zulip = ZulipClient(**getZulipCredentials(self.config))
			except:
				print("Zulip server not available. Retrying...")
				sleep(1)
			else:
				break
		self.name = "ZulipPresence"
		self.version = "1.0"
		self.scriptfile = __file__
		self.stats = {"cycles": 0, "players": 0}
		self.updateStats()

	def updateStats(self):
		self.infos = f"[orange1]Cycles: [/orange1]{self.stats['cycles']} [orange1]Players: [/orange1]{self.stats['players']}"
		self.updateInfos()

	def getConnectedPlayers(self):
		# Names separated by spaces, the command is run without a shell
		args = [os.path.expanduser(arg) for arg in shlex.split(self.command)]
		result = subprocess.run(args, capture_output=True, text=True, timeout=COMMAND_TIMEOUT)
		result.check_returncode()
		return result.stdout.split()

	def updatePresence(self):
		names = self.getConnectedPlayers()
		self.stats["players"] = len(names)
		if names:
			emails = [name.lower()+"@"+PLAYER_EMAIL_DOMAIN for name in names]
			result = self.zulip.call_endpoint(url="/ryzom/presence", method="POST", request={"emails": json.dumps(emails)})
			if not isinstance(result, dict) or result.get("result") != "success":
				print(f"Presence update refused: {result!r}")
		self.stats["cycles"] += 1
		self.updateStats()

	def run(self):
		next_cycle = 0
		while True:
			if time() >= next_cycle:
				next_cycle = time() + PRESENCE_INTERVAL
				try:
					self.updatePresence()
				except Exception:
					print(f"Error updating the presence:\n{traceback.format_exc()}")
			self.updateActivity()
			sleep(0.5)

if __name__ == "__main__":
	zulipPresence = ZulipPresence()
	zulipPresence.register()
	zulipPresence.run()
