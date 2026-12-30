# Running a Bitcoin Efficient node and mining

Read [pocp-specification.md](pocp-specification.md) first, especially
section 12. It lists the known weaknesses of the consensus design, which has
not been independently reviewed.

The main network was launched on 8 December 2026. Its fork block is Bitcoin
block 979,220, `00000000000000000000513b3ff7e464acb89257caa2afad72bd929b95803831`,
and the launch parameters in `src/btcelaunch.h` are final. `-prelaunch` starts
a node without any network activity, for example to create a wallet offline.

| | |
| --- | --- |
| Peer-to-peer port | 8633 (TCP) |
| RPC port | 8632; never open it to the internet |
| Data directory | `~/.bitcoin-efficient` on Linux, `%APPDATA%\BitcoinEfficient` on Windows |
| Addresses | Start with `btce1`, `E` or `e` |

## 1. Get Bitcoin's history

A node needs every Bitcoin block up to the fork block. That is about 900 GB
to download and verify, and about a terabyte of disk space. The node fetches
these blocks by itself.

While its chain is below the fork block, the node connects to nodes of the
Bitcoin network, which already hold these blocks, as well as to its peers on
the Bitcoin Efficient network. It asks the Bitcoin nodes only for the headers
and blocks up to the fork block, tells them nothing about Bitcoin Efficient's
own chain, and disconnects from them once it reaches the fork block
(specification, 9.4). In `getpeerinfo` and in the GUI's peer list, these
connections have the type `bitcoin-history`. No setup is needed; the node only
has to be able to make outbound connections to TCP port 8333.

While Bitcoin nodes are connected, the node requests all but the last 100
blocks below the fork block from them rather than from its Bitcoin Efficient
peers. This means a node that keeps the whole history does not have to send
it to every new node.

| Option | Effect |
| --- | --- |
| `-bitcoinhistory=0` | Do not connect to Bitcoin nodes. The history then comes from Bitcoin Efficient peers that have it. |
| `-bitcoinhistorypeer=<address>` | Use this Bitcoin node (your own, for example) instead of nodes found through Bitcoin's DNS seeds. Can be given more than once. |
| `-connect=...` | As usual, connect only to the named nodes. Bitcoin nodes are then used only if `-bitcoinhistorypeer` names some. |
| `-addnode=<address>` | A Bitcoin Efficient peer added this way is asked for any block, even while Bitcoin nodes are connected. |

On a server with 4 processor cores, downloading the first 288,000 blocks
(which are small and total 18 GB) took 30 minutes. Importing the whole history
from files on a 16-core server took 21 hours, so expect a full download to
take a day or more.

### From a Bitcoin Core node's block files

You can also import the history from the files of a Bitcoin Core node that
has synchronised past the fork block, without using the network. Stop that
node, copy or move its `blocks` directory into the Bitcoin Efficient data
directory, and start with:

```text
src/bitcoin-efficientd -connect=0 -reindex
```

The block files are used in place, so the history is stored on disk only
once. Bitcoin blocks above the fork block are rejected.

`-loadblock=<file>` also imports a block file, but only if its blocks are in
chain order: a block that appears in the file before its parent is skipped.
Bitcoin Core writes blocks to its files in the order it downloaded them, so
its files cannot be imported this way. `contrib/linearize` can write a file in
chain order from a running Bitcoin Core node. Blocks imported with
`-loadblock` are stored a second time.

Recent Bitcoin Core versions obfuscate their block files unless they were
started with `-blocksxor=0` before their first synchronisation. Bitcoin
Efficient cannot read obfuscated files.

## 2. Run the node

```text
src/bitcoin-efficientd -daemon
```

To accept incoming connections, open TCP port 8633 to the internet.
`bitcoin-efficient-qt` is the same node with a graphical interface.

## 3. Mine

Both lanes start at Bitcoin's difficulty and get easier each day that passes
without a block (specification, section 7). The live main network launched at
Bitcoin block 979220 and is now easing under that rule. Its first block has not
yet been found. At the current target, 225 TH/s has a median first-block time
of about 10.33 days, 1 PH/s about 8.19 days, 10 PH/s about 4.91 days and
30 PH/s about 3.42 days, if that delivered hash rate is continuous. These are
median estimates, not promises. Nothing confirms until the first block is mined.

