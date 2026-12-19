#!/usr/bin/env python3
"""The round trip of the corpus tool (pipeline_max_corpus_test), as every corpus script runs it and judges it.

T1 reads each stream of a .max file, writes it back and compares the bytes; T2 (--parse) also parses the streams it
knows, builds them and compares. The tool prints one summary line on the standard output, 'OK <file> <stream>:T1=ok[,T2=ok]
...' or 'FAIL <file> ...' with a tier that failed written FAIL, and exits 0 only when every tier of every stream held.

A run passes only with both, the exit code 0 and an OK line: an exit code of 0 without the line is no round trip (another
mode, another program), and a run that ends without the line (a crash; a file the tool cannot open, exit 2 with a line
on the standard error only) says nothing of either tier, so both count as failed.

    command(corpus, path, parse, temp_dir) -> arguments   the command line (corpus: the program, or the words that run it)
    summary_line(stdout) -> the line, or None
    passed(returncode, stdout) -> bool                    the run held: exit code 0 and an OK line
    tiers(returncode, stdout, parse) -> (T1, T2)          whether each tier of one run held; T2 None without parse
    run(corpus, path, parse, temp_dir, timeout) -> Result  the run, with its summary line, verdict and tiers
"""

import subprocess


def command(corpus, path, parse, temp_dir):
    """The command line of the round trip of path; --temp-dir: the tool writes its temporary files to /tmp/ otherwise."""
    words = list(corpus) if isinstance(corpus, (list, tuple)) else [corpus]
    return words + ["--temp-dir", temp_dir] + (["--parse"] if parse else []) + [path]


def summary_line(stdout):
    """The summary line of a run's standard output (text or bytes), or None when it has none."""
    if isinstance(stdout, bytes):
        stdout = stdout.decode("utf-8", "replace")
    for line in (stdout or "").splitlines():
        if line.startswith("OK ") or line.startswith("FAIL "):
            return line
    return None


def passed(returncode, stdout):
    """Whether the run held: exit code 0 and an OK summary line."""
    line = summary_line(stdout)
    return returncode == 0 and line is not None and line.startswith("OK ")


def tiers(returncode, stdout, parse):
    """(T1 held, T2 held) of one run, T2 None without parse. A run that did not pass fails the tiers its summary line
    writes FAIL; without such a line (none at all, or an OK line with an exit code other than 0) it fails both."""
    if passed(returncode, stdout):
        return True, (True if parse else None)
    line = summary_line(stdout)
    if line is None or ("T1=FAIL" not in line and "T2=FAIL" not in line):
        return False, (False if parse else None)
    return "T1=FAIL" not in line, (("T2=FAIL" not in line) if parse else None)


class Result(object):
    """A run: returncode, stdout, stderr, summary (the summary line or None), passed, t1, t2 (None without parse)."""

    def __init__(self, returncode, stdout, stderr, parse):
        self.returncode = returncode
        self.stdout = stdout
        self.stderr = stderr
        self.summary = summary_line(stdout)
        self.passed = passed(returncode, stdout)
        self.t1, self.t2 = tiers(returncode, stdout, parse)


def run(corpus, path, parse, temp_dir, timeout=None):
    """Runs the round trip of path (T1, and T2 with parse) and judges it."""
    r = subprocess.run(command(corpus, path, parse, temp_dir), capture_output=True, text=True, errors="replace",
                       timeout=timeout)
    return Result(r.returncode, r.stdout, r.stderr, parse)
