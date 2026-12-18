<p align="left">
    <img src=".Media/Banner.png" width="700" alt="Bitcoin Efficient banner">
</p>

Welcome to Bitcoin Efficient!
=====================================

**Bitcoin Efficient (BTCE)** is a hard fork of Bitcoin's history, based on
[this proposal](https://github.com/Mentors4EDU/bip-amkn-posthyb/blob/main/bip-draft.mediawiki).
It keeps Bitcoin's history and unspent balances up to a fork block and applies
Proof of Computation rules to every block after it. The main network was
launched on 8 December 2026 with Bitcoin block 979,220 as its fork block
(`00000000000000000000513b3ff7e464acb89257caa2afad72bd929b95803831`).

What is Bitcoin Efficient?
----------------------------
[Bitcoin Efficient](https://lonero.org/pocp.html) replaces hashcash-only mining
with Proof of Computation (PoCP), a hybrid in which each block is mined in one
of two lanes selected by an `algoType` in the block version: SHA-256 hashcash,
which existing mining hardware can keep using, or a storage-based proof (PoST)
over a datastore the miner builds for each epoch.

The [whitepaper](whitepaper/whitepaper.pdf), *Bitcoin Efficient: A
Post-Quantum, Verifiable Compute Hardfork of Bitcoin*, describes the design,
its parameters and its known limitations.

The rules are specified in [doc/pocp-specification.md](doc/pocp-specification.md)
and implemented in this repository. They turn the proposal's outline into a
concrete design. The network launched on 8 December 2026 at Bitcoin block
979220. That design has not been independently reviewed, and section 12 of the
specification lists its known weaknesses. Its energy use has not been measured
against hashcash.

Version 1.0 also adds the post-quantum address type the proposal calls for.
Coins sent to such an address can only be spent with an SLH-DSA-SHA2-256s
signature, the stateless hash-based scheme standardised in
[FIPS 205](https://csrc.nist.gov/pubs/fips/205/final), used unchanged at its
highest security level. Before a transaction is signed, its hash is passed
through layered hashing built on the sequences from the author's
[New Field proposal](https://github.com/Mentors4EDU/New-Field/blob/master/README.md)
(Quantum Cryptography and its subset Quantum Recursiveness):

- `4^(n^2) + n!`, the integer sequence listed as
  [OEIS A309675](https://oeis.org/A309675);
- `4 n! / (2!)^n`, the sequence it replaced, which the proposal submitted as
  draft [A309669](https://oeis.org/A309669) (the OEIS has since assigned that
  number to a different sequence);
- `(4 n! / (2!)^n * 2)^n`, the expansion of the second sequence.

Section 9.6 of the specification gives the details. The layered hashing
determines what is signed. The security of a signature comes from SLH-DSA, and
the scheme is not claimed to rest on an NP-complete problem.

Bitcoin Efficient 1.0
---------------------
Version 1.0 is built on Bitcoin Core at upstream commit `fa2a5b8f3aeb`
(March 2021). It adds its own name and network identity, the fork point and
the PoCP consensus rules.

- The ticker is **BTCE**. One BTCE is **100,000 satoshis** (a thousandth of a
  bitcoin), so amounts have five decimal places. On-chain amounts and the
  subsidy schedule are unchanged from Bitcoin, which makes the supply limit of
  2,100,000,000,000,000 satoshis equal to **21 billion BTCE**. A balance held
  on Bitcoin at the fork block keeps the same number of satoshis here, so it
  shows as 1,000 times the bitcoin figure (1 BTC = 1,000 BTCE) and remains the
  same share of the total supply.
- On the main network, messages between nodes start with the bytes
  `b1 84 df fc`. Nodes accept peer connections on port 8633 and RPC
  connections on port 8632. Addresses start with `E`, `e` or `btce1`. Private
  keys use the same encoding as Bitcoin's.
- Post-quantum addresses start with `btce1z`. A wallet uses ordinary addresses
  until its owner switches it over, either in the Settings menu or with
  `setwalletflag post_quantum`. After that, new receiving and change addresses
  are post-quantum, and **Move coins to a post-quantum address** prepares a
  payment that sends the wallet's existing balance to one. Coins stay under
  their old keys, including coins carried over from Bitcoin, until their owner
  moves them. Spending from a post-quantum address takes about 7,500 virtual
  bytes per input, so it costs more in fees.
- A new node downloads Bitcoin's blocks up to the fork block directly from
  Bitcoin network nodes, with no setup. It requests nothing else from them and
  disconnects once it reaches the fork block.
- Above the fork block, signatures commit to a BTCE-specific hash. A
  transaction signed for Bitcoin is therefore invalid on Bitcoin Efficient,
  and vice versa.
- Both lanes start at Bitcoin's difficulty at the fork block and get easier
  each day that passes without a block. With little mining hardware, the first
  block will take weeks.
- `contrib/btce/btce-miner.py` mines both lanes on a GPU through OpenCL, using
  the node's `getblocktemplate`. `contrib/btce/btce-stratum.py` is a stratum
  server for SHA-256 mining hardware, on which every miner is paid at its own
  address. See [How to mine](#how-to-mine).
- The GUI has its own look in the logo's colours, with the wordmark above the
  navigation on the left side of the window. The Overview page shows the state
  of the fork and of the two lanes.
- The programs are `bitcoin-efficientd`, `bitcoin-efficient-cli`,
  `bitcoin-efficient-tx`, `bitcoin-efficient-util`, `bitcoin-efficient-wallet`
  and `bitcoin-efficient-qt`. Nodes identify themselves to peers as
  `BitcoinEfficient`.
- The GUI uses the repository's E-logo artwork, displays amounts in BTCE units
  and handles `bitcoin-efficient:` payment links.
- Application data is stored by default in `%APPDATA%\BitcoinEfficient` on
  Windows, `~/Library/Application Support/BitcoinEfficient` on macOS and
  `~/.bitcoin-efficient` on Linux. The configuration file is
  `bitcoin-efficient.conf`; `bitcoin.conf` is ignored.
- The fork block and the other launch parameters are recorded in
  `src/btcelaunch.h`, and every node on the network must be built with the
  same values. They are final: the fork block is Bitcoin block 979,220, and
  `-prelaunch` starts the node without any network activity.
  [doc/btce-node.md](doc/btce-node.md) explains how to run a node and mine.
- There is no BTCE test network or signet, so `-testnet` and `-signet` are
  refused. Development uses regtest.
- Regtest has no fork by default. `-btceforkheight=<n>` applies the PoCP rules
  above height `n`, and `generatetoaddress <n> <address> <maxtries> post` mines
  PoST blocks. Regtest coins have no value.
- `libbitcoinconsensus` keeps its upstream name and API.

Keep Bitcoin Efficient separate from Bitcoin: do not point it at a Bitcoin
data directory or copy a Bitcoin wallet into it.
[doc/btce-node.md](doc/btce-node.md) explains how to reach coins that were held
on Bitcoin at the fork block.

Building and testing
--------------------
Releases come with programs for Linux, Windows and macOS, which a workflow
builds when a release is published
([doc/release-process.md](doc/release-process.md)). They are attached to the
releases on the repository's Releases page, with their checksums.

To build from source, use the autotools build. It is tested on Ubuntu 22.04,
including under WSL. Dependencies are listed in
[doc/build-unix.md](doc/build-unix.md). For a build with wallet and GUI:

```text
sudo apt-get install build-essential libtool autotools-dev automake pkg-config bsdmainutils python3 \
    libevent-dev libboost-dev libboost-system-dev libboost-filesystem-dev libboost-test-dev \
    libboost-thread-dev libsqlite3-dev libdb-dev libdb++-dev qtbase5-dev qttools5-dev qttools5-dev-tools

./autogen.sh
./configure --with-incompatible-bdb --with-gui=qt5
make -j"$(nproc)"
make check
test/functional/test_runner.py
```

Build from a path that contains no spaces. `make check` runs the C++ unit
tests, the GUI tests and the transaction-utility tests. The functional suite
drives regtest nodes. Its Bitcoin Efficient tests are:

| Test | Covers |
| --- | --- |
| `feature_btce_live_networks.py` | Which startups are refused |
| `feature_btce_pocp.py`, `feature_btce_pocp_difficulty.py` | The PoCP rules, checked against an independent Python implementation of the specification |
| `feature_btce_replay_protection.py` | The signature hash |
| `feature_btce_bitcoin_history.py` | Downloading Bitcoin's blocks, from a simulated Bitcoin node |
| `feature_btce_unit.py` | Amounts in BTCE |
| `feature_btce_quantum.py` | Post-quantum addresses, checked against a second Python implementation |
| `feature_btce_miner.py` | The GPU miner; its OpenCL part needs `pyopencl` and a working OpenCL device and is skipped without them |
| `feature_btce_stratum.py` | The stratum server, with miners played by the test |

`feature_signet.py` and `p2p_dos_header_tree.py` need a live network and are
not run.

Windows programs and an installer are cross-compiled on Linux, as described in
[doc/build-windows.md](doc/build-windows.md). When built that way, the unit
tests pass on Windows, a node mines both lanes, and the GUI and the GPU miner
work. The release workflow runs the installer and starts the installed
programs. The programs are not code-signed.

The release workflow builds the macOS programs on an Apple silicon machine,
runs the unit tests there, and starts the node and the GUI. The macOS GUI
has not been used on a Mac by hand yet. The Visual Studio solution in `build_msvc`
is not maintained.

For local development, use regtest. To try both lanes:

```text
src/bitcoin-efficientd -regtest -btceforkheight=100 -listen=0 -dnsseed=0 -discover=0 -daemon
src/bitcoin-efficient-cli -regtest createwallet dev
ADDR=$(src/bitcoin-efficient-cli -regtest getnewaddress)
src/bitcoin-efficient-cli -regtest generatetoaddress 101 "$ADDR"
src/bitcoin-efficient-cli -regtest generatetoaddress 1 "$ADDR" 1000000 post
src/bitcoin-efficient-cli -regtest getblockheader "$(src/bitcoin-efficient-cli -regtest getbestblockhash)"
src/bitcoin-efficient-cli -regtest stop
```

[doc/btce-node.md](doc/btce-node.md) explains how to run a public node and
mine. Never expose the RPC port to the internet.

How to mine
-----------
A block is mined in one of the two lanes, and anyone can mine in either. A
block pays 95 percent of its reward to the miner's own address and 5 percent
to the launch script, as the consensus rules require
([specification](doc/pocp-specification.md), 9.1). The mining tools add that
second payment themselves. A block's reward can be spent after 100 further
blocks.

| You have | Lane | Use |
| --- | --- | --- |
| SHA-256 mining hardware (ASICs), your own or rented | hashcash | the stratum server, `contrib/btce/btce-stratum.py` |
| A GPU | hashcash or PoST | the miner, `contrib/btce/btce-miner.py` |
| Only a CPU | either | the node's `generatetoaddress`, for trying things out |

All three need a Bitcoin Efficient address to be paid at. Get one from a
wallet: the Receive page of `bitcoin-efficient-qt`, or
`bitcoin-efficient-cli getnewaddress`.

### With SHA-256 hardware

Mining hardware speaks the stratum protocol, and the stratum server
translates between it and a node. To use a stratum server that somebody else
runs, you install nothing. Point the miner, or the rental service, at it. The
project's first node runs one, open to everyone:

| Setting | Value |
| --- | --- |
| Algorithm | SHA-256 (with or without AsicBoost) |
| Pool address | `stratum+tcp://seed.bitcoinefficient.com:3333`, or any other server's host name and port |
| User name, or worker | your own Bitcoin Efficient address, optionally followed by a dot and a name for the machine: `btce1q...xyz.rig1` |
| Password | anything, for example `x` |

The address in the user name is where your blocks pay. The server is a solo
server: it does not pool rewards, holds no funds, and whoever runs it gets
nothing from your blocks. Shares only measure your hash rate.

To run a stratum server yourself, you need a node and Python 3.7 or later:

```text
src/bitcoin-efficientd -daemon -solomining
contrib/btce/btce-stratum.py --rpccookiefile ~/.bitcoin-efficient/.cookie
```

It listens on TCP port 3333 for any number of miners, each with its own
address. `-solomining` is needed on the node while the network waits for its
first block, and only on nodes that mine.

### With a GPU

```text
pip install pyopencl numpy
contrib/btce/btce-miner.py --selftest
contrib/btce/btce-miner.py --rpccookiefile ~/.bitcoin-efficient/.cookie --address <your address> --lane hashcash
contrib/btce/btce-miner.py --rpccookiefile ~/.bitcoin-efficient/.cookie --address <your address> --lane post --post-size 24
```

The miner takes its work from your own node. One instance mines one lane on
one device.

### What to expect

Both lanes start at Bitcoin's difficulty and get twice as easy for every day
that passes without a block. The main network was launched with the target of
Bitcoin block 979220 and is easing on that schedule until its first block.
Hash rate applied in the first days achieves very little: the same hash rate
applied a week later counts over a hundred times as much. After the first block
the difficulty rises until blocks arrive every twenty minutes in each lane.
PoCP v1.1 activates at block 979225, five blocks after the 979220 fork. It
keeps both the SHA-256 hashcash lane and PoST/Proof-of-Computation lane active,
adds lane-local schedule hardening, bounds target changes, removes the
consecutive-PoST halt after activation, and leaves the existing creator script
and 5 percent launch share unchanged.

[doc/btce-node.md](doc/btce-node.md) has the details: how long the first block
takes at different hash rates, the options of both tools, and what a stratum
server needs from the machine it runs on.

Contributing
------------
Review, testing, bug reports and patches are all welcome. Review and testing
help the most: the consensus rules are new, and a mistake in them could cost
people money.

- Report problems and propose changes through issues and pull requests in this
  repository. Open pull requests against `master`.
- Read [doc/pocp-specification.md](doc/pocp-specification.md) before working on
  the consensus code. A change to the PoCP rules must update the
  specification, the node and the independent Python implementation in
  `test/functional/test_framework/pocp.py` together, and include tests for the
  new behaviour.
- Add [unit tests](src/test/README.md) or [functional tests](test/README.md)
  for new code, and run `make check` and `test/functional/test_runner.py`
  before opening a pull request. Pull requests are not built automatically, so
  say in the pull request what you ran and on which system.
- Changes should be tested by someone other than their author, especially
  large or high-risk ones. If testing is not straightforward, include a test
  plan in the pull request description.
- [CONTRIBUTING.md](CONTRIBUTING.md) and
  [doc/developer-notes.md](doc/developer-notes.md) contain the commit, review
  and coding conventions. They are inherited from Bitcoin Core and also apply
  here.

Translations
------------
The interface translations in `src/qt/locale` come from Bitcoin Core. Text that
Bitcoin Efficient added or reworded appears in English in every language until
someone translates it.

To contribute a translation, open a pull request that changes one language
file, `src/qt/locale/bitcoin_<lang>.ts`. Qt Linguist can edit these files.
Bitcoin Efficient has no Transifex project, and Bitcoin Core's project there
covers Bitcoin Core's text, not this project's.

- `src/qt/locale/bitcoin_en.ts` is the source for every other language. It is
  generated from the source code by running `make translate` in `src` (which
  needs `gettext` and Qt's `lupdate`) and should not be edited by hand.
  Regenerate it before translating text that Bitcoin Efficient added; until
  then the file does not contain that text.
- Leave the names Bitcoin Efficient and BTCE, program names and option names
  untranslated.
- [doc/translation_strings_policy.md](doc/translation_strings_policy.md)
  explains how to write text in the code so that it can be translated, and
  [doc/translation_process.md](doc/translation_process.md) describes the
  process.

Citation
--------
To cite this work:

```text
Nassief, Andrew Magdy Kamal. "Bitcoin Efficient: A Post-Quantum, Verifiable
Compute Hardfork of Bitcoin." XSci Preprint, published 14 December 2026.
https://doi.org/10.66977/xsci.2612.001f
```

The preprint is [available on XSci](https://xsci.com/preprint/doi/10.66977/xsci.2612.001f).

License
-------
Copyright © 2021 - Current The Bitcoin Efficient Developers \
Copyright © 2009 - 2021 The Bitcoin Core developers **(Since this is a hardfork)** \
Copyright © 2009 - 2021 Bitcoin Developers **(Since this is a hardfork)** \
Copyright © 2021 - Present Riemann Computing Inc. (Formerly known as the Stark Drones Corporation) \
The original license for Bitcoin Core was [MIT](https://github.com/bitcoin/bitcoin/blob/master/COPYING). \
Bitcoin Efficient is licensed under [MIT](https://opensource.org/licenses/MIT) | [zlib](https://www.zlib.net/zlib_license.html) | [OPNL-2](https://github.com/StarkDrones/OPNL/blob/main/Version%202/LICENSE.md) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
