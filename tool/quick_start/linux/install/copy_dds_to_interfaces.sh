#!/bin/bash
# This script copies lost interface graphics to the interface installation directory
cd "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)" || exit 1
[ -d ./pipeline/install/interfaces ] || exit 0
cp -f ./pub/assets/interfaces/* ./pipeline/install/interfaces/ 2> /dev/null
cp -f ./pipeline/install/interfaces/login_bg.dds ./pipeline/install/interfaces/launcher_bg_1.dds 2> /dev/null
mv -f ./pipeline/install/interfaces/login_bg.dds ./pipeline/install/interfaces/launcher_bg_0.dds 2> /dev/null
exit 0
