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
# M.A.R.G.U.E.Z (Make Awesome all Ryzom's Gossips with the Unreasonable Empowerment of Zulip... and a touch of Deepl :D)
# Copyright (C) 2025 Nuneo (nuno@troispetits.net)
# This program is free software (GPLv3): read https://www.gnu.org/licenses/gpl-3.0.en.html for more details
#
# -== Zulip Dispatcher ==-
#
# This script dispatche messages to Zulip chat
#


import os
import sys
import time
import html
import re
import traceback
import urllib.parse
import urllib.request

from zulip_service import NETWORK_ERRORS, ZulipService
from quote_bridge import fence_quote, render_quote
from retry_queue import UNREACHABLE, RetryQueue

ALL_LANGS = ["wk", "de", "en", "es", "fr", "ru"]
flags = {
	"en": ":flag_united_kingdom:",
	"es": ":flag_spain:",
	"de": ":flag_germany:",
	"fr": ":flag_france:",
	"ru": ":flag_russia:",
}
emojis = {
	"en": "🇬🇧",
	"es": "🇪🇸",
	"de": "🇩🇪",
	"fr": "🇫🇷",
	"ru": "🇷🇺",
}

class ZulipDispatcher(ZulipService):
	def __init__(self):
		super().__init__()
		self.name = "ZulipDispatcher"
		self.version = "1.2"
		self.scriptfile = __file__
		self.stats = {"messages": 0}
		self.player_subscriptions = set()
		self.delivered = 0

	@staticmethod
	def refusesEverything(result):
		# Zulip is down or limits the rate: no other message would go through either
		return result.get("code") == "RATE_LIMIT_HIT" or result.get("status_code") in (429, 502, 503, 504)

	def getLang(self, lang):
		return ":"+lang+":"

	def getRealChannel(self, channel):
		channels = {
			"FACTION_RF" : "Forge"
		}

		if channel in channels:
			return channels[channel]
		return channel

	def quotePrefix(self, message):
		chat = message.chat
		if not chat or not chat.get("quote_text"):
			return ""
		text = chat.get("quote_translation") or chat["quote_text"]
		if chat.get("quote_header"):
			# A message read from Zulip keeps its own quote line
			return chat["quote_header"]+"\n"+fence_quote(text)
		if not chat.get("quote_id"):
			return ""
		zulip_id = self.getChatZulipId(chat["quote_id"])
		stream_id = recipients = None
		if zulip_id:
			result = self.zulip.call_endpoint(url=f"messages/{zulip_id}", method="GET",
				request={"apply_markdown": False})
			if result.get("result") == "success":
				original = result["message"]
				if original["type"] == "stream":
					stream_id = original["stream_id"]
				else:
					recipients = [user["id"] for user in original["display_recipient"]]
		author = chat.get("quote_author", "")
		if author.startswith("~"):
			author = author[1:]
		return render_quote(author, text, self.base_url,
			zulip_id=zulip_id, stream_id=stream_id, recipients=recipients)

	def sendMessage(self, m):
		message_type = "stream"
		user = m.sender
		if not user:
			print("Message without sender, skipped")
			return None
		# Normalize potential Zulip-style upload markdown to plain URLs before sending
		clean_text = self.convert_zulip_upload_links(m.text)
		content = self.quotePrefix(m)+(clean_text if clean_text is not None else "")
		if m.channel == "player":
			message_type = "private"
			if not m.channel_id:
				print(f"Private message from {user} without recipient, skipped")
				return -1
			# A player of another shard is named Name(Shard) in the game
			channel = re.sub(r"\([^)]*\)$", "", m.channel_id).lower()+"@ig.ryzom.com"
		elif m.channel == "dyn":
			channel = self.getRealChannel(m.channel_id)
			if channel.startswith(u"❇️ League_"):
				print(f"Bad channel {channel}")
				return None
		else:
			channel = self.getRealChannel(m.channel)
		if not channel:
			print(f"Message from {user} without channel, skipped")
			return -1
		sender = self.zulip.ensurePlayer(user)
		if not sender:
			print(f"No Zulip account for {user}, message skipped")
			return -1
		request = {
			"type": message_type,
			"to": channel,
			"topic": "",
			"content": content,
			"sender": sender,
			"local_id": "ryzom-ig",
			"queue_id": self.getZulipQueueId() if message_type == "private" else self.getZulipTranslationQueueId(),
		}
		if message_type == "private":
			# Zulip only lets the bot write a private message in the name of
			# another user when the message is flagged as forged
			request["forged"] = "true"

		try:
			if message_type == "stream" and (channel, sender) not in self.player_subscriptions:
				subscription = self.zulip.addIngameSubscription(channel, [sender])
				if isinstance(subscription, dict) and subscription.get("result") == "success":
					self.player_subscriptions.add((channel, sender))
				else:
					print("Error subscribing", sender, "to", channel, subscription)
			result = self.zulip.send_message(request)
			if message_type == "stream" and isinstance(result, dict) and result.get("code") == "STREAM_DOES_NOT_EXIST":
				self.zulip.addIngameSubscription(channel)
				result = self.zulip.send_message(request)
		except NETWORK_ERRORS as e:
			print("Error sending message", e)
			return UNREACHABLE
		except (ValueError, TypeError, KeyError, IndexError, AttributeError) as e:
			print("Invalid message", e)
			return None
		except Exception as e:
			print("Error sending message", e)
			return -1
		if not isinstance(result, dict):
			print("Error sending message, invalid response", result)
			return None
		if result.get("result") == "success" and "id" in result:
			log_channel =  channel.split(" ")[0]
			log_content =  "".join([ s[0] for s in  content.split() ])
			print(f"💬 {message_type} to {log_channel} with {log_content} = {result['id']}")
			self.delivered += 1
			return result["id"]
		print("Error sending message", result.get("code", ""), result.get("msg", ""))
		if not self.retryError(result):
			return None
		return UNREACHABLE if self.refusesEverything(result) else -1

	def sendReaction(self, m):
		# Sent in the name of the player
		reaction = m.chat["reaction"]
		try:
			zulip_id = self.getChatZulipId(reaction["message_id"])
		except Exception as e:
			# memcached not reachable: tried again
			print("Error reading reaction", e)
			return UNREACHABLE
		if not zulip_id:
			return None
		sender = self.zulip.ensurePlayer(m.sender)
		if not sender:
			print(f"No Zulip account for {m.sender}, reaction skipped")
			return None
		remove = reaction["remove"]
		user_id = self.zulip.player_ids[sender]
		request = {"sender": sender, "message_id": int(zulip_id), "emoji_name": reaction["emoji"]}
		try:
			# Before the call: the event can reach the fetcher before its answer reaches us
			self.expectReactionEcho(zulip_id, user_id, reaction["emoji"], remove)
			result = self.zulip.call_endpoint(url="ryzom/reactions", method="DELETE" if remove else "POST", request=request)
		except Exception as e:
			print("Error sending reaction", e)
			return UNREACHABLE if isinstance(e, NETWORK_ERRORS) else False
		if not isinstance(result, dict):
			print("Error sending reaction, invalid response", result)
			self.forgetReactionEcho(zulip_id, user_id, reaction["emoji"], remove)
			return None
		# The answer when Zulip had applied the call and its reply was lost
		applied = result.get("code") == ("REACTION_DOES_NOT_EXIST" if remove else "REACTION_ALREADY_EXISTS")
		if result.get("result") != "success" and not applied:
			print("Error sending reaction", result.get("code", ""), result.get("msg", ""))
			self.forgetReactionEcho(zulip_id, user_id, reaction["emoji"], remove)
			if not self.retryError(result):
				return None
			return UNREACHABLE if self.refusesEverything(result) else False
		print(f"{'➖' if remove else '➕'} {reaction['emoji']} on {zulip_id} by {sender}")
		self.delivered += 1
		return True

	def sendTranslation(self, message_id, m):
		if message_id > 0 and m.translation and m.source_lang and m.translated_lang:
			# Normalize Zulip-style upload markdown in translation as well
			clean_translation = self.convert_zulip_upload_links(m.translation)
			request = {
				"message_id": message_id,
				"language": m.translated_lang.lower(),
			}
			try:
				request["content"] = (flags.get(m.source_lang.lower(), "")+" "+self.quotePrefix(m)+
					(clean_translation if clean_translation is not None else ""))
				result = self.zulip_translation.call_endpoint(url="ryzom/translations", method="POST", request=request)
			except (ValueError, TypeError, KeyError, IndexError, AttributeError) as e:
				print("Invalid translation", e)
				return None
			except Exception as e:
				print("Error posting translation", e)
				return UNREACHABLE if isinstance(e, NETWORK_ERRORS) else False
			if not isinstance(result, dict):
				print(f"Error posting translation {message_id}, invalid response", result)
				return None
			if result.get("result") != "success":
				print("Error posting translation", result.get("code", ""), result.get("msg", ""))
				if not self.retryError(result):
					return None
				return UNREACHABLE if self.refusesEverything(result) else False
			print(f"{emojis.get(m.translated_lang.lower(), m.translated_lang)} {message_id}")
			self.delivered += 1
		return True

	def dispatchMessage(self, i, lang, message):
		# True: done, None: never to be sent, False: failed for now, UNREACHABLE: nothing can be sent
		try:
			if message and message.chat.get("reaction"):
				if lang == "wk" and message.source != "zulip":
					return self.sendReaction(message)
			elif message and message.channel not in ("say", "shout", "arround", "region", "dyn", "team") and (message.translated_lang or "").lower() == lang:
				if lang == "wk":
					if message.source != "zulip":
						message_id = self.sendMessage(message)
						if message_id == UNREACHABLE:
							return UNREACHABLE
						if message_id == -1:
							return False
						if message_id is None:
							return None
						self.addZulipMessageId(i, message_id)
						if message.chat.get("message_id"):
							self.addChatMessageId(message.chat["message_id"], message_id)
				else:
					if message.source == "zulip":
						# A message read from Zulip has the id of the Zulip message as its source message id
						message_id = message.chat.get("zulip_id") or message.source_message_id
					else:
						message_id = (self.getChatZulipId(message.chat["message_id"])
							if message.chat.get("message_id") else self.getZulipMessageId(message.source_message_id))
					if message_id:
						return self.sendTranslation(int(message_id), message)
					# The original isn't posted yet: not read yet, or set aside
					if message.source != "zulip" and (self.last_ids["wk"] < message.source_message_id
							or message.source_message_id in self.set_aside["wk"]):
						return False
					print("No Zulip ID for translation", i, lang)
					return None
		except NETWORK_ERRORS as e:
			print(f"Error dispatching message {i} ({lang})", e)
			return UNREACHABLE
		except Exception:
			# Skip the message instead of crashing or retrying it forever
			print(f"Error dispatching message {i} ({lang}):\n{traceback.format_exc()}")
			return None
		return True

	def holdMessages(self):
		for queue in self.set_aside.values():
			queue.hold()

	def checkMessages(self):
		chat_id = self.getLastChatID()
		for lang in ALL_LANGS:
			for i in range(self.last_ids[lang]+1, chat_id+1):
				try:
					message = self.getRyzomMessage(i)
					result = self.dispatchMessage(i, lang, message)
				except Exception:
					print(f"Error reading message {i} ({lang}):\n{traceback.format_exc()}")
					result = None
				if result == UNREACHABLE:
					self.holdMessages()
					break
				if result is False:
					self.set_aside[lang].add(i, message)
				elif result is None:
					print("Skipping Zulip message", i, lang)
				self.last_ids[lang] = i
				self.setLastChatLangID(lang, i)
			if not self.set_aside[lang].retry(lambda i, message: self.dispatchMessage(i, lang, message)):
				self.holdMessages()

	def run(self):
		self.last_ids = {lang: self.getLastChatLangID(lang) for lang in ALL_LANGS}
		self.set_aside = {lang: RetryQueue(lambda: self.delivered) for lang in ALL_LANGS}
		while True:
			self.checkMessages()
			time.sleep(0.1)


if __name__ == "__main__":
	zulip = ZulipDispatcher()
	zulip.register()
	zulip.run()