Every block pays 95 percent of its reward to its miner and 5 percent to the
launch script (specification, 9.1). The node's miner, the GPU miner and the
stratum server all build the coinbase that way.

### With SHA-256 hardware

`contrib/btce/btce-stratum.py` is a stratum server for the hashcash lane. It
takes work from a node, hands it to any number of miners, and passes the
blocks they find back to the node. It needs Python 3.7 or later and no other
packages, and normally runs on the same machine as the node:

```text
src/bitcoin-efficientd -daemon -solomining
contrib/btce/btce-stratum.py --rpccookiefile ~/.bitcoin-efficient/.cookie
```

`-solomining` is explained under "With a GPU" below. Start the server once
the node has all blocks: a node with `-solomining` hands out work while it is
still catching up, and that work is wasted. The server listens on TCP
port 3333. Open that port to the miners, and keep the RPC port closed.

A miner, or the service a miner is rented from, is given:

| Setting | Value |
| --- | --- |
| Algorithm | SHA-256. AsicBoost (version rolling) is supported. |
| Pool address | `stratum+tcp://<host name or address of the server>:3333`. The project's first node runs a server at `stratum+tcp://seed.bitcoinefficient.com:3333`. |
| User name, or worker | the miner's own Bitcoin Efficient address. A dot and a name may follow it, to tell machines apart: `btce1q...xyz.rig1` |
| Password | anything, such as `x`. `d=<number>` in it fixes the share difficulty, for example `d=500000`. |

It is a solo server. A block pays the address in the user name of the miner
that found it, and the launch share; the server keeps nothing and holds no
funds. Any ordinary or post-quantum address of the network is accepted, and
the node checks it. All workers on one connection must use the same address.

Shares do not earn anything. They show the server that a miner is working
and how fast. The share difficulty starts at 1,000,000 and then follows each
miner's hash rate, so that a share arrives about every ten seconds. The
server never gives a worker a difficulty below 31,717. It is never higher than
the difficulty of a block. A large amount of hash rate on
one connection sends shares far too fast for the first seconds, until the
difficulty has caught up. To avoid that, give the difficulty in the password:
about 230,000 for every 100 TH/s, so `d=2300000` for 1 PH/s.

What the server does, and its options:

- It asks the node for its tip twice a second (`--poll`) and sends new work
  as soon as the tip changes. It also sends new work every 15 seconds
  (`--refresh`), because the target depends on the block's time while the
  chain waits for a block.
- Miners may move the block time forward by up to 7,000 seconds and may
  change the version bits that BIP 320 leaves to them. The bits that name the
  lane are not among them.
- If the node cannot be reached when a block is found, the server tries three
  times and then writes the block to `btce-stratum-block-<hash>.hex` in
  `--block-dir`. Give the contents of that file to a node with `submitblock`.
- `--max-connections` (1,000) limits the number of miners, and
  `--idle-timeout` (600 seconds) disconnects a miner that sends nothing.
- `--start-difficulty`, `--min-difficulty`, `--max-difficulty` and
  `--share-interval` control the share difficulty.
- `--listen` and `--port` set the address and port, `--tag` the text the
  server puts into the coinbase of its blocks, and `--verbose` logs every
  refused share. The server logs a summary once a minute.

To keep it running, use a service. For example, as
`/etc/systemd/system/btce-stratum.service`, with the node's user and paths:

```text
[Unit]
Description=Bitcoin Efficient stratum server
After=network-online.target bitcoin-efficientd.service

[Service]
User=bitcoin-efficient
ExecStart=/usr/bin/python3 /usr/local/bin/btce-stratum.py --rpccookiefile /var/lib/bitcoin-efficientd/.cookie --block-dir /var/lib/btce-stratum
StateDirectory=btce-stratum
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
```

The server stops if it cannot reach the node when it starts, and the service
then starts it again. Once it is running it outlasts a node that is
restarted.

Renting hash rate: the table shows when the first block is found, as likely
sooner as later, if a constant hash rate mines from the fork block's time on
and Bitcoin's difficulty at the fork block is 1.45 × 10^14.

