#!/usr/bin/env python3
"""What the tests of the gates run the gate scripts on: a graphics folder, a workspace, a reference export and programs
that write what a test says, all made in the temporary folder, so that the judgment of a whole gate is tested without a
binary and without an asset checkout.

    Gate()                              the folders (graphics, workspace, ref, bin, all under root) with a stub of every
                                        program the gates run
      .source(rel, biped=False)         makes a .max file (its first bytes only) in the graphics folder; biped: with the
                                        mark the scripts tell a file with a biped by
      .project(name, processes, text)   makes a project of the workspace: its process.py and its directories.py
      .reference(rel, content)          makes a file of the reference
      .writes(program, rel, files, code=0, out="", err="")
                                        what a run of a program on a source writes: {place: content}, a place being a path
                                        that starts with the argument it is under: '{-1}' the last argument, '{--ligo}'
                                        the argument after --ligo; and its exit code and messages
      .run(module, args) -> (exit code, output)
                                        runs the main function of a gate module with the arguments, its programs being the
                                        stubs
      .close()                          removes the folders

A program told nothing of a source ends with 3 (nothing to export) and writes nothing. The round trip of the corpus
program holds on every file. The compare modes of the export programs (--compare and its variants) read the two files
as text: the same text is equal, the same text but for '~' at the end is equal but for noise, another text differs, and
each line of the text of the export that the reference does not have is said ("DIFF <line>", or the line itself when it
starts with two spaces, as the details of a compare do).
"""

import contextlib
import io
import json
import os
import shutil
import sys
import tempfile

OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"
SUFFIX = ".cmd" if os.name == "nt" else ".sh"  # the suffix of the stubs, which the gates take for that of their programs
PROGRAMS = ("pipeline_max_corpus_test", "pipeline_max_export_shape", "pipeline_max_export_gltf", "mesh_export",
            "pipeline_max_export_ig", "pipeline_max_export_anim", "pipeline_max_export_zone", "pipeline_max_export_swt",
            "pipeline_max_export_pacs_prim", "pipeline_max_export_veget", "pipeline_max_export_clod",
            "pipeline_max_export_cmb", "pipeline_max_export_skel", "shape_lightmapper", "anim_builder")

STUB = r'''import json, os, sys
program, args = sys.argv[1], sys.argv[2:]
here = os.path.dirname(os.path.abspath(__file__))
if program == "pipeline_max_corpus_test":
    print("OK %s Scene:T1=ok,T2=ok" % args[-1])
    sys.exit(0)
for mode in ("--compare", "--compare-lightmap-mask", "--compare-mapext-mask"):
    if mode in args:
        a, b = (open(p, encoding="latin-1").read() for p in args[args.index(mode) + 1:args.index(mode) + 3])
        verdict = "IDENTICAL" if a == b else "FLOATEQ" if a.rstrip("~") == b.rstrip("~") else "DIFF"
        if verdict == "DIFF":
            for line in a.splitlines():
                if line not in b.splitlines():
                    print(line if line.startswith("  ") else "DIFF %s" % line)
        print("VERDICT %s" % verdict)
        sys.exit(1 if verdict == "DIFF" else 0)
with open(os.path.join(here, "writes.json")) as f:
    writes = json.load(f).get(program, {})
name = next((n for n in writes if any(os.path.basename(a).lower() == n for a in args)), None)
if name is None:
    sys.exit(3)
told = writes[name]
for place, content in told["files"].items():
    under, _, rest = place[1:].partition("}")
    folder = args[int(under)] if under.lstrip("-").isdigit() else args[args.index(under) + 1] if under in args else None
    if folder is None:
        continue
    path = os.path.normpath(folder + rest)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(content.encode("latin-1"))
sys.stdout.write(told["out"])
sys.stderr.write(told["err"])
sys.exit(told["code"])
'''


class Gate(object):
    def __init__(self):
        self.root = tempfile.mkdtemp(prefix="gate_stubs_")
        self.graphics, self.workspace, self.ref, self.bin = (os.path.join(self.root, n)
                                                             for n in ("graphics", "workspace", "ref", "bin"))
        for d in (self.graphics, self.workspace, self.ref, self.bin):
            os.makedirs(d)
        self._writes = {}
        with open(os.path.join(self.bin, "stub.py"), "w") as f:
            f.write(STUB)
        for program in PROGRAMS:
            path = os.path.join(self.bin, program + SUFFIX)
            with open(path, "w", newline="") as f:
                if os.name == "nt":
                    f.write('@"%s" -I "%%~dp0stub.py" %s %%*\r\n@exit /b %%ERRORLEVEL%%\r\n' % (sys.executable, program))
                else:
                    f.write('#!/bin/sh\nexec "%s" -I "$(dirname "$0")/stub.py" %s "$@"\n' % (sys.executable, program))
            os.chmod(path, 0o755)
        self._tell()

    def close(self):
        shutil.rmtree(self.root, ignore_errors=True)

    @staticmethod
    def _write(path, data):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)

    def _tell(self):
        with open(os.path.join(self.bin, "writes.json"), "w") as f:
            json.dump(self._writes, f)

    def source(self, rel, biped=False):
        path = os.path.normpath(os.path.join(self.graphics, rel))
        self._write(path, OLE_MAGIC + ("Biped Object" if biped else rel).encode("utf-16-le"))
        return path

    def project(self, name, processes, text):
        folder = os.path.join(self.workspace, name)
        self._write(os.path.join(folder, "directories.py"), text.encode())
        self._write(os.path.join(folder, "process.py"), ("ProcessToComplete = %r\n" % (list(processes),)).encode())

    def reference(self, rel, content):
        self._write(os.path.normpath(os.path.join(self.ref, rel)), content.encode("latin-1"))

    def writes(self, program, rel, files, code=0, out="", err=""):
        self._writes.setdefault(program, {})[os.path.basename(rel).lower()] = {"files": files, "code": code, "out": out, "err": err}
        self._tell()

    def run(self, module, args):
        out = io.StringIO()
        argv, exe = sys.argv, module.EXE
        sys.argv, module.EXE = [module.__file__] + args, SUFFIX
        try:
            with contextlib.redirect_stdout(out):
                try:
                    code = module.main()
                except SystemExit as e:
                    code = e.code
        finally:
            sys.argv, module.EXE = argv, exe
        return code, out.getvalue()
