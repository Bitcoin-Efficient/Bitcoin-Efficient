<p align="left">
    <img src=".Media/Banner.png" width="700" alt="Bitcoin Efficient banner">
</p>

Welcome to Bitcoin Efficient!
=====================================

**Bitcoin Efficient (BTCE)** is a hard fork of Bitcoin's history, based on
[this proposal](https://github.com/Mentors4EDU/bip-amkn-posthyb/blob/main/bip-draft.mediawiki).
It keeps Bitcoin's history and unspent balances up to a fork block, chosen at
the network's launch, and applies Proof of Computation rules to every block
after it.

What is Bitcoin Efficient?
----------------------------
[Bitcoin Efficient](https://lonero.org/pocp.html) replaces hashcash-only mining
with Proof of Computation (PoCP), a hybrid in which each block is mined in one
of two lanes selected by an `algoType` in the block version: SHA-256 hashcash,
which existing mining hardware can keep using, or a storage-based proof (PoST)
over a datastore the miner builds for each epoch.

The rules are specified in [doc/pocp-specification.md](doc/pocp-specification.md)
and implemented in this repository. They are this project's concrete design of
the proposal's outline. The design has not had an independent review, and
section 12 of the specification lists its known weaknesses. Its energy use has
not been measured against hashcash.

Version 1.0 also has the proposal's post-quantum address type. Its signature
scheme is SLH-DSA-SHA2-256s, the stateless hash-based scheme of
[FIPS 205](https://csrc.nist.gov/pubs/fips/205/final) at its highest security
category, used as standardised. The message that is signed goes through
layered hashing built on the sequences of the author's
[New Field proposal](https://github.com/Mentors4EDU/New-Field/blob/master/README.md)
(Quantum Cryptography and its subset Quantum Recursiveness): the integer
sequence `4^(n^2) + n!`, which is [OEIS A309675](https://oeis.org/A309675),
the sequence `4 n! / (2!)^n` it replaces, which the proposal had submitted as
draft [A309669](https://oeis.org/A309669) (the OEIS has since given that
number to another sequence), and its expansion `(4 n! / (2!)^n * 2)^n`.
Section 9.6 of the specification defines all of it. That hashing fixes what
is signed; the strength of a signature is that of SLH-DSA, and no claim is
made that the scheme rests on an NP-complete problem.

Bitcoin Efficient 1.0
---------------------
Version 1.0 is built on Bitcoin Core at upstream commit `fa2a5b8f3aeb`
(March 2021), with its own name and network identity, the fork point and the
PoCP consensus rules.

- The ticker is **BTCE**. One BTCE is **100,000 satoshis**, a thousandth of a
  bitcoin, and amounts have five decimal places. The amounts on the chain and
  the subsidy schedule are Bitcoin's, so the supply limit of
  2,100,000,000,000,000 satoshis is **21 billion BTCE**. A balance held on
  Bitcoin at the fork block is the same number of satoshis here and reads as a
  thousand times the number of bitcoins: 1 BTC is 1,000 BTCE. It is the same
  share of the supply as before.
- The main network uses message start `b1 84 df fc`, peer-to-peer port 8633 and
  RPC port 8632. Addresses start with `E`, `e` or `btce1`. Private keys keep
  Bitcoin's encoding.
- Post-quantum addresses start with `btce1z`. The owner of a wallet switches
  it to them in the Settings menu, or with `setwalletflag post_quantum`; from
  then on its new receiving and change addresses are post-quantum, and "Move
  coins to a post-quantum address" prepares a payment of what the wallet
  holds to one. Coins stay under their old keys, those carried over from
  Bitcoin included, until their owner sends them to such an address. An input
  that spends from one takes about 7,500 virtual bytes, so it costs more in
  fees.
- A new node downloads Bitcoin's blocks up to the fork block from the nodes of
  the Bitcoin network by itself. It asks them for nothing else and leaves them
  when it has reached the fork block.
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
- The fork block and the other launch parameters are recorded in
  `src/btcelaunch.h`, and every node of the network is built with the same
  values. A build in which they are not final starts the main network only
  offline, with `-prelaunch`.
  [doc/btce-node.md](doc/btce-node.md) describes running a node and mining.
- There is no BTCE test network or signet; `-testnet` and `-signet` are
  refused. Development uses regtest.
- Regtest has no fork by default. `-btceforkheight=<n>` applies the PoCP rules
  above height `n`, and `generatetoaddress <n> <address> <maxtries> post` mines
  PoST blocks. Regtest coins have no value.
- `libbitcoinconsensus` keeps its upstream name and API.

Keep Bitcoin Efficient apart from Bitcoin: do not point it at a Bitcoin data
directory or copy a Bitcoin wallet into it.
[doc/btce-node.md](doc/btce-node.md) explains how to reach coins that were held
on Bitcoin at the fork block.

Building and testing
--------------------
Bitcoin Efficient is built from source. The autotools build is the supported
one and is tested on Ubuntu 22.04 (including under WSL). Dependencies are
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
hash, `feature_btce_bitcoin_history.py` the download of Bitcoin's blocks from a
simulated Bitcoin node, and `feature_btce_miner.py` runs the GPU miner; its
OpenCL part needs `pyopencl` and a working OpenCL device and is skipped
without them.

Windows programs and an installer are cross-compiled on Linux as
[doc/build-windows.md](doc/build-windows.md) describes. Built that way, the
unit tests pass on Windows, a node mines both lanes, and the GUI and the GPU
miner work. The installer has not been tested, and the programs are not
code-signed. A macOS build needs Apple's SDK
([contrib/macdeploy/README.md](contrib/macdeploy/README.md)) and is untested.
The Visual Studio solution in `build_msvc` is not maintained.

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

[doc/btce-node.md](doc/btce-node.md) describes running a public node and
mining. Never expose the RPC port to the internet.

Contributing
------------
Review, testing, bug reports and patches are all welcome. Review and testing
help most: the consensus rules are new, and a mistake in them could cost people
money.

- Report problems and propose changes as issues and pull requests in this
  repository. Pull requests are made against `master`.
- Read [doc/pocp-specification.md](doc/pocp-specification.md) before working on
  the consensus code. A change to the PoCP rules changes the specification, the
  node and the independent Python implementation in
  `test/functional/test_framework/pocp.py` together, and comes with tests for
  the new behaviour.
- Add [unit tests](src/test/README.md) or [functional tests](test/README.md)
  for new code, and run `make check` and `test/functional/test_runner.py`
  before opening a pull request. Pull requests are not built automatically, so
  say in the pull request what you ran and on which system.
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
Bitcoin Efficient added or reworded appears in English in every language until
somebody translates it.

Translations are contributed as pull requests that change the file of one
language, `src/qt/locale/bitcoin_<lang>.ts`, which Qt Linguist edits. Bitcoin
Efficient has no project on Transifex, and Bitcoin Core's project there
translates Bitcoin Core's text, not this one's.

- `src/qt/locale/bitcoin_en.ts` is the source of every other language. It is
  generated from the source code, with `make translate` in `src` (which needs
  `gettext` and Qt's `lupdate`), and is not edited by hand. Regenerate it
  before translating text that Bitcoin Efficient added, which it does not
  hold until then.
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
