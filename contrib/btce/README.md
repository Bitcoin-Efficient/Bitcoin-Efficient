# Bitcoin Efficient tools

## btce-miner.py

A miner for both Proof of Computation lanes. It searches on a GPU through
OpenCL, gets its work from a node with `getblocktemplate` and submits blocks
with `submitblock`, so it does not have to run on the same machine as the
node.

Requirements: Python 3 (tested with 3.10 and 3.11), the packages `pyopencl`
and `numpy`, and an OpenCL driver for the device. Without them, only
`--device cpu` works. That mode is plain Python and is meant for testing.

```text
btce-miner.py --list-devices
btce-miner.py --selftest
btce-miner.py --benchmark 10 --lane post --post-size 22
btce-miner.py --rpccookiefile ~/.bitcoin-efficient/.cookie --address <address> --lane hashcash
btce-miner.py --rpcurl http://node:8632 --rpcuser <user> --rpcpassword <password> --address <address> --lane post --post-size 24
```

- `--selftest` compares the device's results with the CPU's in both lanes.
  Run it once for each device and driver version.
- One instance mines one lane on one device. To mine both lanes, start two
  instances.
- The miner fetches new work every 15 seconds (`--refresh`) and whenever the
  chain tip changes, so that the block time and its target stay current.
- The coinbase contains the output the node's template requires and pays the
  rest to `--address`.
- Every result from the device is recomputed on the CPU before it is
  submitted. The miner stops if the device gives a wrong result or the node
  rejects three blocks in a row.
- PoST datastores are built on the CPU, in Python, once per epoch, and copied
  to the device. `--post-size 24` takes about half a minute and 512 MiB on the
  device; each additional step doubles both.
- After three PoST blocks in a row, the chain needs a hashcash block, and the
  miner waits for one.

A node hands out work only when it has a peer and a recent tip. The first
miner on a new network must start its node with `-solomining`.

`test/functional/feature_btce_miner.py` runs the miner against a node. Its
OpenCL part uses any OpenCL device that works on the machine, including
software ones, and is skipped if there is none.

## btce-stratum.py

A stratum server for the hashcash lane, for SHA-256 mining hardware. It takes
work from a node with `getblocktemplate`, hands it to the miners that connect
to it, and submits the blocks they find with `submitblock`.

Requirements: Python 3.7 or later. It uses no other packages.

```text
btce-stratum.py --rpccookiefile ~/.bitcoin-efficient/.cookie
btce-stratum.py --rpcurl http://node:8632 --rpcuser <user> --rpcpassword <password> --port 3333
btce-stratum.py --help
```

A miner connects to `stratum+tcp://<host>:3333` with its own Bitcoin
Efficient address as the user name, optionally followed by a dot and a worker
name, and any password.

- It is a solo server. A block pays the address of the miner that found it
  and the output the node's template requires. Nothing is pooled, and the
  server holds no funds.
- The node checks each address. All workers on one connection must use the
  same address.
- The share difficulty starts at 1,000,000 and follows each miner's hash rate,
  towards one share in ten seconds (`--share-interval`). `d=<number>` in the
  password fixes it.
  Shares only measure hash rate.
- Version rolling (BIP 310) is offered for the bits BIP 320 leaves to miners.
  The bits that name the lane cannot be rolled.
- New work is sent when the chain tip changes and every 15 seconds
  (`--refresh`).
- A block that cannot be given to the node is written to
  `btce-stratum-block-<hash>.hex` in `--block-dir`, for `submitblock`.
- The node should run with `-solomining` until a block has been found.

`doc/btce-node.md` has the other options, a sample service file and what to
enter at a rental service. `test/functional/feature_btce_stratum.py` runs the
server against a node and plays the miners. The live main-network server has
been used by SHA-256 hardware rented through MiningRigRentals. It has not yet
found a block.
