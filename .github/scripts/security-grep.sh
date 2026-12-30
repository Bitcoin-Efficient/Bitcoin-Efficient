#!/usr/bin/env bash

set -euo pipefail

# Keep this deliberately conservative: these patterns catch common credential
# formats without treating ordinary passwords or placeholder examples as secrets.
readonly PATTERN='(-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----|gh[pousr]_[A-Za-z0-9_]{36,}|github_pat_[A-Za-z0-9_]{20,}|AKIA[0-9A-Z]{16}|ASIA[0-9A-Z]{16}|AIza[0-9A-Za-z_-]{35}|dop_v1_[A-Za-z0-9]{40,}|xox[baprs]-[A-Za-z0-9-]{20,}|sk_(live|test)_[A-Za-z0-9]{20,}|npm_[A-Za-z0-9]{36}|pypi-AgENd[A-Za-z0-9_-]{30,}|sk-[A-Za-z0-9_-]{32,})'

if matches="$(grep -RHlI -E \
    --exclude-dir='.git' \
    --exclude-dir='depends' \
    --exclude='*.min.js' \
    --exclude='*.map' \
    "$PATTERN" .)"; then
    echo "::error::Potential credential or private-key material found:"
    while IFS= read -r file; do
        echo "::error::$file"
    done <<< "$matches"
    echo "Remove the credential and rotate it if it is real."
    exit 1
fi

echo "Grep security scan passed: no known credential formats found."
