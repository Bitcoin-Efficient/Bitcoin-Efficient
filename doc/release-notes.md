Bitcoin Efficient 1.0 release notes
===================================

Version 1.0.12
==============

- Removes inherited upstream reviewer metadata.
- Adds signed GitHub artifact attestations to release builds. For every file
  attached to a release, the publish workflow records SLSA provenance and
  lets users verify a download with
  `gh attestation verify <file> --repo Bitcoin-Efficient/Bitcoin-Efficient`.
- Fixes release publishing for workflow runs that intentionally build only
  Linux/Windows or only macOS. Partial platform selection no longer skips
  checksum and attestation publishing.
- Adds Dependabot and strengthened Renovate configuration for daily GitHub
  Actions dependency checks, immediate vulnerability alerts, a dependency
  dashboard, and security labels.
- Adds a scheduled and pull-request-triggered grep security scan for common
  private-key and credential formats.

Version 1.0.11
=============

**Consensus change from block 979224: all nodes must upgrade before that block
is found.** Blocks at or above height 979224 made by this version are refused
by earlier versions (`bad-diffbits`), and the other way round.

- Quantizes the time-based part of the PoCP target schedule to 600-second
  windows (specification, section 7: `tb = time(B) - time(B) mod W`). From
  block 979224, all block times in the same 600-second window give the same
  `nBits`, where until now `nBits` changed with every 1.3 seconds of block
  time. Mining hardware that advances `nTime` while it searches, as SHA-256
  ASICs do, could only make a valid block with the exact time it was given;
  now one piece of work is valid for the rest of its window. Both the v1.0
  schedule and the lane-local v1.1 schedule use the window. Blocks up to
  979223 are not affected. Regtest activates the window at the first block
  above `-btceforkheight`, or at `-pocpwindowheight=<n>`.
- `getblocktemplate` gives `pocp.timewindow`, the window in seconds (1 below
  the window height). `pocp.bitsmaxtime` is now the last second of the
  window.
- The stratum server (`contrib/btce/btce-stratum.py`) gives out work with
  the first time of the node's current window, sends new work (clean) when
  the window changes, and logs a block candidate whose time left its work's
  window.
- The stratum server follows rental proxies' conventions: a difficulty
  suggestion is answered with `mining.set_difficulty` and fresh work, a
  resumed session is always honoured, `mining.set_extranonce` is sent after
  subscribing, and per-share diagnostics are logged with `--verbose`.

Version 1.0.10
=============

- Adds PoCP v1.1 target-change bounds, retains the PoST consecutive-block
  limit after activation, and requires one exact launch-share output after
  activation without changing the wallet address or 5 percent value.
- Corrects v1.1 proof-bound, BIP143 scriptCode, byte-encoding, benchmark,
  and launch-parameter wording in the specification and whitepaper.
- Local GPU verification: hashcash 55.96 MH/s and 32 MiB PoST/verifiable
  compute 5.85 MH/s on AMD gfx1150; CPU/GPU self-tests agreed for hashcash,
  16-round PoST, 32-round verifiable compute, and multiple nonce regions.
- Adds explicit PoST storage-tradeoff and chain-work limitations, exact
  launch-share output enforcement tests, and a 15-run launch simulation scope.
- Documents the PoST storage tradeoff, launch backlog, target catch-up cap,
  BIP143 scriptCode, proof-size accounting, and remaining empirical evidence
  gaps. These documentation changes do not alter PoST or GPU proof formats.

- Fixes PoCP v1.1 activation lookup for synthetic and partial block indexes,
  avoiding skip-list assumptions during unit tests.
- Fixes the v1.0.6 cross-platform `CBlockIndex::phashBlock` test type.

- Fixes the PoCP activation schedule and timestamp manipulation findings from
  the 2026-12-14 independent AI review.
- Activates the PoCP v1.1 safety envelope at mainnet block 979225, five blocks
  after fork block 979220. The creator wallet address and 5 percent launch
  share remain unchanged.
