#!/bin/bash
exec bash "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/code/tool/quick_start/linux/configure.sh" "$@"
