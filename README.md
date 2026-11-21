<p align="left">
    <img src=".Media/Banner.png" width="700" alt="Bitcoin Efficient banner">
</p>

Welcome to Bitcoin Efficient!
=====================================

**Bitcoin Efficient (BTCE)** is an experimental Bitcoin-history hard fork under
development, based on [this proposal](https://github.com/Mentors4EDU/bip-amkn-posthyb/blob/main/bip-draft.mediawiki).
It keeps Bitcoin's history and unspent balances up to a fork block, which is
Bitcoin's tip at the moment the network is launched, and applies Proof of
Computation rules to every block after it. The network has not been launched.

What is Bitcoin Efficient?
----------------------------
[Bitcoin Efficient](https://lonero.org/pocp.html) replaces hashcash-only mining
with Proof of Computation (PoCP), a hybrid in which each block is mined in one
of two lanes selected by an `algoType` in the block version: SHA-256 hashcash,
which existing mining hardware can keep using, or a storage-based proof (PoST)
over a datastore the miner builds for each epoch.

The rules are specified in [doc/pocp-specification.md](doc/pocp-specification.md)
and implemented in this repository. They are a first concrete design derived
from the proposal, have not been reviewed independently, and have known
weaknesses that the specification lists. No measurement shows that they use
less energy than hashcash. The proposal's post-quantum signature scheme and new
address type are not specified or implemented; transactions are signed as in
Bitcoin.

Current development status
--------------------------
This tree is Bitcoin Core at upstream commit `fa2a5b8f3aeb` (March 2021) with
BTCE naming, its own network identity, the fork point and the PoCP consensus
rules added.

- The ticker is **BTCE**; one BTCE remains **100,000,000 satoshis**, matching
  Bitcoin's historical transaction amounts and subsidy denomination. The supply
  limit stays at 21 million.
- The main network uses message start `b1 84 df fc`, peer-to-peer port 8633 and
  RPC port 8632. Addresses start with `E`, `e` or `btce1`. Private keys keep
  Bitcoin's encoding.
- Above the fork block, signatures commit to a BTCE-specific hash, so a
  transaction signed for Bitcoin is invalid on Bitcoin Efficient and the
  reverse.

- Both lanes start at Bitcoin's difficulty at the fork block and become easier
  for every day without a block. With little mining hardware the first block
  takes weeks.
- `contrib/btce/btce-miner.py` mines both lanes on a GPU through OpenCL, using
  the node's `getblocktemplate`.
- The GUI has its own look in the colours of the logo, with the wordmark above
  the navigation at the left of the window. Its Overview page shows the state
  of the fork and of the two lanes.
- Programs are `bitcoin-efficientd`, `bitcoin-efficient-cli`,
  `bitcoin-efficient-tx`, `bitcoin-efficient-util`, `bitcoin-efficient-wallet`
  and `bitcoin-efficient-qt`. The peer client name is `BitcoinEfficient`.
- The GUI uses the repository's E-logo assets, BTCE display units and the
  `bitcoin-efficient:` payment URI scheme.
- Application data defaults to `%APPDATA%\BitcoinEfficient` on Windows,
  `~/Library/Application Support/BitcoinEfficient` on macOS, and
  `~/.bitcoin-efficient` on Linux. The configuration file is
  `bitcoin-efficient.conf`; a `bitcoin.conf` is not read.
- The fork block and the other launch parameters are fixed in
  `src/btcelaunch.h` when the network is launched. Until then the main network
  only starts offline, with `-prelaunch`.
  [doc/btce-node.md](doc/btce-node.md) describes running a node and mining.
- There is no BTCE test network or signet; `-testnet` and `-signet` are
  refused. Development uses regtest.
- Regtest has no fork by default. `-btceforkheight=<n>` applies the PoCP rules
  above height `n`, and `generatetoaddress <n> <address> <maxtries> post` mines
  PoST blocks. Regtest coins have no value.
- `libbitcoinconsensus` keeps its upstream name and API.

Still open before a public network: a full replay of Bitcoin's history up to
the fork block with this code, and its import from a Bitcoin node, neither of
which has been run; independent review of the PoCP design, the difficulty rule
and the replay protection; and seed infrastructure.

Do not point this development build at an existing Bitcoin data directory,
copy a production wallet into it, or use real funds.

Building and testing
--------------------
There is no production-ready BTCE release. The autotools build is the supported
one and is exercised on Ubuntu 22.04 (including under WSL). Dependencies are
listed in [doc/build-unix.md](doc/build-unix.md); for a wallet and GUI build:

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

Build from a path without spaces. `make check` runs the C++ unit tests, the GUI
tests and the transaction-utility tests. The functional suite drives regtest
nodes; `feature_signet.py` and `p2p_dos_header_tree.py` need a live network and
are not run, and `feature_btce_live_networks.py` checks which startups are
refused. `feature_btce_pocp.py` and `feature_btce_pocp_difficulty.py` exercise
the PoCP rules, checking the node against an independent Python implementation
of the specification. `feature_btce_replay_protection.py` covers the signature
hash, and `feature_btce_miner.py` runs the GPU miner; its OpenCL part needs
`pyopencl` and a working OpenCL device and is skipped without them.

The Windows programs and installer are cross-compiled on Linux as
[doc/build-windows.md](doc/build-windows.md) describes. That build has been
run on Windows: its unit tests pass, a node mined both lanes, and the GUI and
the GPU miner work. The installer itself has not been run, and the programs
are not code-signed. A macOS build needs Apple's SDK
([contrib/macdeploy/README.md](contrib/macdeploy/README.md)) and has not been
made. The Visual Studio solution in `build_msvc` has not been brought up to
date with the renamed sources.

Local development uses explicit regression mode. To try both lanes:

```text
src/bitcoin-efficientd -regtest -btceforkheight=100 -listen=0 -dnsseed=0 -discover=0 -daemon
src/bitcoin-efficient-cli -regtest createwallet dev
ADDR=$(src/bitcoin-efficient-cli -regtest getnewaddress)
src/bitcoin-efficient-cli -regtest generatetoaddress 101 "$ADDR"
src/bitcoin-efficient-cli -regtest generatetoaddress 1 "$ADDR" 1000000 post
src/bitcoin-efficient-cli -regtest getblockheader "$(src/bitcoin-efficient-cli -regtest getbestblockhash)"
src/bitcoin-efficient-cli -regtest stop
```

Deployment of a public node, on DigitalOcean or elsewhere, follows
[doc/btce-node.md](doc/btce-node.md) and has not been done. Never expose the
RPC port to the internet.

License
-------
Copyright (c) 2021-Current The Bitcoin Efficient Developers \
Copyright (c) 2009-2021 The Bitcoin Core developers **(Since this is a hardfork)** \
Copyright (c) 2009-2021 Bitcoin Developers **(Since this is a hardfork)** \
The orginal license for Bitcoin Core was [MIT](https://github.com/bitcoin/bitcoin/blob/master/COPYING). \
Bitcoin Efficient is licensed under [MIT](https://opensource.org/licenses/MIT) | [zlib](https://www.zlib.net/zlib_license.html) | [OPNL-2](https://github.com/StarkDrones/OPNL/blob/main/Version%202/LICENSE.md) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). 

---
Bitcoin Core integration/staging tree
=====================================

https://bitcoin-core.org

Bitcoin Core binaries from https://bitcoin-core.org/en/download/ run Bitcoin,
not Bitcoin Efficient, and must not be presented as BTCE releases.

Further information about Bitcoin Core is available in the [doc folder](/doc).

What is Bitcoin?
----------------

Bitcoin is an experimental digital currency that enables instant payments to
anyone, anywhere in the world. Bitcoin uses peer-to-peer technology to operate
with no central authority: managing transactions and issuing money are carried
out collectively by the network. Bitcoin Core is the name of open source
software which enables the use of this currency.

For more information read the original Bitcoin whitepaper.

License
-------

Bitcoin Core is released under the terms of the MIT license. See [COPYING](COPYING) for more
information or see https://opensource.org/licenses/MIT.

Development Process
-------------------

The `master` branch is regularly built (see `doc/build-*.md` for instructions) and tested, but it is not guaranteed to be
completely stable. [Tags](https://github.com/bitcoin-efficient/bitcoin-efficient/tags) are created
regularly from release branches to indicate new official, stable release versions of Bitcoin Core.

The https://github.com/bitcoin-core/gui repository is used exclusively for the
development of the GUI. Its master branch is identical in all monotree
repositories. Release branches and tags do not exist, so please do not fork
that repository unless it is for development reasons.

The contribution workflow is described in [CONTRIBUTING.md](CONTRIBUTING.md)
and useful hints for developers can be found in [doc/developer-notes.md](doc/developer-notes.md).

Testing
-------

Testing and code review is the bottleneck for development; we get more pull
requests than we can review and test on short notice. Please be patient and help out by testing
other people's pull requests, and remember this is a security-critical project where any mistake might cost people
lots of money.

### Automated Testing

Developers are strongly encouraged to write [unit tests](src/test/README.md) for new code, and to
submit new unit tests for old code. Unit tests can be compiled and run
(assuming they weren't disabled in configure) with: `make check`. Further details on running
and extending unit tests can be found in [/src/test/README.md](/src/test/README.md).

There are also [regression and integration tests](/test), written
in Python.
These tests can be run (if the [test dependencies](/test) are installed) with: `test/functional/test_runner.py`

The CI (Continuous Integration) systems make sure that every pull request is built for Windows, Linux, and macOS,
and that unit/sanity tests are run automatically.

### Manual Quality Assurance (QA) Testing

Changes should be tested by somebody other than the developer who wrote the
code. This is especially important for large or high-risk changes. It is useful
to add a test plan to the pull request description if testing the changes is
not straightforward.

Translations
------------

Changes to translations as well as new translations can be submitted to
[Bitcoin Core's Transifex page](https://www.transifex.com/bitcoin/bitcoin).

Translations are periodically pulled from Transifex and merged into the git repository. See the
[translation process](doc/translation_process.md) for details on how this works.

**Important**: We do not accept translation changes as GitHub pull requests because the next
pull from Transifex would automatically overwrite them again.
