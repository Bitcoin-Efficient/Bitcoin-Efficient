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

Contributing
------------
Review, testing, bug reports and patches are all welcome. Review and testing
help most at this stage: the consensus rules have not been reviewed
independently, and a mistake in them could cost people money.

- Report problems and propose changes as issues and pull requests in this
  repository. Pull requests are made against `master`.
- Read [doc/pocp-specification.md](doc/pocp-specification.md) before working on
  the consensus code. A change to the PoCP rules changes the specification, the
  node and the independent Python implementation in
  `test/functional/test_framework/pocp.py` together, and comes with tests for
  the new behaviour.
- Add [unit tests](src/test/README.md) or [functional tests](test/README.md)
  for new code, and run `make check` and `test/functional/test_runner.py`
  before opening a pull request. No automated builds run on pull requests yet,
  so say in the pull request what you ran and on which system.
- A change should be tested by somebody other than its author, a large or
  high-risk one in particular. A test plan in the pull request description
  helps when testing is not straightforward.
- [CONTRIBUTING.md](CONTRIBUTING.md) and
  [doc/developer-notes.md](doc/developer-notes.md) hold the commit, review and
  coding conventions inherited from Bitcoin Core, which apply here. Where they
  mention IRC channels, mailing lists or continuous integration, they describe
  Bitcoin Core's infrastructure.

Translations
------------
The interface translations in `src/qt/locale` come from Bitcoin Core. Text that
Bitcoin Efficient added or reworded is not translated yet and appears in
English in every language.

Translations are contributed as pull requests that change the file of one
language, `src/qt/locale/bitcoin_<lang>.ts`, which Qt Linguist edits. Bitcoin
Efficient has no project on Transifex, and Bitcoin Core's project there
translates Bitcoin Core's text, not this one's.

- `src/qt/locale/bitcoin_en.ts` is the source of every other language. It is
  generated from the source code, with `make translate` in `src` (which needs
  `gettext` and Qt's `lupdate`), and is not edited by hand. It does not hold
  Bitcoin Efficient's own text yet.
- Leave the names Bitcoin Efficient and BTCE, program names and options
  untranslated.
- [doc/translation_strings_policy.md](doc/translation_strings_policy.md) says
  how to write text in the code so that it can be translated.
  `doc/translation_process.md` still describes Bitcoin Core's Transifex
  workflow and does not apply.

License
-------
Copyright © 2021 - Current The Bitcoin Efficient Developers \
Copyright © 2009 - 2021 The Bitcoin Core developers **(Since this is a hardfork)** \
Copyright © 2009 - 2021 Bitcoin Developers **(Since this is a hardfork)** \
Copyright © 2021 - Present Riemann Computing Inc. (Formerly known as the Stark Drones Corporation) \
The original license for Bitcoin Core was [MIT](https://github.com/bitcoin/bitcoin/blob/master/COPYING). \
Bitcoin Efficient is licensed under [MIT](https://opensource.org/licenses/MIT) | [zlib](https://www.zlib.net/zlib_license.html) | [OPNL-2](https://github.com/StarkDrones/OPNL/blob/main/Version%202/LICENSE.md) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
