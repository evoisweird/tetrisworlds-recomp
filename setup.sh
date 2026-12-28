#!/usr/bin/env bash
# Fetch what the project builds on: the xboxrecomp toolkit at the version it was
# written for, with the changes in patches/, and a Python with capstone.
set -euo pipefail
cd "$(dirname "$0")"
commit=e71693bb389e604cefd2f39dc35cc18b1a8ff5c2     # v0.19.0
if [ -e xboxrecomp ]; then
    echo "xboxrecomp/ is already here; delete it to fetch it again"
else
    rm -rf xboxrecomp.new
    git init -q xboxrecomp.new
    git -C xboxrecomp.new fetch -q --depth 1 https://github.com/sp00nznet/xboxrecomp.git "$commit"
    git -C xboxrecomp.new -c advice.detachedHead=false checkout -q FETCH_HEAD
    for p in patches/*.patch; do
        echo "applying ${p#patches/}"
        git -C xboxrecomp.new apply --whitespace=nowarn "$PWD/$p"
    done
    mv xboxrecomp.new xboxrecomp
fi
[ -x .venv/bin/python ] || python3 -m venv .venv
.venv/bin/python -m pip install -q --disable-pip-version-check capstone==5.0.9
echo "Ready."
