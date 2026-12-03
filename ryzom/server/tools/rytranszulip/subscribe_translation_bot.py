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
# One-time script: subscribes the translation bot (rtz-bot) to the channels created by the Zulip bot admin,
# which are the in-game channels. Channels created later are subscribed by ZulipClient.addIngameSubscription.
#
# Usage: subscribe_translation_bot.py [--dry-run]
#

import argparse
import configparser

from zulip_service import ZulipClient, getZulipCredentials

parser = argparse.ArgumentParser()
parser.add_argument("--dry-run", action="store_true", help="only print the channels")
args = parser.parse_args()

config = configparser.ConfigParser()
config.read("/etc/ryzom/rtz.ini")
client = ZulipClient(**getZulipCredentials(config))
if not client.translation_email:
	raise SystemExit("No translation_email in the [zulip] section of /etc/ryzom/rtz.ini")

profile = client.get_profile()
if not isinstance(profile, dict) or "user_id" not in profile:
	raise SystemExit(f"Error fetching Zulip profile: {profile}")

result = client.call_endpoint(url="streams", method="GET", request={"include_all": True})
if not isinstance(result, dict) or result.get("result") != "success":
	raise SystemExit(f"Error fetching channels: {result}")

channels = [s["name"] for s in result["streams"] if s.get("creator_id") == profile["user_id"]]
print(f"{len(channels)} channels created by the bot admin")
for name in channels:
	if args.dry_run:
		print("would subscribe", client.translation_email, "to", name)
	else:
		client.addTranslationSubscription(name)
		if name in client.translation_subscribed:
			print("subscribed", client.translation_email, "to", name)