- Keeps both hashcash and PoST mining active at activation.
- Adds PoST `hashType=2` with 32 verifiable-compute rounds after activation.
- Keeps GPU/OpenCL and CPU PoST mining compatible with verifiable-compute
  blocks; 16-round `hashType=1` blocks remain backward-compatible.
- Adds replay-time and P2P hardening for the PoCP v1.1 envelope.
- Decouples newly generated wallet post-quantum keys from ordinary on-chain
  secp256k1 keys. Legacy addresses remain recoverable and migration is
  documented.

Bitcoin Efficient 1.0 is the live main-network build, launched on 8 December
2026. The fork block is Bitcoin block 979,220
(`00000000000000000000513b3ff7e464acb89257caa2afad72bd929b95803831`), the
DNS seed is `seed.bitcoinefficient.com`, and the launch share is paid to
`btce1zv80v02fler0p8wkq9pjyxaxwyph7a2dj5rsr8xr88pcalla9huvsz04rda`.

Version 1.0 is built on Bitcoin Core at upstream commit `fa2a5b8f3aeb`
(March 2021). Read [pocp-specification.md](pocp-specification.md), especially
section 12, before relying on it: the consensus design has not been
independently reviewed.

Please report bugs through the issue tracker of the project's repository on
GitHub.

Requirements
============

- The release has programs for 64-bit Linux (glibc 2.34 or later), 64-bit
  Windows, and Macs with Apple silicon and macOS 15 or later. To build from
  source, use the autotools build on Ubuntu 22.04, including under WSL.
- A node needs Bitcoin's whole history up to the fork block: about 900 GB to
  download and verify, and about a terabyte of disk space.
- Keep Bitcoin Efficient separate from Bitcoin. Do not point it at a Bitcoin
  data directory or copy a Bitcoin wallet into it.

What is in version 1.0
======================

Consensus
---------

- **A fork of Bitcoin's history.** Bitcoin Efficient shares Bitcoin's chain up
  to a fork block chosen at launch. The outputs unspent at that block are the
  initial balances.
- **Proof of Computation.** Above the fork block, each block is mined in one
  of two lanes: SHA-256 hashcash, which existing mining hardware can keep
  using, or a storage-based proof (PoST) over a datastore that the miner
  builds for each epoch. Each lane has its own difficulty, adjusted every
  block.
- **Launch difficulty.** Both lanes start at Bitcoin's difficulty and get
  easier each day that passes without a block, so the network starts even with
  little mining hardware.
- **Launch share.** Five percent of every coinbase payout goes to a script set
  at launch.
- **Replay protection.** Above the fork block, signatures commit to a
  BTCE-specific hash. A transaction signed for Bitcoin is invalid on Bitcoin
  Efficient, and vice versa.
- **Post-quantum outputs.** A new kind of output, with addresses that start
  with `btce1z`, can only be spent with an SLH-DSA-SHA2-256s signature
  (FIPS 205). The message being signed passes through layered hashing built on
  the sequences of the New Field proposal.

Network
-------

- The main network has its own message start, ports (8633 for peers, 8632 for
  RPC) and address formats (`E`, `e` and `btce1`).
- A new node downloads Bitcoin's blocks up to the fork block directly from
  nodes of the Bitcoin network, and disconnects from them when it reaches the
  fork block. `-bitcoinhistory` and `-bitcoinhistorypeer` control this.
- There is no test network or signet. Development uses regtest, where
  `-btceforkheight=<n>` turns the fork rules on above height `n`.

Amounts
-------

- One BTCE is 100,000 satoshis, so amounts have five decimal places and the
  supply limit is 21 billion BTCE. On-chain amounts are unchanged: a balance
  carried over from Bitcoin shows as 1,000 times the bitcoin figure and is the
  same share of the supply.
- The RPC interface, the options that take an amount, fee rates per 1,000
  virtual bytes and the GUI all use BTCE. Fee rates in sat/vB and the values
  in `getblocktemplate` stay in satoshis. Software written for Bitcoin Core's
  RPC interface must be adapted, or its amounts will be off by a factor of
  1,000.