| Hash rate | First block after about |
| --- | --- |
| 200 TH/s (one machine) | 14 days |
| 1 PH/s | 12 days |
| 10 PH/s | 8 days |
| 100 PH/s | 5 days |
| 1 EH/s | 2 days |

Ten times the hash rate brings the first block forward by little more than
three days, and hash rate applied in the first days achieves almost nothing.
It is cheaper to start late. Once blocks arrive, the difficulty follows the
hash rate, and a miner with more than half of it could rewrite recent
blocks (specification, section 12).

The server has been tested with a client written for the purpose, with cpuminer,
and on the live main network with SHA-256 hardware rented through
MiningRigRentals. It has not yet found a block.

### With a GPU

`contrib/btce/btce-miner.py` mines either lane on an OpenCL device. It needs
Python 3 with the `pyopencl` and `numpy` packages, and the GPU vendor's OpenCL
driver. It does not have to run on the same machine as the node.

```text
pip install pyopencl numpy
contrib/btce/btce-miner.py --list-devices
contrib/btce/btce-miner.py --selftest
contrib/btce/btce-miner.py --rpccookiefile ~/.bitcoin-efficient/.cookie --address <your address> --lane hashcash
contrib/btce/btce-miner.py --rpccookiefile ~/.bitcoin-efficient/.cookie --address <your address> --lane post --post-size 24
```

Run `--selftest` once for each device. It compares the device's results with
the CPU's in both lanes. The miner gets its work from the node with
`getblocktemplate` and requests it again every 15 seconds, so that the block
time and the target stay current. It builds the coinbase the template requires
and submits the blocks it finds. One instance mines one lane on one device.

For the PoST lane, the miner builds the datastore on the CPU, in Python, once
per epoch. With `--post-size 24` this takes about half a minute and uses
512 MiB on the device and up to three times that in the miner's memory. Each
increase of the size by 2 takes four times as long. A larger datastore makes
each attempt count for more (specification, 6.7).

Rates measured on an AMD Radeon 880M, a laptop's integrated GPU:

| Lane | Rate |
| --- | --- |
| Hashcash | 282 million attempts per second |
| PoST, 2^20 entries | 13.2 million attempts per second |
| PoST, 2^22 entries | 9.7 million per second, each worth 4 of the above |
| PoST, 2^24 entries | 8.3 million per second, each worth 16 |

At that GPU's hashcash rate, the simulation behind the table in the
specification puts the first block at about 34 days.

`getblocktemplate` refuses to hand out work while the node has no peers or
while its tip is more than a day old. Every node is in that state while the
network waits for its first block. Start the node the miner uses with
`-solomining` to lift both restrictions, and use that option only on nodes
that mine.

### With the node's built-in miner

The built-in miner is single-threaded and runs on the CPU:

```text
src/bitcoin-efficient-cli generatetoaddress 1 <your address> 20000000
src/bitcoin-efficient-cli generatetoaddress 1 <your address> 2000000 post
```

The first command tries the hashcash lane and the second the PoST lane. For
the PoST lane, start the node with `-postsize=<20..26>`; the datastore and its
tree take between 64 MiB and 4 GiB of memory. Each call fixes the block's
time, and with it the target, at the moment it starts. While the chain is
waiting for a block, repeat the call with a limited number of tries, as above,
so that later calls get the easier target.

### Other mining software

Other mining software can use `getblocktemplate` in the same way as the GPU
miner. Its coinbase must contain the output the template requires
(specification, 9.1), and it must not move the block time past
`pocp.bitsmaxtime` without fetching a new template. From block 979224 the
target holds for a time window of `pocp.timewindow` seconds (600), so
hardware that advances the block time while it searches can be given work
with the window's first time and keep it for the rest of the window; the
stratum server does this. For a PoST block, it sets
the lane in the block version, uses `pocp.postbits` as `nBits`, and adds the
commitment output and the proof (specification, section 6).

### While the chain waits

One day after the fork block's timestamp, a node whose tip is still the fork
block considers itself out of sync, as Bitcoin Core does with an old tip, and
stops relaying transactions. Start nodes with `-maxtipage=31536000` until the
first block has arrived.

