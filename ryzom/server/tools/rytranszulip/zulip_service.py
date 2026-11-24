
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
# Base class for Ryzom <-> Deepl <-> Zulip system
#

import configparser
import hashlib
import json
import re
import secrets
import time
import traceback
import zulip
import requests

from ryzom_service import RyzomService, RyzomMessage

NETWORK_ERRORS = (requests.exceptions.Timeout, requests.exceptions.SSLError, requests.exceptions.ConnectionError,
	requests.exceptions.ChunkedEncodingError)
EVENT_TYPES = ["message", "update_message", "reaction"]

# Ids of the groups and of the folder used by the in-game channels of the Zulip instance.
# These are the ids of the live instance, overridden by the [zulip] section of /etc/ryzom/rtz.ini
OWNER_GROUP=10
PLAYER_GROUP=73
INGAME_FOLDER_ID=2

# Players of the game have a Zulip account named after their character
PLAYER_EMAIL_DOMAIN = "ig.ryzom.com"
# A player whose account could not be created is not tried again before this delay
PLAYER_RETRY_SECONDS = 60
# The Zulip event of a reaction sent in the name of a player is ignored when it comes back during this delay
REACTION_ECHO_SECONDS = 60
REACTION_EVENT_SECONDS = 2

# The two Zulip accounts of the bot are in the [zulip] section of /etc/ryzom/rtz.ini, with the site:
# - the bot admin (email, key) creates the channels and listens to the direct messages
# - the translation bot rtz-bot (translation_email, translation_key) listens to the channels and posts the translations
def getZulipCredentials(config, translation=False):
	section = config["zulip"]
	prefix = "translation_" if translation else ""
	return {"email": section[prefix+"email"], "api_key": section[prefix+"key"], "site": section["site"]}