Wallet
------

- `getnewaddress "" quantum` returns a post-quantum address.
- `setwalletflag post_quantum true` switches a wallet to post-quantum
  addresses: its new receiving and change addresses are then post-quantum.
  Every wallet starts with ordinary addresses, and existing coins stay where
  they are until their owner moves them.
- `getwalletinfo` reports `post_quantum`, and `getaddressinfo` reports
  `isquantum` and `quantum_pubkey`.
- `-quantumkeypool=<n>` sets how many post-quantum keys a switched wallet
  keeps ready (default 20).
- Spending from a post-quantum address takes about 7,500 virtual bytes per
  input, so it costs more in fees.

GUI
---

- The GUI has its own look in the logo's colours, and its Overview page shows
  the state of the fork and of the two lanes.
- **Settings > Post-quantum addresses** switches the wallet, and **Settings >
  Move coins to a post-quantum address** prepares a payment of the whole
  balance to a new post-quantum address of the same wallet.
- The Receive page offers a post-quantum address when the wallet has been
  switched.
- Amounts are shown in BTCE, mBTCE or satoshis.

Mining
------

- `contrib/btce/btce-miner.py` mines both lanes on a GPU through OpenCL, using
  the node's `getblocktemplate`.
- `contrib/btce/btce-stratum.py` is a solo stratum server for SHA-256 mining
  hardware in the hashcash lane. Each miner uses its own address as the user
  name and is paid there for the blocks it finds.
- `generatetoaddress <n> <address> <maxtries> post` mines PoST blocks with the
  node's built-in CPU miner.
- `getblocktemplate` returns a `pocp` object with the PoST lane's parameters
  and a `btcecreator` object with the launch share the coinbase must pay.
- `-solomining` lets a node hand out work while it has no peers or an old tip,
  which is the state of every node before the first block.

Inherited from Bitcoin Core
===========================

The code base is Bitcoin Core's development branch as of March 2021, which
is later than Bitcoin Core 0.21. For users of Bitcoin Core 0.21, that branch
brings these changes. Bitcoin Core's notes for them were not complete at that
point, so the list may not be either.

- The `-natpmp` option maps the listening port with NAT-PMP. If both UPnP and
  NAT-PMP are enabled, a successful allocation from UPnP takes precedence.
- `signmessage` and `verifymessage` return `RPC_INVALID_ADDRESS_OR_KEY` (-5)
  for an invalid address, and `verifymessage` returns `RPC_TYPE_ERROR` (-3)
  for a malformed signature. The two codes were previously the other way
  round.
- `getpeerinfo` returns `bip152_hb_to` and `bip152_hb_from`, which say whether
  the node selected the peer, or the peer selected the node, for
  high-bandwidth compact block relay (BIP 152).
- Addresses for witness version 1 and higher use Bech32m (BIP 350) instead of
  Bech32, both when RPCs accept addresses and when they return them.

Known limitations
=================

- The consensus rules, the SLH-DSA implementation and the way they are
  integrated have not been independently reviewed.
- The energy use of the PoST lane has not been measured against hashcash.
- A complete automated download of every Bitcoin block from a fresh data
  directory has not been repeated in every environment. The live first node
  downloaded and validated Bitcoin blocks 977572 through the 979220 fork
  block directly from Bitcoin nodes; rehearsal loading covered 977553 through
  977571, and earlier rehearsals tested the first 288,000 blocks and the
  history below a fork block.
- The programs are not code-signed, so Windows and macOS warn about them, and
  the builds are not reproducible.
- The macOS programs are built and tested automatically. The macOS GUI has not
  been used on a Mac by hand yet. They have no UPnP, NAT-PMP or ZeroMQ support,
  and there is no build for Macs with Intel processors.
- Descriptor wallets and multi-signature scripts have no post-quantum
  addresses.

Section 12 of the specification lists the weaknesses of the design in detail.