## Amounts

One BTCE is 100,000 satoshis, so amounts have five decimal places and the
supply limit is 21 billion BTCE (specification, 9.5). The node, its RPC
interface, the wallet and the GUI all use BTCE. So do the options that take an
amount, such as `-fallbackfee`, `-paytxfee`, `-mintxfee`, `-maxtxfee` and
`-minrelaytxfee`, and fee rates per 1,000 virtual bytes: the default minimum
relay fee of 1,000 satoshis is 0.01 BTCE/kvB. Fee rates in sat/vB and the
values in `getblocktemplate` stay in satoshis, as in Bitcoin. The amount in a
`bitcoin-efficient:` payment link is in BTCE.

A script or service written for Bitcoin Core's RPC interface expects amounts
in bitcoins of 100,000,000 satoshis. Used unchanged with this node, it would
be off by a factor of 1,000, so adapt it before it handles real coins.

## Post-quantum addresses

A post-quantum address starts with `btce1z`. Coins sent to it can only be
spent with a hash-based signature (SLH-DSA-SHA2-256s; specification, 9.6),
which no known quantum algorithm breaks. Every wallet starts out with
ordinary addresses, and its owner decides when to switch.

- **Switching.** In the GUI, choose **Settings > Post-quantum addresses**. On
  the command line, run
  `bitcoin-efficient-cli setwalletflag post_quantum true`. An encrypted wallet
  must be unlocked first. To switch back, choose the menu entry again or run
  the command with `false`.
- **New addresses.** After the switch, new receiving addresses and change
  outputs are post-quantum. You can still ask for either kind explicitly:
  `getnewaddress "" quantum` returns a post-quantum address in any wallet, and
  `getnewaddress "" bech32` returns an ordinary one.
- **Existing coins.** Coins the wallet already holds stay at their addresses,
  under their old keys. **Settings > Move coins to a post-quantum address**
  fills in the Send page with a payment of the whole balance to a new address
  of the same wallet; check it and press Send. On the command line, send the
  balance to a new address and have the fee subtracted from the amount.
- **Cost.** An input that spends from a post-quantum address is about 7,500
  virtual bytes, roughly 110 times the size of an ordinary one. At 1 satoshi
  per virtual byte, that is 0.075 BTCE for each coin spent. A transaction can
  spend at most 13 such coins, and a block has room for about 130. Outputs of
  less than about 0.23 BTCE to a post-quantum address are rejected as dust.
- **Backups.** The post-quantum key of an address is derived from one of the
  wallet's private keys, so a wallet backup covers it, even a backup made
  before the switch. To use such a backup, restore it, switch the wallet to
  post-quantum addresses, and run `rescanblockchain`. The wallet keeps the
  keys for the next 20 addresses ready (`-quantumkeypool`). A locked wallet
  can hand out that many addresses, and a restored backup recognises payments
  to that many addresses ahead.
- **Moving a key.** `dumpprivkey` on a post-quantum address returns the
  private key its key is derived from. Running `importprivkey` with that key
  in a wallet that has been switched to post-quantum addresses brings the
  address with it.
- **Wallet file.** Keep the wallet file private even if it is encrypted. The
  encryption protects private keys, but the file also contains public keys,
  from which a quantum computer could compute the private ones.
- **Long transactions on Windows.** A signed transaction with a post-quantum
  input is longer than a Windows command line allows. The wallet's own
  commands, such as `sendtoaddress`, are not affected. To submit a raw
  transaction, save it to a file and run
  `bitcoin-efficient-cli -stdin sendrawtransaction < tx.hex` from the Command
  Prompt.
- **Limits.** Descriptor wallets and multi-signature scripts have no
  post-quantum addresses. Miners can be paid to one
  (`btce-miner.py --address btce1z...`).

## Coins held on Bitcoin

Every Bitcoin output that was unspent at the fork block also exists on
Bitcoin Efficient, under the same key and with the same number of satoshis:
1 BTC there is 1,000 BTCE here. Transactions signed for one chain are invalid
on the other (specification, 9.2). Importing a Bitcoin private key into this
software in order to move such coins exposes that key to this software, so
move the coins on Bitcoin to a new key first.