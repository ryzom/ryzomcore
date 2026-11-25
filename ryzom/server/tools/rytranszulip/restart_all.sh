#!/bin/bash

# A restart can leave the previous python processes alive, and they would handle the messages again
for script in translator ios_dispatcher ios_fetcher shard_commands zulip_dispatcher zulip_fetcher zulip_presence; do
	pkill -f "$script.py"
done

shard restart rtz.deepl_de
shard restart rtz.deepl_en
shard restart rtz.deepl_es
shard restart rtz.deepl_fr
shard restart rtz.deepl_ru
shard restart rtz.ios_dispatcher
shard restart rtz.ios_fetcher
shard restart rtz.shard_command
shard restart rtz.zulip_dispatcher
shard restart rtz.zulip_fetcher
shard restart rtz.zulip_presence
