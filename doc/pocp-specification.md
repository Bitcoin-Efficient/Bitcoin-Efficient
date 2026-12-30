# Bitcoin Efficient Proof of Computation (PoCP)

This document specifies the consensus rules Bitcoin Efficient (BTCE) applies
above its fork height. It is the normative description of what the node in this
repository implements.

## 1. Status

This is version 1.0: the rules that Bitcoin Efficient 1.0 implements. They are
one concrete interpretation of the PoCP outline in the
[proposal](https://github.com/Mentors4EDU/bip-amkn-posthyb/blob/main/bip-draft.mediawiki),
which names the ingredients but leaves the formats, parameters and arithmetic
open. Each of those choices was made for this implementation and has not been
reviewed by anyone else. Section 12 lists the known weaknesses. The live main
network launched with these rules on 8 December 2026 at Bitcoin block 979220.

The [whitepaper](../whitepaper/whitepaper.pdf) gives an overview of the
design. Where the two differ, this document is the one that holds.

## 2. Relationship to the proposal

The proposal asks for a PoW/PoST hybrid selected by an `algoType`, which keeps
SHA-256 hashcash mining usable and adds a storage-based proof that is checked as
a form of verifiable computing. Its `PoCP` function lists six inputs:

| Proposal input | In this specification |
| --- | --- |
| `transaction` | The block's transactions, committed by the header as in Bitcoin |
| `epoch_time` | The PoST epoch and its seed block (6.1) |
| `algoType` | Four bits of the block version select the lane (4) |
| `block_n` | Block height; rules apply above the fork height (3) |
| `key` | The 32-byte datastore key chosen by the miner (6.2) |
| `hashType` | One byte naming the datastore hash construction (6.2) |

Not covered, because the proposal defers them or gives no construction:

- A signature scheme proven to rest on an NP-complete problem. The proposal
  does not specify a signature scheme. Classic McEliece, which it mentions, is
  a key encapsulation mechanism and cannot produce signatures, and "quantum
  diceware" and "quantum recursive hashing" are not defined. The new address
  type (9.6) therefore uses SLH-DSA, the stateless hash-based signature scheme
  of FIPS 205, at its highest security category. It also incorporates the
  mathematics of the author's New Field proposal, which is what the
  "variation of hashing" in the hard fork proposal refers to, as layered
  hashing of the message being signed. No signature scheme in use, including
  this one, is known to be NP-complete in the sense the proposal hopes for.
- A change to the amounts on the chain. Outputs and the subsidy schedule are
  the same as Bitcoin's and are counted in satoshis, and the limit remains
  2,100,000,000,000,000 satoshis. Amounts are displayed in a smaller unit than
  Bitcoin's, in which that limit is 21 billion BTCE (9.5).

Three rules here do not come from the proposal: the launch share (9.1), the
signature hash that separates Bitcoin Efficient transactions from Bitcoin's
(9.2) and the network identity (9.3). Neither does the way a node obtains the
history it shares with Bitcoin (9.4), nor the unit in which amounts are
written (9.5). The post-quantum address type the proposal asks for is
specified in 9.6.

## 3. Fork point

Bitcoin Efficient shares Bitcoin's block chain up to and including one block,
the *fork block*. It was chosen when the network was launched, six blocks
below Bitcoin's tip at that moment. Its height and 80-byte header are recorded
in `src/btcelaunch.h`, and every node on the network is built with the same
values.

The fork block of the main network is Bitcoin block 979220,
`00000000000000000000513b3ff7e464acb89257caa2afad72bd929b95803831`, with the
timestamp 1796690052 (8 December 2026, 00:34:12 UTC) and `nBits` `0x1701f0a3`.

Let `F` be the fork block's height. A block at height `F` is valid only if it
is the fork block. Blocks at heights up to `F` follow Bitcoin's rules. Taproot
is enforced for all of them except block
`0000000000000000000f14c35b2d841e986ab5441de8c585d5ffe55ea1e395ad`, as in
Bitcoin Core. The rules in sections 4 to 9 apply to every block above `F`.

The unspent outputs at the fork block are the initial BTCE balances.

## 4. Lanes and algoType

Bits 8 to 11 of the block version are the block's `algoType`:

    algoType = (nVersion >> 8) & 0xF

| algoType | Lane |
| --- | --- |
| 0 | hashcash (5) |
| 1 | PoST (6) |
| 2 to 15 | invalid (`bad-pocp-algo`) |

These bits must not be used for version-bits signalling or version rolling.
The bits used for rolling by BIP 320 (13 to 28) are not affected.

## 5. Hashcash lane

A hashcash block is valid as in Bitcoin: the double-SHA-256 hash of its header,
read as a little-endian number, must not exceed the target encoded in `nBits`.
`nBits` must equal the value section 7 gives for the hashcash lane.

Existing SHA-256 mining hardware and the stratum and `getblocktemplate`
interfaces work unchanged in this lane.

## 6. PoST lane

A PoST block proves that its miner holds a datastore built for the current
epoch, and that lookups in that datastore, driven by the block header, produced
a value below the lane's target.

Notation: `H(tag, data) = SHA256(SHA256(tag) || SHA256(tag) || data)` with the
tag as ASCII. Integers are little-endian. A 32-byte hash is converted to a
number by reading it as little-endian. `hdr` is the 32-byte double-SHA-256 hash
of the block header in the order the hash function produces it, which is the
reverse of how block hashes are printed.

The epoch seed, key, root, entries and every sibling are exactly 32 bytes.
`hashType` and `k` are single unsigned bytes. The epoch seed hash is serialized
as its raw 32-byte digest. The 8-byte entry index `i`, all first-8-byte
challenge integers, and the PoST coinbase's key/root fields use little-endian
integers or raw 32-byte values exactly as named above.

### 6.1 Epochs and the epoch seed

With epoch length `E` and seed lag `L`, a block at height `h > F` belongs to
epoch `e = floor((h - F - 1) / E)`. Its seed block is at height

    F                      if e = 0
    F + e * E - L          otherwise

and `epoch_seed` is that block's hash. The seed of an epoch is therefore known
`L` blocks before the epoch starts.

### 6.2 Datastore seed and hashType

A datastore is identified by the epoch seed, a 32-byte `key` chosen by the
miner, a `hashType` and its size `k` (log2 of the number of entries):

    seed = H("BTCE/PoST/seed", epoch_seed || key || hashType || k)

`hashType` and `k` are one byte each. `hashType` 1 is the 16-round tagged
SHA-256 construction defined by this section. After PoCP v1.1 activation,
`hashType` 2 is the verifiable-compute construction: the same datastore and
Merkle proof are used, but the challenge performs 32 mixed lookups instead of
16. `k` must satisfy
`k_min <= k <= k_max`.

The key lets miners and pools hold different datastores. It has no other
meaning.

### 6.3 Entries and root

The datastore has `N = 2^k` entries of 32 bytes:

    D[0] = H("BTCE/PoST/entry", seed || 0 || zero32 || zero32)
    D[i] = H("BTCE/PoST/entry", seed || i || D[i-1] || D[ref(i)])        for i >= 1

    lo     = max(0, i - 2^20)
    ref(i) = lo + (first 8 bytes of D[i-1] as an integer) mod (i - lo)

`i` is serialized as 8 bytes and `zero32` is 32 zero bytes. Each entry depends
on its predecessor and on one earlier entry within a window of 2^20.

The entries are the leaves of a binary Merkle tree with
`node = H("BTCE/PoST/node", left || right)`. Its root is `root`.

### 6.4 Commitment

The coinbase transaction of a PoST block must have an output whose script is
exactly 72 bytes:

    0x6a 0x46 "PoST" hashType k key root

that is `OP_RETURN`, a 70-byte push, the four ASCII bytes `PoST`, then the
fields of 6.2 and the root. If several outputs match, the last one is used.
The block is invalid (`bad-post-commitment`) if there is none or if `hashType`
or `k` is not allowed. The commitment is part of the coinbase transaction and
therefore of the block hash.

### 6.5 Attempt digest

For a header hash `hdr`:

    d = H("BTCE/PoST/challenge", hdr || root)
    repeat 16 times:
        c = (first 8 bytes of d as an integer) mod N
        d = H("BTCE/PoST/mix", d || D[c])

The final `d` is the attempt digest. Each lookup position depends on the
entries read before it.

### 6.6 Proof

In a PoST block, the witness of the coinbase input has two items: the 32-byte
witness reserved value of BIP 141 and the proof. The block must have a witness
commitment. Blocks of the hashcash lane must have exactly one item, as in
Bitcoin.

An *opening* of entry `i` is `D[i]` followed by its `k` Merkle siblings from
the leaf level upwards, `32 * (1 + k)` bytes. The proof is the concatenation,
for each round of 6.5 in order (16 rounds for `hashType=1`, 32 rounds for
`hashType=2`), of:

- the opening of `D[c]`, and
- if `c > 0`, the openings of `D[c-1]` and `D[ref(c)]`.

For `hashType=1`, the worst case is 48 openings and 32 * (1 + k) bytes:
32,256 bytes at k=20 and 56,832 bytes at k=36. It uses at most
`48*k + 34 = 1,762` tagged-hash evaluations at k=36.

For `hashType=2`, the worst case is 96 openings: 64,512 bytes at k=20 and
113,664 bytes at k=36. It uses at most `96*k + 66 = 3,522` tagged-hash
evaluations at k=36. Values do not exceed those bounds when repeated openings
are allowed to be deduplicated in a proof implementation.

The verifier recomputes the rounds. In each round it checks that every opening
hashes to `root`, and that `D[c]` equals the value 6.3 defines from `seed`,
`c` and the two opened parents (two zero hashes for `c = 0`). The proof must
have no bytes left over. A block whose proof is absent or fails these checks is
treated as a damaged copy (`bad-post-proof-missing`, `bad-post-proof`): the
proof is witness data, so the same block may still arrive intact.

### 6.7 Target

With `T` the target encoded in `nBits`, the block is valid if

    (digest as a number) >> (k - k_min)  <=  T

otherwise it is invalid (`high-post-hash`). A datastore twice as large is
credited with twice the chance per attempt. `nBits` must equal the value
section 7 gives for the PoST lane, and `T` must not exceed the PoST limit.

The header hash of a PoST block does not have to meet a target.

## 7. Difficulty

Each lane has its own target, adjusted every block, with target spacing `S`
between blocks of the same lane and half-life `Hl`. With both lanes active,
the chain averages one block every `S / 2` seconds.

Both lanes are scheduled from the fork block. For a block `B` of lane `a` whose
parent is `P`:

- `n` is the zero-based count of blocks of lane `a` at heights `F + 1` up to
  `P`. Thus the first lane block above `F` has `n = 0`, the second has `n = 1`,
  and the nth block has `n = n - 1` here. This indexing makes the schedule
  formula agree with the prose: the nth block is due `S * n` seconds after the
  activation origin.
- `tb = time(B) - (time(B) mod W)` is the start of the time window `W` that
  holds `time(B)`, for blocks at or above the time-window height `Hw`. Below
  `Hw`, `tb = time(B)`.
- `t = max(time(P), tb - G)`, where `G` is the grace period. A block is
  scheduled by its parent's time, or by its own time window once it is more
  than `G` after its parent.
- `dt = t - time(fork block)`.

The lane is on schedule when `dt = S * n`, and then has its initial target.

```
exponent = ((dt - S * n) * 65536) / Hl        integer division truncating toward zero
shifts   = floor(exponent / 65536)
frac     = exponent - shifts * 65536          0 <= frac < 65536
factor   = 65536 + ((195766423245049 * frac + 971821376 * frac^2 + 5127 * frac^3 + 2^47) >> 48)
target   = (initial_target * factor) * 2^(shifts - 16)      rounded down
```

If the result is 0 it becomes 1. If it exceeds the lane's limit, or cannot be
represented in 256 bits, it becomes the limit. `nBits` is the compact encoding
of the result and must match exactly (`bad-diffbits`). An initial target of
more than 239 bits is not adjusted.

`factor / 65536` approximates `2^(frac / 65536)`; the polynomial is the one
used by Bitcoin Cash's aserti3-2d algorithm. A lane's target doubles for every
`Hl` seconds it is behind schedule and halves for every `Hl` seconds it is
ahead. One lane does not affect the other's target.

At PoCP v1.1 activation, the schedule is lane-local. For a lane block, the
parent is the most recent block of that lane at or above the activation height,
and the schedule origin is the activation block. The result of the ASERT
calculation is then capped relative to that lane parent: it may be no greater
than `16/15` of the parent's target and no less than `15/16` of the parent's
target. This per-block cap limits rapid target catch-up, while the activation
block and the first block of each lane remain scheduled by the fork and
activation parameters.

The term `tb - G` keeps the chain from stalling. Without it a target
could only change when a block was found, so a target no miner could meet
would stay in place forever. With it, both targets fall as time passes without
a block,
until they reach their limits, and this is how the network starts: at
Bitcoin's difficulty, and then as much easier as its miners need. `G` equals
the furthest a block's time may lie ahead of a node's clock, so a node never
accepts a block scheduled by a time later than `max(time(P), now)`, where
`now` is the node's clock.

The time window `W` makes the target hold for a stretch of block times rather
than change with every second. From height `Hw`, all block times in the same
window `[k * W, (k + 1) * W)` give the same `nBits`, so mining hardware that
advances `nTime` as it searches (as ASICs do) produces valid blocks for up to
`W` seconds on one piece of work. Below `Hw` the window is one second, which
is the rule of the first release: `nBits` changed with `time(B)` at the
resolution `Hl / 65536`, about 1.3 seconds, and such hardware could only make
a block with the exact `nTime` it was given.

Three consequences:

- While blocks arrive within `G` of their parents, a block's target depends
  only on its ancestors. Changing `nTime` in the header then leaves `nBits`
  valid. For a later block `nBits` depends on the window `nTime` is in, and a
  miner that moves `nTime` into another window must recompute `nBits`.
- The block that ends a stall is scheduled `G` earlier than its successors, so
  the block after it is easier by a factor of `2^(G / Hl)`, about 6 percent.
- A miner can set its block's time up to `G` ahead of the clock. The block is
  then scheduled by the current time instead of its parent's, which makes its
  target easier by `2^(d / Hl)`, where `d` is the time since the parent's
  timestamp: about 1 percent after 20 minutes. With the time window, a miner
  that wants the easiest target sets `nTime` in the window `G` ahead.

## 8. Chain work

The work of a block above `F` is `floor(2^256 / (Th + 1))`, where `Th` is the
target section 7 gives a hashcash block with the same parent and time. For a
hashcash block, that is the block's own target. A PoST block counts the work a hashcash
block would have needed in its place. The valid chain with the most total work
is the active chain, as in Bitcoin.

## 9. Other rules

- At most `C` PoST blocks may follow one another in a row
  (`bad-post-consecutive`).
- All other rules are the same as Bitcoin's: block weight, the subsidy schedule,
  timestamps, coinbase maturity, and transaction and script validity except
  for 9.2.
- The reference node does not warn about unknown version bits for bits 8 to 11
  above the fork height.

### 9.1 Launch share

The network has one *launch script*, a `scriptPubKey` set at launch together
with the fork block and recorded in `src/btcelaunch.h`. On the main network
it is the post-quantum output (9.6)
`522061dec7a93fc8de13bac028644374ce206feea9b2a0e03398673871dfffa5bf19`, the
address `btce1zv80v02fler0p8wkq9pjyxaxwyph7a2dj5rsr8xr88pcalla9huvsz04rda`. In every block above
`F`, the coinbase outputs whose `scriptPubKey` equals the launch script must
together hold at least

    floor(V * 5 / 100)

where `V` is the total value of all outputs of the coinbase transaction. A
block whose coinbase holds less is invalid. `V` itself is bounded by subsidy
plus fees, as in Bitcoin. The share is therefore 5 percent of what the block
pays out, transaction fees included, and it comes out of the miner's reward:
no coins are created for it. A coinbase that pays out nothing owes nothing.

The share is in effect for as long as the chain runs. Changing the script or
the percentage is a hard fork. A network without a launch script (regtest by
default) has no such rule.

The five-percent value is a disclosed launch choice, not a parameter derived
from the PoCP proposal or a security calculation. No sunset or on-chain
governance mechanism is specified; changing or ending it requires a hard fork.

From PoCP v1.1 activation forward, the coinbase must contain exactly one
output whose `scriptPubKey` is the launch script, and that output must be
exactly `floor(V * 5 / 100)`. Splitting the same total across two or more
launch-script outputs is invalid. This rule preserves the existing script and
5 percent percentage; it prevents ambiguous and dust-fragmented payouts.

### 9.2 Transaction signatures

Above `F`, a signature does not sign Bitcoin's signature hash `h`. It signs

    SHA256(SHA256("BTCE/sighash") || SHA256("BTCE/sighash") || h)

This holds for every signature check in a script: ECDSA in legacy and witness
version 0 scripts, where `h` is double-SHA-256 over the legacy or BIP 143
serialization, including the constant `h` = 1 that legacy `SIGHASH_SINGLE`
yields without a matching output, and Schnorr in witness version 1 key and
script paths, where `h` is the BIP 341 hash.

A signature made for one chain is therefore invalid on the other. A transaction that
spends an output existing on both chains can only be confirmed on the chain it
was signed for, in either direction. Outputs that can be spent without any
signature are not protected by this rule.

For `h` = bytes `00` to `1f` the signed message is
`96c1cfab674e62bc10fee37924d9ca8428b594e8ea55a6298e32104eab8911a2`.

The reference node applies the rule to the transactions it relays from the
moment the fork block becomes its tip, and drops the transactions it held
before that.

### 9.3 Network identity

These values are not consensus rules. They keep Bitcoin Efficient's nodes and
wallets separate from Bitcoin's.

| | Bitcoin Efficient main network | Bitcoin |
| --- | --- | --- |
| Message start (the four bytes every peer-to-peer message begins with) | `b1 84 df fc` | `f9 be b4 d9` |
| Peer-to-peer port | 8633 | 8333 |
| RPC port | 8632 | 8332 |
| Pay-to-public-key-hash address version | 33 (addresses start with `E`) | 0 (`1`) |
| Pay-to-script-hash address version | 92 (`e`) | 5 (`3`) |
| Witness address prefix | `btce` | `bc` |
| Private key and extended key encodings | same as Bitcoin | |

The message start is the first four bytes of
SHA-256("Bitcoin Efficient main network") with the top bit of each byte set.
Private keys keep Bitcoin's encoding because a key that controls coins at the
fork block controls them on both chains. Block files on disk keep Bitcoin's
marker `f9 be b4 d9`, so that the shared history can be imported from a
Bitcoin node's block files. The DNS seed is `seed.bitcoinefficient.com`.
There are no fixed seeds, and there is no BTCE test network or signet.

### 9.4 Download of the shared history

This is not a consensus rule either. The chain up to the fork block is
Bitcoin's, and the nodes of the Bitcoin network already hold it. While its own chain
is below the fork block, a node keeps up to eight outbound connections to
Bitcoin nodes, which it finds through Bitcoin's DNS seeds, and uses Bitcoin's
message start on them. On such a connection, the node

- announces no services and no transaction relay, under its own user agent;
- requires the peer to announce `NODE_NETWORK`, `NODE_WITNESS` and a height of
  at least `F`;
- sends `version`, `verack`, `ping`, `pong`, `getheaders` and `getdata`, and
  nothing else: no addresses, no inventory, nothing about its own chain;
- reads `version`, `verack`, `ping`, `pong`, `headers` and `block`, and
  ignores every other message;
- uses headers only up to height `F`, and blocks only if it asked for them.

Headers and blocks obtained this way are validated like any others. Because
the block at height `F` must be the fork block (section 3), a Bitcoin node can
supply nothing but Bitcoin's chain up to it. The addresses of Bitcoin nodes
are not stored among those of Bitcoin Efficient nodes. When the chain reaches
the fork block, these connections are closed and no new ones are opened.
Incoming connections that use Bitcoin's message start are still refused.

While a Bitcoin node is connected, blocks more than 100 below the fork block
are requested from Bitcoin nodes only, so that Bitcoin Efficient's own nodes
do not have to serve the shared history to every new node. Blocks closer to
the fork block are requested from all peers. Peers that the user named with
`-addnode` or `-connect` are asked for any block.

`-bitcoinhistory=0` turns this off, and `-bitcoinhistorypeer` names the
Bitcoin nodes to use. With the download turned off, a node gets the history
from peers on its own network or from a Bitcoin node's block files
([btce-node.md](btce-node.md)).

### 9.5 Unit of amounts

This is not a consensus rule either. Blocks and transactions hold amounts in
satoshis, as in Bitcoin, and the subsidy schedule and the limit of
2,100,000,000,000,000 satoshis are the same as Bitcoin's. What differs is the
unit in which programs and people write those amounts:

| | Bitcoin Efficient | Bitcoin |
| --- | --- | --- |
| Unit | BTCE | BTC |
| Satoshis in one unit | 100,000 | 100,000,000 |
| Decimal places | 5 | 8 |
| Supply limit | 21,000,000,000 BTCE | 21,000,000 BTC |
| Block subsidy at heights 840000 to 1049999 | 3,125 BTCE | 3.125 BTC |

An output that holds `n` satoshis at the fork block holds `n` satoshis on
Bitcoin Efficient. Written in BTCE, that is a thousand times the number of
bitcoins: the satoshis of 1 BTC are 1,000 BTCE. The limit and every block's
subsidy are a thousand times larger in BTCE as well, so each output remains
the same fraction of the supply as before, and no coins are created.

The reference node uses this unit wherever it reads or writes an amount of
coins: in the RPC interface, the options, the wallet and the GUI. Fee rates per
1,000 virtual bytes are in BTCE (BTCE/kvB). Fee rates in satoshis per virtual
byte and the values in `getblocktemplate` are in satoshis, as in Bitcoin.
Software written for Bitcoin Core's interface must take the five decimal
places into account: a number that means bitcoins there means BTCE here.

### 9.6 Post-quantum outputs

This is a consensus rule. It adds one kind of output, which is locked to a
public key of SLH-DSA-SHA2-256s, the stateless hash-based signature scheme of
[FIPS 205](https://csrc.nist.gov/pubs/fips/205/final) at security category 5.
The scheme is used exactly as standardised. All other outputs are signed for
as in Bitcoin, with the change described in 9.2.

**Output.** A *post-quantum output* has the 34-byte scriptPubKey

    OP_2 <32 bytes>

which is a witness version 2 program. Its 32 bytes are the SHA-256 hash of a
64-byte public key. Its address is the Bech32m encoding of that program and
starts with `btce1z`.

**Spending.** In a block above `F`, an input that spends a post-quantum output
is valid only if

- its scriptSig is empty and its witness has exactly two items, `sig` and
  `pk`;
- `pk` has 64 bytes and SHA-256(`pk`) is the program;
- `sig` has 29,793 bytes: a signature of 29,792 bytes followed by one hash
  type byte, which is `01`, `02` or `03`, alone or with `80` added
  (`SIGHASH_ALL`, `NONE`, `SINGLE`, `ANYONECANPAY`, as in Bitcoin);
- the signature verifies under `pk`, with the context string `BTCE` (4 bytes)
  in the sense of FIPS 205, for the 32-byte message

      m = NF(SHA256(SHA256("BTCE/sighash") || SHA256("BTCE/sighash") || h))

  where `h` is the BIP 143 signature hash of the input for that hash type,
  with the spent scriptPubKey as script code and the spent amount, and `NF`
  is the layered hashing of 9.6.1.

Wrapped in a pay-to-script-hash script, the program is not a post-quantum
output. Such an input is not counted as a signature operation; the size of its
witness, 29,862 bytes, limits the work of checking it.

At and below `F`, and on a chain without a fork, the rule does not apply: the
program is an unknown witness program that anyone can spend, as in Bitcoin.
Any output of this form that already exists in Bitcoin's chain at the fork
block can no longer be spent above it, unless someone finds a public key with
that hash.

The reference node relays transactions with such inputs once the fork block
is its tip. It treats a post-quantum output as dust if it is worth less than
the cost of spending it (an input of about 7,500 virtual bytes) at the dust
fee rate. As with every transaction, it does not relay one above 400,000
weight units, which allows at most 13 such inputs.

#### 9.6.1 The New Field sequences and their layered hashing

`NF` is built on the sequences from the author's proposal
[Quantum Cryptography and its subset Quantum Recursiveness](https://github.com/Mentors4EDU/New-Field/blob/master/README.md)
("New Field"), which puts them forward "for the purpose of multi-path layer
mathematical recursion/continued hashing". All three are computed exactly:

| | Formula | n = 0, 1, 2, ... |
| --- | --- | --- |
| `a(n)` | `4^(n^2) + n!` | 2, 5, 258, 262150, 4294967320, 1125899906842744, 4722366482869645214416, 316912650057057350374175806384, ... ([OEIS A309675](https://oeis.org/A309675)) |
| `b(n)` | `4 n! / (2!)^n` | 4, 2, 2, 3, 6, 15, 45, 315/2, 630, 2835, ... |
| `c(n)` | `(4 n! / (2!)^n * 2)^n = (2^(3-n) n!)^n` | 1, 4, 16, 216, 20736, 24300000, 531441000000, 307732862434921875, ... |

`b` is the proposal's first sequence. It equals 4 at `n` = 0, is fractional
at `n` = 7, and is again an integer infinitely often for larger `n` (for
example, `b(8) = 630` and `b(9) = 2835`). `c` is its expansion, and its
values match the table in the proposal. `a` is the integer sequence with which
the proposal replaces `b`. The proposal submitted `b` under the draft number
A309669, which the OEIS has since assigned to a different sequence.

The proposal's statement about the offset `n` = -1 determines where the
recursion starts. Since `n! = (n + 1)! / (n + 1)`, the factorial of -1 is 1/0,
so `a` has no finite value there; the proposal takes it to be minus infinity,
the lowest possible value. There is therefore no layer below `n` = 0, and the
value at offset -1 is the input itself. The recursion has 8 layers, `n` = 0
to 7, the same number as the layers of Merkle trees in the signature's
hypertree.

Let `h(-1)` be the 32-byte input. Each layer hashes the previous value along
three paths, one for each sequence, and then combines them:

    A    = SHA256(Ta || Ta || a(n)             || h(n-1))    Ta = SHA256("BTCE/NewField/a")
    B    = SHA256(Tb || Tb || num b(n) || den b(n) || h(n-1))    Tb = SHA256("BTCE/NewField/b")
    C    = SHA256(Tc || Tc || num c(n) || den c(n) || h(n-1))    Tc = SHA256("BTCE/NewField/c")
    h(n) = SHA256(T  || T  || n || A || B || C)              T  = SHA256("BTCE/NewField")

`NF` is `h(7)`. Numbers are encoded as 32 bytes, most significant byte first.
`num` and `den` are the numerator and denominator in lowest terms, and `n` is
one byte.

What this does and does not do: `NF` is a composition of SHA-256 with public
constants. Two inputs with the same output would yield a SHA-256 collision, so
`NF` is as collision resistant as SHA-256, and it determines which message a
signature commits to. It contains no secret and adds nothing to the strength
of the signature, which comes from SLH-DSA and from SHA-256 and SHA-512.

#### 9.6.2 The reference wallet

This part is not a consensus rule. The wallet derives the post-quantum key of
an address from one of its private keys `k` (32 bytes). The 96-byte seed of
the key pair (`SK.seed`, `SK.prf` and `PK.seed` in FIPS 205) is

    HMAC-SHA512("BTCE/quantum-key", 00 || k) || first 32 bytes of HMAC-SHA512("BTCE/quantum-key", 01 || k)

and the wallet signs with the deterministic variant. A backup of the wallet's
keys therefore also backs up its post-quantum keys. The public key of `k`
never appears in a transaction and must stay unpublished: anyone who derived
`k` from it could reconstruct the post-quantum key.

A wallet's owner switches it to post-quantum addresses with
`setwalletflag post_quantum` or in the Settings menu. After that, its new
receiving and change addresses are post-quantum. `getnewaddress "" quantum`
returns one in any wallet. Coins received earlier stay under their old keys
until they are sent to a new address.

## 10. Parameters

| Parameter | Main network | Regtest |
| --- | --- | --- |
| Fork height `F` | 979220 | none unless `-btceforkheight=<n>` |
| Hashcash limit | `2^224 - 1` | `2^255 - 1` |
| PoST limit | `2^232 - 1` | `2^255 - 1` |
| Initial hashcash `nBits` | the fork block's `nBits`, `0x1701f0a3` | `0x207fffff` |
| Initial PoST `nBits` | the fork block's `nBits` | `0x207fffff` |
| Lane spacing `S` | 1200 s | 1200 s |
| Half-life `Hl` | 86400 s | 86400 s |
| Grace period `G` | 7200 s | 7200 s |
| Time window `W`, from height `Hw` | 600 s from block 979224 | 600 s from the first block above the fork height, or `-pocpwindowheight=<n>` |
| v1.1 target-change cap | ease <=16/15; tighten >=15/16 per lane block | same if activation enabled |
| Datastore size `k_min`..`k_max` | 20..36 (32 MiB..2 TiB) | 6..12 |
| Epoch length `E` | 2016 | 20 |
| Seed lag `L` | 144 | 2 |
| Consecutive PoST limit `C` | 3 | 3 |
| PoST hash types | 1 (PoST), 2 (verifiable compute after v1.1) | 1 and 2 |
| Launch script | the script in 9.1 | none unless given at startup |
| Launch share | 5 percent | 5 percent |
| Post-quantum outputs (9.6) | above `F` | above the fork height, if there is one |
| PoCP v1.1 activation | 979225, five blocks after fork block 979220 | `-pocpv11height=<n>` |

Both main network lanes start at the target of the fork block, so at launch a
hashcash block needs as many expected hashes as a Bitcoin block did, and a PoST
block as many expected attempts on a datastore of the smallest size. Section 12
describes what follows from that.

Regtest keeps both lanes at their initial target. `-pocpretarget` enables
section 7 with initial `nBits` `0x1e7fffff` in both lanes, and
`-btceforkblockhash=<hash>` pins the fork block. `-btceunit=0` makes a regtest
node write amounts in units of 100,000,000 satoshis instead of BTCE (9.5), as
the tests inherited from Bitcoin Core expect; no other network accepts it.

## 11. Test vectors

Datastore with `epoch_seed` = 32 bytes of `0x01`, `key` = 32 bytes of `0x02`,
`hashType` = 1, `k` = 6, and `hdr` = 32 bytes of `0x03`. Values are raw bytes
in hexadecimal.

    seed      4b324502032adee13052c4b1d5976ed280901ebe4c8662d1dfca8f4cfe2d5c27
    D[0]      4a5976f605ec994a034535f45d151355478217844111ee2de988930d77fd7e34
    D[1]      aedc958b4bd2b092ce7ca3260d6f5d4d754c5682488b4fcbae797340556d1230
    D[63]     8961f8cb98a32e34f2da7bd41e367e3523d0e17555f5aa93bf6ab311b08fc7df
    ref(63)   36
    root      a1d2005fd6d4b2f94b9fb82b079cfdad0010380e296a826ca3c73e273d7ee7e1
    first c   42
    digest    a79bac4db25c8574852ce695e1bfbc053085887bcbc3b6815ae763ab4915f588
    proof     10752 bytes, SHA-256 6678b8f7ef7c4eb1cea7aecc8b548e5b036d3d5c558cc2e819653d74b838eae0

Target as a function of `dt` and `n`, with `S` = 1200, `Hl` = 86400, the main
network limits, and initial `nBits` `0x1d00ffff` for hashcash and `0x1d03ffff`
for PoST (`dt`, `n`, resulting `nBits`):

    hashcash        0      1   0x1d00fd8d
    hashcash        0     72   0x1c7fff80
    hashcash   107655    100   0x1d00e7e2
    hashcash   940800   1000   0x1c1fffe0
    PoST            0      1   0x1d03f637
    PoST        86400      0   0x1d07fffe
    PoST       132345    100   0x1d046ab6
    PoST     10000000      3   0x1e00ffff

Scheduling with the main network parameters and initial `nBits` `0x17021673`
in both lanes, which is the target of Bitcoin block 976071. Times are in
seconds after the fork block's (`time(P)`, `time(B)`, `n`, resulting `nBits`):

    hashcash         0      600    0   0x17021673    initial target
    hashcash         0     7200    0   0x17021673    end of the grace period
    hashcash         0    10800    0   0x17022625    one hour later
    hashcash         0    93600    0   0x17042ce6    one day later: doubled
    hashcash         0  1216800    0   0x1900859c    14 days: 2^14 times easier
    hashcash         0  4067200    0   0x1d00ffff    limit, reached after 47 days
    PoST             0  4067200    0   0x1d010985
    PoST             0  4759200    0   0x1e00ffff    limit, reached after 55 days
    hashcash   1209600  1210200    1   0x19008455    after a first block at 14 days
    hashcash   1209600  1216800    1   0x19008455    same: within the grace period
    hashcash   1209600  1220400    1   0x19008837    one hour past it
    PoST       1209600  1210200    0   0x1900859c    the other lane is unaffected

Seed heights with the main network's `E` and `L`. On the main network,
`F` = 979220: blocks 979221 to 981236 use block 979220, and blocks 981237 to
983252 use block 981092. With `F` = 976071, as in the unit tests: blocks
976072 to 978087 use block 976071, blocks 978088 to 980103 use block 977943.

More vectors are in `src/test/pocp_tests.cpp`.

Post-quantum outputs (9.6). `NF` of the bytes `00` to `1f`:

    631119025d69c7ed1678812485856c10147f6a9d8860cd7cf42860fb7bac36b4

The key the reference wallet derives from the private key with the bytes `01`
to `20`, and the witness program of its outputs:

    public key  8f674b85220bfe51708448736a05b731d36c4d93f62c73bfc985ff9fa549c686
                df4ee7aac61a6848faec2e75c78f7a7c6996c66e51b1c50d7fdce10a12fac1aa
    program     48308a6b9bbb5db7068113decc4f075f3952227099f648ba9961816f63f915a1

The test vectors for SLH-DSA-SHA2-256s itself come from NIST's ACVP server; 25
of them are in `src/test/data/slhdsa_sha2_256s.json`.

## 12. PoCP v1.1 soft-fork envelope

The v1.0 consensus rules remain active before an explicit activation height.
At and after activation, a block must set bit 29 of `nVersion` as the PoCP
v1.1 signal. Hashcash and PoST both remain active. PoST blocks use
`hashType=2` and 32 verifiable-compute rounds after activation; `hashType=1`
remains accepted as the backward-compatible 16-round construction. Each lane's
schedule is computed from the activation block and the last block in that lane,
rather than from a cross-lane parent. The same lane cannot move to an earlier
timestamp after activation, and block timestamps still must satisfy Bitcoin's
median-time-past and forward-drift limits. The time window of section 7
applies to the lane-local schedule as well: the block's own time enters the
schedule as the start of its window.

After activation, a lane target may ease by at most 16/15 and tighten by at
most 15/16 between one lane block and the next. This per-block cap limits
subsidy-catching after a long easement. The consecutive-PoST block cap
remains active after activation, limiting headers-only PoST chain presentation
while both hashcash and PoST blocks remain permitted.

The activation height is `nPoCPV11ActivationHeight`. Mainnet uses 979225,
the fifth block after fork block 979220. It may be overridden in tests with
`-pocpv11height`. No block at or below the live fork block 979220 is changed
by this envelope. The creator script and 5% launch share remain unchanged.
The consecutive-PoST cap remains active after v1.1 to limit headers-only PoST
chain presentation. Hashcash and PoST blocks are both still permitted.

This is an emergency safety envelope, not a replacement for a reviewed PoReP
or proof-of-space construction. A future activation of a replacement PoST
scheme requires new format, proof, target and activation rules.

## 13. Security considerations and known limitations

**Not reviewed.** These rules were designed for this implementation. Treat
every item below as open until someone independent has examined it.

**What a PoST proof shows.** It shows that the opened entries belong to a
committed tree and that the challenged entries follow from their parents. It
does not show that the whole datastore was built in order. A miner can fill a
datastore in parallel chunks, at the cost of a few unusable entries at the
chunk boundaries. There is no verifiable delay, so this is not a proof of
space-time in the sense of Chia.

**Mining is still a search.** A PoST miner tries header nonces. HashType 1
uses 16 lookups; after v1.1, hashType 2 is the verifiable-compute form and
uses 32 lookups. The attempt rate is bounded by random-access speed, and the
chance per attempt grows with the datastore. The fastest setup is a datastore
held in memory. No
measurement supports a claim that this uses less energy per unit of security
than hashcash.

**Storage tradeoffs are not proven.** The construction verifies local
consistency and Merkle openings but does not prove an lower bound on physical
storage or a lower bound on recomputation. Sparse checkpoints or parallel
chunk construction can reduce storage below the committed size. No pebbling
argument or proven time-memory tradeoff is claimed here. The linear k-size
credit is therefore a protocol choice, not a security theorem.

**A PoST block counts hashcash work.** Both pre-v1.1 and v1.1 chains cap consecutive PoST
blocks at `C = 3`, while PoST remains active. A PoST
block therefore carries the work a hashcash block would need in its place; the
cost and lane target of producing it are not independently proven by this
construction.

**Headers alone do not prove PoST work.** A PoST header can only be checked
with its coinbase transaction and proof. Before a full block is downloaded,
a peer can present PoST header chains that do not carry verified work.
Nodes limit consecutive PoST headers by `C = 3` before and after v1.1.
The node rejects invalid full blocks on
download. Light clients need the coinbase transaction and proof: 32 to 57 kB
for hashType 1, or 64 to 114 kB for hashType 2.

**Launch difficulty.** Both lanes start at Bitcoin's difficulty at the fork
block, about 6.2e23 expected hashes per hashcash block. The live main network
started with no assumption that Bitcoin's hash rate would follow. Section 7
doubles both targets for every day without a block. A simulation of
the hashcash lane with the model in `test/functional/test_framework/pocp.py`,
for a miner that starts an hour after the fork block, gave these medians over
15 runs using the launch fork block 979220 and nBits `0x1701f0a3`:

| Hash rate | First block after | About 72 blocks a day from |
| --- | --- | --- |
| 1e7 H/s (one CPU) | 38 days | day 47 |
| 2e14 H/s (one current ASIC) | 14 days | day 23 |
| 1e19 H/s (about 1 percent of Bitcoin) | 10 hours | day 7 |
| 9.65e20 H/s (all of Bitcoin) | minutes | at once |

The result is the median of 15 independent runs for each point. It is a
hashcash-lane model, not a storage-lane benchmark and not a live-chain result.

Nothing confirms on the chain before the first block. The first blocks carry
correspondingly little work, and the chain is only as costly to rewrite as the
hardware that mined it.

**Arrival of faster miners.** Before v1.1, section 7 tightens a lane by about
one percent per block mined ahead of schedule. At v1.1, a lane target may ease
or tighten by at most 16/15 or 15/16 per lane block, limiting rapid catch-up
subsidy. After D idle days, the lane schedule is D * 86400 / S = 72D lane
intervals behind. At D=14 days, that is 1008 lane intervals. A first entrant
can receive roughly that backlog of lane-block subsidy before the target catches
schedule, although the per-block cap limits how quickly it can tighten. At
3125 BTCE per block, the gross backlog is large before the 5 percent launch
share and fees are considered.

**Targets depend on reported time.** The easing in section 7 trusts block
timestamps within the limits Bitcoin already sets for them. Its effects are
listed there. Mining software that changes `nTime` without recomputing `nBits`
produces invalid blocks whenever a block is more than `G` late.

**The launch share is a permanent cost to miners.** Five percent of every
coinbase payout goes to one script. Whoever holds its key receives it for as
long as the chain runs, and losing the key burns the share: the rule cannot be
changed without a hard fork. A miner can avoid the part taken from fees by
being paid outside the coinbase.

**Replay protection covers signatures only.** See 9.2. It does not protect
outputs that are spendable without a signature, and it has not been reviewed.
Coins held at the fork block exist on both chains under the same keys; using
those keys with this software exposes them to this software's wallet code.

**Post-quantum outputs protect only what is sent to them.** Every output
carried over from Bitcoin, and every output at any other kind of address,
remains protected only by an elliptic curve key until its owner sends it to a
post-quantum address. Mining, block and transaction identifiers and Merkle
trees still rely on SHA-256. A quantum computer would give a quadratic
speed-up in the search for a hashcash block, and this specification does not
address that.

**The post-quantum rule is unreviewed.** SLH-DSA itself is a
standard and is used here unchanged. Its implementation in
`src/crypto/slhdsa.cpp` was written for this project. It reproduces all 66 of
NIST's test vectors for this parameter set (10 key generations, 28 signatures
and 28 verifications), and a second implementation in Python agrees with it
and with the node on signed transactions. No independent party has reviewed
the implementation, how it handles secrets in memory, or how the rule is
integrated into script validation. The New Field hashing (9.6.1) adds no
security: it is public, and the signature is exactly as strong as SLH-DSA with
or without it. The scheme is not known to rest on an NP-complete problem, and
no such claim is made.

The witness-version-2 32-byte SHA-256 public-key commitment is a BTCE-specific
format; it is not asserted to implement BIP 360 or to inherit its proofs,
policy, or interoperability. BIP 360 and any future consensus format must be
evaluated separately before compatibility is claimed.

The BTCE signature message is a 256-bit domain-separated digest of the
ordinary transaction signature hash and New Field recursion. FIPS 205
SLH-DSA-SHA2-256s still performs its own SHA-512/SHA-256 parameter-set
randomized hashing internally. This design does not claim that the 256-bit
digest alone constitutes a 512-bit collision or pre-hash mode.

**Post-quantum inputs are large.** Each one takes about 7,500 virtual bytes,
roughly 110 times the size of a witness version 0 input. A block therefore
has room for about 130 of them, and a transaction relayed by the reference
node for at most 13. Fees rise accordingly, and a wallet holding many small
post-quantum outputs is expensive to spend from.

**Benchmark status.** The reference GPU benchmark has been measured locally:
AMD gfx1150 achieved about 55.96 MH/s for hashcash and about 5.85 MH/s for
32 MiB PoST/verifiable-compute attempts in a 10-second run. The CPU/GPU
self-test agreed across hashcash, 16-round PoST and 32-round hashType 2 cases.
This is one implementation on one device; it is not a network or energy
comparison and does not prove storage lower bounds.

**Legacy post-quantum keys are derived from one of the wallet's private keys.**
It is only as secret as that key (9.6.2). The wallet never publishes the
matching public key, but it stores it in the wallet file, like all its public
keys, outside the file's encryption. Anyone with the file and a quantum
computer could compute the private keys, and from them the legacy post-quantum
keys, with or without the passphrase. Newly generated wallet keys use an
independent private derivation key instead; existing legacy addresses should
be migrated to them. The wallet file must therefore be kept private.

**An idle lane halves throughput.** If one lane has no miners, the other still
targets one block per `S`, so the chain produces blocks, and subsidy, at half
the intended rate. In v1.1, the consecutive-PoST cap remains active, while
hashcash and PoST mining continue in their own lanes.

**History.** This code base derives from Bitcoin Core as of March 2021. Its
validation of Bitcoin's chain was run once in full, in November 2026, up to
Bitcoin block 977552, from a Bitcoin Core 32.1 node's block files: the
resulting set of unspent outputs was identical to that node's. Signatures
below the assumed-valid block 966143 were not checked, as is Bitcoin Core's
default. The minimum chain work and the assumed-valid block are taken from
Bitcoin Core and were not recomputed.

The rehearsals then loaded and validated Bitcoin block 977552 and blocks
977553 through 977571 before the live node began network-assisted download.
The live node downloaded and validated Bitcoin's blocks 977572 through 979220
directly from Bitcoin nodes. This is continuous coverage: 977552 was the final
block in the first full block-file validation, 977553 through 977571 were
covered by the rehearsal and history loading, and 977572 onward was downloaded
by the live node.

**The history download leans on the Bitcoin network.** A new node takes about
900 GB of blocks from Bitcoin nodes (9.4) and gives that network nothing
back. Should Bitcoin nodes stop serving such clients, new nodes depend on
peers of their own network that kept the history, or on importing block
files. The download was tested against a simulated Bitcoin node and, on the
Bitcoin network, for the first 288,000 blocks and for the last blocks below a
fork block. The first live node also downloaded and validated Bitcoin's blocks
977572 through 979220 directly from Bitcoin nodes.

**The fork block can be orphaned.** If the fork block is Bitcoin's tip at
launch and Bitcoin then replaces it, Bitcoin Efficient keeps a block that
Bitcoin does not have. The chains still share everything below it.

## 14. Reference implementation and tests

| Part | Location |
| --- | --- |
| Datastore, commitment, proof | `src/pocp.h`, `src/pocp.cpp` |
| Difficulty, epochs, PoST target check | `src/pow.cpp` |
| Block and header rules, chain work | `src/validation.cpp`, `src/chain.cpp` |
| Parameters | `src/chainparams.cpp`, `src/consensus/params.h`, `src/btcelaunch.h` |
| Launch share | `src/validation.cpp`, `src/miner.cpp` |
| Signature hash | `src/script/interpreter.cpp`, `src/script/sign.cpp` |
| Post-quantum outputs (9.6) | `src/crypto/slhdsa.cpp` (SLH-DSA-SHA2-256s), `src/script/newfield.cpp` (New Field sequences and hashing), `src/script/interpreter.cpp`, `src/script/sign.cpp`, `src/quantumkey.cpp`; wallet in `src/wallet/scriptpubkeyman.cpp`; tested by `src/test/slhdsa_tests.cpp`, `src/test/quantum_tests.cpp` and `test/functional/feature_btce_quantum.py`, with a second implementation in `test/functional/test_framework/quantum.py` |
| Download of the shared history (9.4) | `src/net.cpp`, `src/net_processing.cpp`, tested by `test/functional/feature_btce_bitcoin_history.py` |
| GPU miner for both lanes | `contrib/btce/btce-miner.py`, tested by `test/functional/feature_btce_miner.py` |
| Stratum server for the hashcash lane | `contrib/btce/btce-stratum.py`, tested by `test/functional/feature_btce_stratum.py` |
| Reference miner (`generatetoaddress ... "post"`, `-postsize`) | `src/rpc/mining.cpp` |
| Independent implementation of this document | `test/functional/test_framework/pocp.py` |
| Unit tests and vectors | `src/test/pocp_tests.cpp`, `src/test/btce_tests.cpp` |
| Node tests | `test/functional/feature_btce_pocp.py`, `feature_btce_pocp_difficulty.py`, `feature_btce_replay_protection.py`, `feature_btce_live_networks.py`, `feature_btce_miner.py` |

The Python module shares no code with the node. The vectors in section 11 were
produced by it and are checked against the node, and the node accepts a block
mined by it.

The reference miner keeps the datastore and its Merkle tree in memory and is
limited to `k <= 26`. `getblocktemplate` returns a hashcash-lane template with
a `pocp` object giving the PoST lane's `nBits`, epoch seed and size limits,
`bitsmaxtime`, the latest block time for which both lanes' `nBits` hold, and
`timewindow`, the time window `W` in seconds (1 below `Hw`). Its
`coinbasevalue` is the whole payout, and the template's `btcecreator` object
gives the script and amount of 9.1 that the coinbase must pay out of it.

`contrib/btce/btce-miner.py` is a separate miner for both lanes that works
from `getblocktemplate` alone. It searches on an OpenCL device, normally a
GPU, and builds PoST datastores on the CPU.
