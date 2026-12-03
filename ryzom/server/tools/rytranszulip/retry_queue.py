"""Messages that a dispatcher could not send, tried again without delaying the others."""

import time

# Returned by a dispatcher when nothing can be sent: it stops and keeps its messages
UNREACHABLE = "unreachable"
RETRY_SECONDS = 1
GIVE_UP_SECONDS = 60


class RetryQueue:
	def __init__(self, delivered, clock=time.time):
		# delivered() counts what went through to the destination
		self.delivered = delivered
		self.clock = clock
		# key: [message, time of the next attempt, end of its delay, delivered() at the start of the delay]
		self.entries = {}

	def __contains__(self, key):
		return key in self.entries

	def add(self, key, message):
		now = self.clock()
		self.entries[key] = [message, now+RETRY_SECONDS, now+GIVE_UP_SECONDS, self.delivered()]

	def hold(self):
		# Nothing is given up because the destination is unreachable
		deadline = self.clock()+GIVE_UP_SECONDS
		for entry in self.entries.values():
			entry[2] = deadline
			entry[3] = self.delivered()

	def retry(self, send):
		"""Try the messages again with send(key, message).

		A message that fails is given up after its delay, and only if something
		else went through meanwhile: otherwise the destination may not work.

		send() returns True (sent), None (never to be sent), False (failed for now)
		or UNREACHABLE, which stops the attempts: retry() then returns False.
		"""
		for key, entry in list(self.entries.items()):
			now = self.clock()
			if now < entry[1]:
				continue
			status = send(key, entry[0])
			if status == UNREACHABLE:
				self.hold()
				return False
			if status is False and (now < entry[2] or self.delivered() == entry[3]):
				entry[1] = now+RETRY_SECONDS
				continue
			if status is False:
				print(f"Giving up message {key}")
			elif status is None:
				print(f"Skipping message {key}")
			del self.entries[key]
		return True
