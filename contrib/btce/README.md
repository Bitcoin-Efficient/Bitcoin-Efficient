# Bitcoin Efficient tools

## btce-miner.py

A miner for both Proof of Computation lanes that searches on a GPU through
OpenCL. It takes work from a node with `getblocktemplate` and submits blocks
with `submitblock`, so it can run on a different machine than the node.

Requirements: Python 3 (tested with 3.10 and 3.11), the packages `pyopencl`
and `numpy`, and an OpenCL driver for the device. Without them only
`--device cpu` works, which is plain Python and meant for testing.

```text
btce-miner.py --list-devices
btce-miner.py --selftest
btce-miner.py --benchmark 10 --lane post --post-size 22
btce-miner.py --rpccookiefile ~/.bitcoin-efficient/.cookie --address <address> --lane hashcash
btce-miner.py --rpcurl http://node:8632 --rpcuser <user> --rpcpassword <password> --address <address> --lane post --post-size 24
```

- `--selftest` compares the device's results with the CPU's in both lanes.
  Run it once for every device and driver version.
- One instance mines one lane on one device. Start two for both lanes.
- New work is fetched every 15 seconds (`--refresh`) and whenever the chain
  tip changes, so the block time and its target stay current.
- The coinbase holds the output the node's template requires and pays the rest
  to `--address`.
- A result from the device is recomputed on the CPU before it is submitted.
  The miner stops if the device is wrong or the node refuses three blocks in
  a row.
- PoST datastores are built on the CPU, in Python, once per epoch, and copied
  to the device. `--post-size 24` takes about half a minute and 512 MiB on the
  device; every step more doubles both.
- After three PoST blocks in a row the chain needs a hashcash block; the miner
  waits for one.

A node gives out work only when it has a peer and a recent tip. The first
miner of a new network starts its node with `-solomining`.

`test/functional/feature_btce_miner.py` runs the miner against a node. Its
OpenCL part uses whatever OpenCL device works on the machine, including
software ones, and is skipped if there is none.
