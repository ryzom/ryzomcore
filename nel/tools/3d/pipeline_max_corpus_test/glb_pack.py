"""glb_pack.py: packs a .gltf of the .max converter and the .bin it names into a .glb, as no tool of ours writes one:
the JSON without the "uri" member of its one buffer (every other byte of the text as it is), padded with spaces to
four bytes, then the .bin as the binary chunk, padded with zeros. The result is read back and checked: one buffer
without a "uri", of the length of the binary chunk but its padding.

For the route tests of such a file (gltf_props_route.py --glb, gltf_routes_equivalence.py --glb), which import it:
pack(), json_text() of a .glb, with_json() that puts another JSON text into a .glb and keeps its other chunks.

usage: glb_pack.py <file.gltf> <file.glb>
"""
import json
import os
import struct
import sys

GLB_MAGIC = 0x46546C67
CHUNK_JSON = 0x4E4F534A
CHUNK_BIN = 0x004E4942


def _chunk(kind, data, pad):
	data = data + pad * ((4 - len(data) % 4) % 4)
	return struct.pack('<II', len(data), kind) + data


def _container(json_bytes, rest):
	"""A .glb of a JSON text (padded here) and the chunks after it, as they are."""
	body = _chunk(CHUNK_JSON, json_bytes, b' ') + rest
	return struct.pack('<III', GLB_MAGIC, 2, 12 + len(body)) + body


def text_without_buffer_uri(text):
	"""The JSON text of a converter's .gltf without the "uri" of its one buffer, every other byte as it is, and that uri.
	Raises ValueError for a text not laid out as the converter writes it (one buffer, its "uri" written once and
	without white space)."""
	doc = json.loads(text)
	buffers = doc.get('buffers')
	if not isinstance(buffers, list) or len(buffers) != 1 or not isinstance(buffers[0].get('uri'), str):
		raise ValueError('the glTF does not have one buffer with a uri')
	uri = buffers[0]['uri']
	# the member as the converter's writer writes it (with or without escapes of the letters outside ASCII)
	members = [m for m in ('"uri":' + json.dumps(uri, ensure_ascii=False), '"uri":' + json.dumps(uri)) if text.count(m) == 1]
	if not members:
		raise ValueError('the text of the glTF does not hold the uri of its buffer once')
	member = members[0]
	begin = text.index(member)
	end = begin + len(member)
	# with the comma before it, or the one after it
	if begin > 0 and text[begin - 1] == ',':
		begin -= 1
	elif end < len(text) and text[end] == ',':
		end += 1
	out = text[:begin] + text[end:]
	again = json.loads(out)
	if len(again.get('buffers', [])) != 1 or 'uri' in again['buffers'][0]:
		raise ValueError('the uri taken out of the text is not the one of the buffer')
	return out, uri


def pack(gltf_path, glb_path):
	"""Writes the .glb of a converter's .gltf and its .bin; its path."""
	with open(gltf_path, 'rb') as f:
		text = f.read().decode('utf-8')
	without, uri = text_without_buffer_uri(text)
	with open(os.path.join(os.path.dirname(gltf_path), uri), 'rb') as f:
		bin_data = f.read()
	glb = _container(without.encode('utf-8'), _chunk(CHUNK_BIN, bin_data, b'\0'))
	check(glb, len(bin_data))
	with open(glb_path, 'wb') as f:
		f.write(glb)
	return glb_path


def chunks(glb):
	"""The chunks of a .glb: [(type, data)], the padding included. Raises ValueError for bytes that are no .glb the
	format allows."""
	if len(glb) < 12:
		raise ValueError('fewer than the 12 bytes of a header')
	magic, version, length = struct.unpack_from('<III', glb, 0)
	if magic != GLB_MAGIC or version != 2 or length != len(glb):
		raise ValueError('not a .glb of version 2 of its length')
	out = []
	at = 12
	while at < len(glb):
		if len(glb) - at < 8:
			raise ValueError('a chunk header cut short at byte %d' % at)
		size, kind = struct.unpack_from('<II', glb, at)
		if size % 4 or at + 8 + size > len(glb):
			raise ValueError('chunk %d at byte %d of %d bytes' % (len(out) + 1, at, size))
		out.append((kind, glb[at + 8:at + 8 + size]))
		at += 8 + size
	if not out or out[0][0] != CHUNK_JSON:
		raise ValueError('the first chunk is not the JSON')
	return out


def check(glb, bin_length):
	"""The packed .glb reads back: one buffer without a uri, the binary chunk its bytes and at most three of padding."""
	parts = chunks(glb)
	doc = json.loads(parts[0][1].decode('utf-8'))
	buffers = doc.get('buffers', [])
	if len(buffers) != 1 or 'uri' in buffers[0] or len(parts) < 2 or parts[1][0] != CHUNK_BIN:
		raise ValueError('the .glb does not have its buffer as its binary chunk')
	if buffers[0].get('byteLength') != bin_length or not 0 <= len(parts[1][1]) - bin_length <= 3:
		raise ValueError('the binary chunk is not the buffer')


def json_text(glb):
	"""The JSON text of a .glb, without the padding of its chunk."""
	return chunks(glb)[0][1].decode('utf-8').rstrip(' ')


def with_json(glb, text):
	"""The .glb with another JSON text, every chunk after it as it was."""
	parts = chunks(glb)
	rest = b''.join(struct.pack('<II', len(data), kind) + data for kind, data in parts[1:])
	return _container(text.encode('utf-8'), rest)


def main():
	if len(sys.argv) != 3:
		print(__doc__)
		return 2
	pack(sys.argv[1], sys.argv[2])
	return 0


if __name__ == '__main__':
	sys.exit(main())