class ZulipClient(zulip.Client):

	def __init__(self, *args, **kwargs):
		super().__init__(*args, **kwargs)
		self.known_player_emails = set()
		self.failed_player_emails = {}
		self.player_ids = {}
		self.translation_subscribed = set()
		config = configparser.ConfigParser()
		config.read("/etc/ryzom/rtz.ini")
		# Account of the translation bot, subscribed to the in-game channels this client creates
		self.translation_email = config.get("zulip", "translation_email", fallback=None)
		self.owner_group = config.getint("zulip", "owner_group", fallback=OWNER_GROUP)
		self.player_group = config.getint("zulip", "player_group", fallback=PLAYER_GROUP)
		self.ingame_folder_id = config.getint("zulip", "ingame_folder_id", fallback=INGAME_FOLDER_ID)

	def ensurePlayer(self, name):
		# Returns the email of the Zulip account of a player, created when it doesn't exist yet
		email = name.lower()+"@"+PLAYER_EMAIL_DOMAIN
		if email in self.known_player_emails:
			return email
		if time.time() - self.failed_player_emails.get(email, 0) < PLAYER_RETRY_SECONDS:
			return None
		result = self.call_endpoint(url="/users/"+email, method="GET")
		if isinstance(result, dict) and result.get("result") == "success":
			self.player_ids[email] = result["user"]["user_id"]
		else:
			# Players log in with Ryzom, so this random password is never used
			result = self.call_endpoint(
				url="/users",
				method="POST",
				request={
					"email": email,
					"password": secrets.token_urlsafe(32),
					"full_name": name[0].upper()+name[1:],
				},
			)
			if not (isinstance(result, dict) and result.get("result") == "success"):
				print("Error creating player", email, result)
				self.failed_player_emails[email] = time.time()
				return None
			self.player_ids[email] = result["user_id"]
			result = self.call_endpoint(
				url=f"/user_groups/{self.player_group}/members",
				method="POST",
				request={"add": json.dumps([self.player_ids[email]])},
			)
			if not (isinstance(result, dict) and result.get("result") == "success"):
				print("Error adding player to its group", email, result)
		self.known_player_emails.add(email)
		return email

	def addIngameSubscription(self, name, principals = None):
		# Subscribing creates the channel when it doesn't exist yet
		options = {"principals": principals} if principals else {}
		result = self.add_subscriptions(
			streams = [{"name": name}],
			invite_only = True,
			history_public_to_subscribers = False,
			topics_policy = json.dumps("empty_topic_only"),
			message_retention_days = "7",
			can_add_subscribers_group = self.owner_group,
			can_remove_subscribers_group = self.owner_group,
			can_send_message_group = self.player_group,
			send_new_subscription_messages = False,
			folder_id = self.ingame_folder_id,
			**options,
		)
		self.addTranslationSubscription(name, result)
		return result

	def addTranslationSubscription(self, name, creation_result = None):
		# The translation bot only translates the channels it is subscribed to.
		# Once per channel and per process.
		if not self.translation_email or name in self.translation_subscribed:
			return
		if creation_result is not None and not (isinstance(creation_result, dict) and creation_result.get("result") == "success"):
			return
		result = self.add_subscriptions(streams = [{"name": name}], principals = [self.translation_email])
		if isinstance(result, dict) and result.get("result") == "success":
			self.translation_subscribed.add(name)
		else:
			print("Error subscribing", self.translation_email, "to", name, result)

	def doRegister(self, event_types, narrow, **kwargs):
		while True:
			if event_types is None:
				res = self.register(None, None, **kwargs)
			else:
				res = self.register(event_types, narrow, **kwargs)
			if not isinstance(res, dict) or "error" in res.get("result", "error") or "queue_id" not in res or "last_event_id" not in res:
				if self.verbose:
					print("Server returned error:\n{}".format(res.get("msg", "") if isinstance(res, dict) else res))
				time.sleep(1)
			else:
				self.queue_id = res["queue_id"]
				self.last_event_id = res["last_event_id"]
				return self.queue_id

	def call(self, callback, event_types, narrow, on_register=None, on_poll=None, **kwargs):
		if narrow is None:
			narrow = []

		# Make long-polling requests with `get_events`. Once a request
		# has received an answer, pass it to the callback and before
		# making a new long-polling request.
		while True:
			try:
				pending = bool(on_poll()) if on_poll is not None else False
			except NETWORK_ERRORS:
				if self.verbose:
					print(f"Connection error checking pending quotes:\n{traceback.format_exc()}")
				time.sleep(1)
				continue
			if pending:
				time.sleep(1)
			try:
				request = {"queue_id": self.queue_id, "last_event_id": self.last_event_id}
				if pending:
					request["dont_block"] = True
				res = self.get_events(**request)
			except NETWORK_ERRORS:
				if self.verbose:
					print(f"Connection error fetching events:\n{traceback.format_exc()}")
				# TODO: Make this use our backoff library
				time.sleep(1)
				continue
			except Exception:
				print(f"Unexpected error:\n{traceback.format_exc()}")
				# TODO: Make this use our backoff library
				time.sleep(1)
				continue

			if not isinstance(res, dict):
				print(f"Unexpected get_events response: {res!r}")
				time.sleep(1)
				continue

			if "error" in res.get("result", "error"):
				if res.get("result") == "http-error":
					if self.verbose:
						print("HTTP error fetching events -- probably a server restart")
				else:
					if self.verbose:
						print("Server returned error:\n{}".format(res.get("msg", "")))
					# Eventually, we'll only want the
					# BAD_EVENT_QUEUE_ID check, but we check for the
					# old string to support legacy Zulip servers.  We
					# should remove that legacy check in 2019.
					if res.get("code") == "BAD_EVENT_QUEUE_ID" or str(res.get("msg", "")).startswith(
						"Bad event queue id:"
					):
						# Our event queue went away, probably because
						# we were asleep or the server restarted
						# abnormally.  We may have missed some
						# events while the network was down or
						# something, but there's not really anything
						# we can do about it other than resuming
						# getting new ones.
						#
						self.doRegister(event_types, narrow, **kwargs)
						if on_register is not None:
							on_register(self.queue_id)
				# Add a pause here to cover against potential bugs in this library
				# causing a DoS attack against a server when getting errors.
				# TODO: Make this back off exponentially.
				time.sleep(1)
				continue

			for event in res.get("events", []):
				if not isinstance(event, dict):
					print(f"Invalid event: {event!r}")
					continue
				try:
					event_id = int(event.get("id", -1))
				except (TypeError, ValueError):
					print(f"Invalid event id: {event!r}")
					event_id = -1

				if event.get("type") == "heartbeat":
					# Heartbeat events are sent to clients regardless
					# of the client's requested event types, and are
					# intended to be an internal part of the Zulip
					# longpolling protocol, not something that clients
					# need to handle.
					self.last_event_id = max(self.last_event_id, event_id)
					continue
				# A network error retries the event, any other bad event
				# must never kill the long-polling loop
				try:
					callback(event)
				except NETWORK_ERRORS:
					if self.verbose:
						print(f"Connection error processing event:\n{traceback.format_exc()}")
					time.sleep(1)
					break
				except Exception:
					print(f"Error handling event {event.get('id')}:\n{traceback.format_exc()}")
				self.last_event_id = max(self.last_event_id, event_id)

	def registerMessages(self, narrow=None, **kwargs):
		return self.doRegister(EVENT_TYPES, narrow, **kwargs)

	def manageMessages(self, callback, narrow=None, **kwargs):
		self.call(callback, EVENT_TYPES, narrow, **kwargs)


