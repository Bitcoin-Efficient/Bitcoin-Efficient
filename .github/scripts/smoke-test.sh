#!/usr/bin/env bash
# Checks that built programs run: starts a regtest node from the given
# directory, creates a wallet, mines one block and stops the node. With a
# second argument, also starts the GUI program and checks that it answers.
# Usage: smoke-test.sh <directory with bitcoin-efficientd and bitcoin-efficient-cli> [GUI program]
set -euo pipefail

bin=$1
gui=${2:-}
ext=""
if [ -f "$bin/bitcoin-efficientd.exe" ]; then ext=.exe; fi
daemon="$bin/bitcoin-efficientd$ext"
client="$bin/bitcoin-efficient-cli$ext"
pid=""
trap 'if [ -n "$pid" ]; then kill "$pid" 2> /dev/null || true; fi' EXIT

new_datadir() {
  datadir=$(mktemp -d)
  if command -v cygpath > /dev/null; then datadir=$(cygpath -w "$datadir"); fi
}

call() { "$client" -regtest -datadir="$datadir" "$@"; }

wait_for_node() {
  for _ in $(seq 90); do
    if call getblockcount > /dev/null 2>&1; then return 0; fi
    if ! kill -0 "$pid" 2> /dev/null; then break; fi
    sleep 1
  done
  echo "The node did not answer." >&2
  tail -n 20 "$datadir/regtest/debug.log" >&2 || true
  exit 1
}

"$daemon" -version | head -n 1

new_datadir
"$daemon" -regtest -datadir="$datadir" -listen=0 -printtoconsole=0 &
pid=$!
wait_for_node
call createwallet smoke > /dev/null
address=$(call getnewaddress)
call generatetoaddress 1 "$address" > /dev/null
height=$(call getblockcount)
if [ "$height" != 1 ]; then
  echo "Expected one block, found $height." >&2
  exit 1
fi
call stop > /dev/null
wait "$pid"
pid=""
echo "Node: wallet created and one block mined to $address."

if [ -n "$gui" ]; then
  new_datadir
  "$gui" -regtest -datadir="$datadir" -server -listen=0 -splash=0 -min &
  pid=$!
  wait_for_node
  call stop > /dev/null
  wait "$pid"
  pid=""
  echo "GUI: started, answered and stopped."
fi