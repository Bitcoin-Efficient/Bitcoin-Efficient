# Running a Bitcoin Efficient node and mining

Read [pocp-specification.md](pocp-specification.md) first, section 12 in
particular: it lists the known weaknesses of the consensus design, which has
not had an independent review.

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

A node needs every Bitcoin block up to the fork block: about 900 GB to
download and check, and about a terabyte of disk. It gets them by itself.

While its chain is below the fork block, the node connects to nodes of the
Bitcoin network, which hold exactly these blocks, in addition to its peers on
the Bitcoin Efficient network. It asks them for the headers and blocks up to
the fork block and for nothing else, tells them nothing about Bitcoin
Efficient's own chain, and disconnects from them when it has reached the fork
block (specification, 9.4). In `getpeerinfo` and in the window's list of peers
these connections have the type `bitcoin-history`. Nothing has to be set up
for this; it needs outbound connections to TCP port 8333.

While it is connected to Bitcoin nodes, the node asks them, and not its
Bitcoin Efficient peers, for all but the last 100 blocks below the fork
block. A node that keeps the whole history therefore does not have to send
it to every new node.

| Option | Effect |
| --- | --- |
| `-bitcoinhistory=0` | Do not connect to Bitcoin nodes. The history then comes from Bitcoin Efficient peers that have it. |
| `-bitcoinhistorypeer=<address>` | Use this Bitcoin node, for instance your own, instead of nodes found through Bitcoin's DNS seeds. May be repeated. |
| `-connect=...` | As always, connect only to the nodes named; Bitcoin nodes are then used only if `-bitcoinhistorypeer` names some. |
| `-addnode=<address>` | A Bitcoin Efficient peer named this way is asked for any block, also while Bitcoin nodes are connected. |

On a server with 4 processor cores the first 288,000 blocks, which are small
and make up 18 GB, took 30 minutes this way. The whole history, imported from
files on a server with 16 cores, took 21 hours; expect a day or more.

### From a Bitcoin Core node's block files

The history can also be taken from the files of a Bitcoin Core node that has
synchronised past the fork block, without any network. Stop that node, copy
or move its `blocks` directory into the Bitcoin Efficient data directory, and
start with:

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

Recent Bitcoin Core versions obfuscate their block files unless started with
`-blocksxor=0` before their first synchronisation. Bitcoin Efficient cannot
read obfuscated files.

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

### With the node's built-in miner

It is single-threaded and runs on the CPU:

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
until the first block has arrived.

## Amounts

One BTCE is 100,000 satoshis, so amounts have five decimal places and the
supply limit is 21 billion BTCE (specification, 9.5). The node, its RPC
interface, the wallet and the GUI all count in BTCE. So do the options that
take an amount, such as `-fallbackfee`, `-paytxfee`, `-mintxfee`, `-maxtxfee`
and `-minrelaytxfee`, and fee rates per 1,000 virtual bytes: the default relay
minimum of 1,000 satoshis is 0.01 BTCE/kvB. Fee rates in sat/vB and the values
in `getblocktemplate` are in satoshis, as in Bitcoin. The amount in a
`bitcoin-efficient:` payment URI is in BTCE.

A script or service written for Bitcoin Core's RPC interface reads and writes
amounts in bitcoins of 100,000,000 satoshis. Used unchanged with this node it
would be wrong by a factor of 1,000, so adapt it before it handles coins.

## Post-quantum addresses

A post-quantum address starts with `btce1z`. What is sent to it can only be
spent with a hash-based signature (SLH-DSA-SHA2-256s; specification, 9.6),
which a quantum computer is not known to break. Every wallet starts with the
usual addresses; its owner decides when to switch.

- In the GUI: **Settings > Post-quantum addresses**. On the command line:
  `bitcoin-efficient-cli setwalletflag post_quantum true`. An encrypted wallet
  has to be unlocked for this. The same command with `false`, or the menu
  entry again, switches back.
- After the switch, new receiving addresses and the change of payments are
  post-quantum addresses. `getnewaddress "" quantum` gives one without the
  switch, and `getnewaddress "" bech32` gives one of the usual kind with it.
- Coins the wallet already holds stay at their addresses, under their old
  keys. **Settings > Move coins to a post-quantum address** fills in the Send
  page with a payment of the whole balance to a new address of the wallet;
  check it and press Send. From the command line, send the balance to a new
  address with the fee taken from the amount.
- An input that spends from a post-quantum address has about 7,500 virtual
  bytes, some 110 times a usual one: at 1 satoshi per virtual byte that is
  0.075 BTCE for each coin spent. A transaction can spend 13 such coins at
  most, and a block holds about 130. Outputs below about 0.23 BTCE to such an
  address are refused as dust.
- The post-quantum key of an address is made from one of the wallet's private
  keys, so a backup of the wallet covers it, and so does a backup made before
  the switch: restore it, switch the wallet to post-quantum addresses, and
  run `rescanblockchain`. The wallet keeps the keys of the next 20 addresses
  ready (`-quantumkeypool`); a locked wallet can give out that many, and a
  restored backup finds payments to that many addresses ahead.
- `dumpprivkey` of a post-quantum address gives the private key its key is
  made from. `importprivkey` in a wallet switched to post-quantum addresses
  brings the address with it.
- Keep the wallet file private even if it is encrypted: the encryption covers
  private keys, and a quantum computer could compute them from the public
  keys the file also holds.
- Descriptor wallets and multi-signature scripts have no post-quantum
  addresses. Miners can be paid to one (`btce-miner.py --address btce1z...`).

## Coins held on Bitcoin

Every Bitcoin output unspent at the fork block exists on Bitcoin Efficient
under the same key, with the same number of satoshis: 1 BTC there is 1,000
BTCE here. Transactions signed for one chain are invalid on the other
(specification, 9.2). Importing a Bitcoin private key into this software to
move such coins exposes that key to this software; move the coins on Bitcoin
to a new key first.