class ZulipService(RyzomService):

	def __init__(self):
		super().__init__()
		config = configparser.ConfigParser()
		config.read("/etc/ryzom/rtz.ini")
		self.zulip = self.connectZulip(getZulipCredentials(config))
		self.zulip_translation = self.connectZulip(getZulipCredentials(config, translation=True))
		print("Connected! to", self.base_url, "!")

	def connectZulip(self, credentials):
		while True:
			try:
				return ZulipClient(**credentials)
			except Exception as e:
				print("Error Zulip server", credentials["site"], credentials["email"])
				print(e)
				print("Retrying...")
				time.sleep(1)

	def retryError(self, result):
		if result.get("retry-after"):
			time.sleep(float(result["retry-after"]))
		if result.get("result") == "http-error":
			status = result.get("status_code", 500)
			return status in (408, 429) or status >= 500
		if result.get("result") == "error" and result.get("code") is None:
			return False
		return result.get("code") in (None, "RATE_LIMIT_HIT", "BAD_EVENT_QUEUE_ID")

	# The Zulip bot admin listens to the direct messages, rtz-bot to the channels:
	# a message sent with local_id "ryzom-ig" must name the queue that receives it.
	def setZulipQueueId(self, queue_id):
		self.client.set("Zulip-Queue-Id", queue_id)

	def getZulipQueueId(self):
		return self.client.get("Zulip-Queue-Id")

	@staticmethod
	def reactionEchoKey(zulip_id, user_id, emoji, remove):
		# Hashed: an emoji name is not always a valid memcached key
		return "Chat-Reaction-Echo-"+hashlib.md5(f"{zulip_id}|{user_id}|{emoji}|{remove}".encode()).hexdigest()

	def expectReactionEcho(self, zulip_id, user_id, emoji, remove):
		# A reaction sent in the name of a player comes back as a Zulip event, that must not be sent to the game again
		self.client.set(self.reactionEchoKey(zulip_id, user_id, emoji, remove), 1, REACTION_ECHO_SECONDS)

	def forgetReactionEcho(self, zulip_id, user_id, emoji, remove):
		self.client.delete(self.reactionEchoKey(zulip_id, user_id, emoji, remove))

	def firstReactionEvent(self, zulip_id, user_id, emoji, remove):
		# The same reaction is delivered to the queue of each Zulip account, and only one of them must handle it
		key = "Chat-Reaction-Event-"+hashlib.md5(f"{zulip_id}|{user_id}|{emoji}|{remove}".encode()).hexdigest()
		return bool(self.client.add(key, 1, expire=REACTION_EVENT_SECONDS, noreply=False))

	def popReactionEcho(self, zulip_id, user_id, emoji, remove):
		key = self.reactionEchoKey(zulip_id, user_id, emoji, remove)
		if self.client.get(key) is None:
			return False
		self.client.delete(key)
		return True

	def setZulipTranslationQueueId(self, queue_id):
		self.client.set("Zulip-Translation-Queue-Id", queue_id)

	def getZulipTranslationQueueId(self):
		return self.client.get("Zulip-Translation-Queue-Id")

	def getLastChatLangID(self, lang):
		lastid = self.client.get("Zulip-Chat-"+lang+"-LastID")
		if lastid != None:
			return int(lastid)
		self.client.set("Zulip-Chat-"+lang+"-LastID", 1)
		return 1

	def setLastChatLangID(self, lang, value):
		self.client.set("Zulip-Chat-"+lang+"-LastID", value)

	def addZulipMessageId(self, chat_id, message_id):
		self.client.set("Zulip-"+str(chat_id)+"-MessageID", message_id, 24*60*60)

	def getZulipMessageId(self, chat_id):
		return self.client.get("Zulip-"+str(chat_id)+"-MessageID")

	def addZulipMessage(self, message, lang):
		self.last_chat_id = self.client.incr("Zulip-Chat-"+lang+"-LastID", 1)
		self.client.set("Zulip-Chat-"+lang+"-"+str(self.last_chat_id), message.get(), 24*60*60)
		return self.last_chat_id

	def getZulipMessage(self, i, lang):
		return self.client.get("Zulip-Chat-"+lang+"-"+str(i))

