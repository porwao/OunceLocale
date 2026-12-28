#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the tests on the host: tests/run.sh [PYTHON]
# First build the console side: make -C module && make -C tests/fixtures.
# PYTHON needs the unicorn package (tests/requirements.txt).
set -eu
cd "$(dirname "$0")/.."
python="${1:-python3}"
out=tests/build
mkdir -p "$out"
${CXX:-g++} -std=c++17 -Wall -Wextra -Werror -g -fsanitize=address,undefined -Iinclude \
    tests/test_core.cpp source/locale_catalog.cpp source/override_store.cpp source/title_name.cpp source/home_logo.cpp source/absence.cpp source/title_check.cpp \
    -lz -o "$out/test_core"

# The two suites share nothing: run them side by side.
"$out/test_core" module/build/locale_module.nso "$out/sdcard" & core=$!
"$python" tests/test_module.py "$out/test_core" module/build/locale_module.nso tests/fixtures/build & module=$!
status=0
wait $core || status=1
wait $module || status=1
exit $status
