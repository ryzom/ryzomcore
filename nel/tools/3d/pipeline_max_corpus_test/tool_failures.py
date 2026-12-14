"""The tools expected to fail on files of the graphics folder: the list gltf_corpus_expected_failures.txt, read by
gltf_corpus.py (--expected-tool-failures), by clod_corpus.py (its clod entries) and by shape_corpus.py (its shape
entries).

One <tool>:<path> per line, the path relative to the graphics folder, '#' starts a comment. A tool name followed by '?'
(<tool>?:<path>) is a file whose tool fails in one version of the graphics folder and builds in another: it may fail or
not, and a failure is expected. A tool fails on a file the list does not name, or does not on a file the list names
without '?': the test fails."""

import collections


def read(list_path, known_tools=None):
    """Returns ({path (lower case, '/'): {tool: optional}}, None), or (None, the error text) for a line that is not
    <tool>:<path>, or whose tool is not one of known_tools (every name is taken when known_tools is None)."""
    expected = collections.defaultdict(dict)
    with open(list_path, encoding="utf-8") as f:
        for number, line in enumerate(f, 1):
            e = line.split("#", 1)[0].strip()
            if not e:
                continue
            tool, _, rel = e.partition(":")
            optional = tool.endswith("?")
            if optional:
                tool = tool[:-1]
            if not tool or not rel or (known_tools is not None and tool not in known_tools):
                return None, ("%s:%d: '%s' is not <tool>:<path> or <tool>?:<path>%s"
                              % (list_path, number, e,
                                 ", the tool one of " + ", ".join(known_tools) if known_tools is not None else ""))
            expected[rel.replace("\\", "/").lower()][tool] = optional
    return expected, None


def verdict(failed, expected_tools):
    """Compares the tools that failed on a file with those the list gives it (expected_tools: {tool: optional}): returns
    'expected' when every tool that failed is listed and every tool listed without '?' failed, 'unexpected' when a tool
    failed that is not listed, 'did not' when a tool listed without '?' did not fail, or None when nothing failed
    and nothing is required."""
    required = set(t for t, optional in expected_tools.items() if not optional)
    if failed - set(expected_tools):
        return "unexpected"
    if required - failed:
        return "did not"
    return "expected" if failed else None
