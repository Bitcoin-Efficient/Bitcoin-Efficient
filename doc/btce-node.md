# Running a Bitcoin Efficient node and mining

Read [pocp-specification.md](pocp-specification.md) first, section 12 in
particular. The consensus design has not been reviewed independently, and the
steps below have only been tried in the small: never with Bitcoin's whole
history, and never on a public network.

The main network starts once its launch parameters are final in
`src/btcelaunch.h`. A build in which they are not refuses the main network,
except offline with `-prelaunch`.

| | |
| --- | --- |
| Peer-to-peer port | 8633 (TCP) |
| RPC port | 8632; never open it to the internet |
| Data directory | `~/.bitcoin-efficient` on Linux, `%APPDATA%\BitcoinEfficient` on Windows |
| Addresses | start with `btce1`, `E` or `e` |

## 1. Get Bitcoin's history

A node needs every Bitcoin block up to the fork block. A node that joins an
existing network downloads them from its peers. The first node of a network
has no peers to ask, and takes them from a Bitcoin Core node that has
synchronised past the fork block. Stop that node, copy or move its `blocks`
directory into the Bitcoin Efficient data directory, and start with:

```text
src/bitcoin-efficientd -connect=0 -reindex
```

The block files are used where they are, so the history is on disk once.
Bitcoin blocks above the fork block are rejected.

`-loadblock=<file>` also imports a block file, but only one whose blocks are
in chain order: a block that comes before its parent in the file is skipped.
Bitcoin Core writes its block files in the order it downloaded the blocks, so
they cannot be imported this way. `contrib/linearize` writes a file in chain
order from a running Bitcoin Core node. Blocks imported with `-loadblock` are
stored a second time.

Known obstacles:

- Recent Bitcoin Core versions obfuscate their block files unless started with
  `-blocksxor=0` before their first synchronisation. This code cannot read
  obfuscated files.
- This code base is Bitcoin Core as of March 2021. That it validates Bitcoin's
  chain up to a 2026 block has not been run. Expect several days and about a
  terabyte of disk.

## 2. Run the node

```text
src/bitcoin-efficientd -daemon
```

Open TCP port 8633 to the internet if the node is to accept connections.
`bitcoin-efficient-qt` is the same node with a window.

## 3. Mine

Both lanes start at Bitcoin's difficulty and become easier for every day
without a block (specification, section 7). With one current ASIC the first
block is to be expected after about two weeks, with a laptop GPU or a CPU
after about five weeks. Until the first block nothing confirms.

### With a GPU

`contrib/btce/btce-miner.py` mines either lane on an OpenCL device. It needs
Python 3 with the packages `pyopencl` and `numpy`, and the GPU vendor's OpenCL
driver. It may run on another machine than the node.

```text
pip install pyopencl numpy
contrib/btce/btce-miner.py --list-devices
contrib/btce/btce-miner.py --selftest
contrib/btce/btce-miner.py --rpccookiefile ~/.bitcoin-efficient/.cookie --address <your address> --lane hashcash
contrib/btce/btce-miner.py --rpccookiefile ~/.bitcoin-efficient/.cookie --address <your address> --lane post --post-size 24
```

Run `--selftest` once for every device: it compares the device's results with
the CPU's in both lanes. The miner takes work from the node with
`getblocktemplate`, fetches it anew every 15 seconds so that the block time and
the target stay current, builds the coinbase the template calls for, and
submits what it finds. One instance mines one lane on one device.

For the PoST lane the miner builds the datastore on the CPU, in Python, once
per epoch: about half a minute for `--post-size 24` (512 MiB on the device, up
to three times that in the miner's memory), four times as long for every two
steps more. A larger datastore makes every attempt count for more
(specification, 6.7).

Measured on an AMD Radeon 880M, the integrated GPU of a laptop:

| Lane | Rate |
| --- | --- |
| Hashcash | 282 million attempts per second |
| PoST, 2^20 entries | 13.2 million attempts per second |
| PoST, 2^22 entries | 9.7 million per second, each worth 4 of the above |
| PoST, 2^24 entries | 8.3 million per second, each worth 16 |

At the hashcash rate of that GPU, the simulation behind the table in the
specification gives a first block after about 34 days.

`getblocktemplate` refuses to give out work while the node has no peers, or
when its tip is more than a day old, which is the state of every node while
the network waits for its first block. Start the node the miner uses with
`-solomining` to lift both restrictions. Use it only on nodes that mine.

### With the node's test miner

The built-in miner is single-threaded and runs on the CPU:

```text
src/bitcoin-efficient-cli generatetoaddress 1 <your address> 20000000
src/bitcoin-efficient-cli generatetoaddress 1 <your address> 2000000 post
```

The first line tries the hashcash lane, the second the PoST lane (start the
node with `-postsize=<20..26>`; the datastore and its tree take from 64 MiB to
4 GiB of memory). Each call fixes the block's time, and with it the target,
when it starts. While the chain is waiting, repeat calls with a limited number
of tries, as above, so that later calls get the easier target.

### Other mining software

Other software uses `getblocktemplate` as the GPU miner does. Its coinbase
must hold the output the template requires (specification, 9.1), and it must
not change the block time beyond `pocp.bitsmaxtime` without fetching a new
template. For a PoST block it sets the lane in the block version, uses
`pocp.postbits` as `nBits`, and adds the commitment output and the proof
(specification, section 6).

### While the chain waits

A day after the fork block's timestamp, a node whose tip is still the fork
block considers itself to be synchronising, as Bitcoin Core does with an old
tip, and does not relay transactions. Start nodes with `-maxtipage=31536000`
until the first block has arrived. This follows from the inherited code and
was not exercised on a launched network.

## Coins held on Bitcoin

Every Bitcoin output unspent at the fork block exists on Bitcoin Efficient
under the same key. Transactions signed for one chain are invalid on the other
(specification, 9.2). Importing a Bitcoin private key into this software to
move such coins exposes that key to this software; move the coins on Bitcoin
to a new key first.
