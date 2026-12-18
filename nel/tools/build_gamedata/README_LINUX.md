# build_gamedata on Linux

The pipeline runs natively on a Linux host (tested on WSL1 Ubuntu 26.04), with the tools of `build_linux/tools/bin`.

- The root is the folder that holds `.nel`; `.nel/config.json` is the options file. Nothing mounts `R:` there: `0_setup.py`
  writes the buildsite (`.nel/buildsite_<host>_linux.py`) with real absolute paths and an empty tool suffix. The C++ tools
  map `R:` paths of the static cfg files (`processes/*/*.cfg`) to the root themselves (`CPath::mapProjectDrive`).
  Python code that reads such a path uses `mapProjectPath()` of `configuration/scripts.py`.
- Environment: source `.nel/path_config.sh` (RC_TOOLS_DIRS_RELEASE, RC_PARALLEL_FILES...), then
  `python3 0_setup.py -p`, `1_export.py`, `2_build.py`, `3_install.py`, `a1_worldedit_data.py`, `b1_client_dev.py`,
  `b2_shard_data.py`, `b3_shard_dev.py` as on Windows.
- `native_tools/exec_timeout` replaces the Windows only `exec_timeout` tool. The tile editor, the world editor land exporter
  (ligo process), the sign tool, `lzma`/`xdelta` of the client patch are Windows programs and are not available.
- Max files: with no max export tool, the exports already in `pipeline/export` are used. `python3 1_export.py --reference`
  downloads the reference export (214 MiB, 1.1 GiB extracted) into `.nel/temp/reference_export` and extracts it into
  `pipeline/export` without overwriting. `"Experimental": { "DirectMaxExporters": true }` in `.nel/config.json`
  (or the environment variable RC_DIRECT_MAX_EXPORTERS=1 at `0_setup.py -p`) exports the max files with the
  `pipeline_max_export_*` tools instead of the modelling program, one input per process, in parallel.
