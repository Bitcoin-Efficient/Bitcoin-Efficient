#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Proof of Computation, implemented from doc/pocp-specification.md.

This module is written against the specification and shares no code with the
node, so that tests which compare the two check the specification itself.
Hashes are handled as raw 32-byte strings in the order SHA-256 produces them;
RPC results show block hashes byte-reversed.
"""
import hashlib

ALGO_HASHCASH = 0
ALGO_POST = 1
VERSION_ALGO_SHIFT = 8
VERSION_ALGO_MASK = 0xF << VERSION_ALGO_SHIFT

POST_HASH_TYPE_SHA256 = 1
POST_HASH_TYPE_VC = 2
POST_CHALLENGES = 16
POST_VC_CHALLENGES = 32
POST_WINDOW = 1 << 20
POST_COMMITMENT_MAGIC = b'PoST'
POST_COMMITMENT_PAYLOAD_SIZE = 70


def sha256(data):
    return hashlib.sha256(data).digest()


def tagged_hash(tag, data):
    tag_hash = sha256(tag.encode())
    return sha256(tag_hash + tag_hash + data)


def btce_sighash(sighash):
    """Message a signature commits to in blocks above the fork height (replay protection)."""
    return tagged_hash("BTCE/sighash", sighash)


def creator_share(coinbase_value, percent=5):
    """Part of a coinbase's total output value that must go to the creator script."""
    return coinbase_value * percent // 100


def version_algo(version):
    return (version & VERSION_ALGO_MASK) >> VERSION_ALGO_SHIFT


def version_with_algo(version, algo):
    return (version & ~VERSION_ALGO_MASK) | (algo << VERSION_ALGO_SHIFT)


def target_from_compact(bits):
    size = bits >> 24
    mantissa = bits & 0x007fffff
    if size <= 3:
        return mantissa >> (8 * (3 - size))
    return mantissa << (8 * (size - 3))


def compact_from_target(target):
    size = (target.bit_length() + 7) // 8
    if size <= 3:
        mantissa = target << (8 * (3 - size))
    else:
        mantissa = target >> (8 * (size - 3))
    if mantissa & 0x00800000:
        mantissa >>= 8
        size += 1
    return mantissa | (size << 24)


# Section 6.4: datastore commitment

def post_commitment_script(hash_type, size_log2, key, root):
    payload = POST_COMMITMENT_MAGIC + bytes([hash_type, size_log2]) + key + root
    assert len(payload) == POST_COMMITMENT_PAYLOAD_SIZE
    return bytes([0x6a, len(payload)]) + payload


def parse_post_commitment(script):
    if len(script) != 2 + POST_COMMITMENT_PAYLOAD_SIZE or script[0] != 0x6a or script[1] != POST_COMMITMENT_PAYLOAD_SIZE:
        return None
    if script[2:6] != POST_COMMITMENT_MAGIC:
        return None
    return {'hash_type': script[6], 'size_log2': script[7], 'key': bytes(script[8:40]), 'root': bytes(script[40:72])}


def find_post_commitment(output_scripts):
    for script in reversed(output_scripts):
        commitment = parse_post_commitment(bytes(script))
        if commitment is not None:
            return commitment
    return None


# Sections 6.1-6.3: epoch seed and datastore

def post_seed_height(height, fork_height, epoch_length, seed_lag):
    assert height > fork_height
    epoch = (height - fork_height - 1) // epoch_length
    if epoch == 0:
        return fork_height
    return fork_height + epoch * epoch_length - seed_lag


def post_seed(epoch_seed, key, hash_type, size_log2):
    return tagged_hash("BTCE/PoST/seed", epoch_seed + key + bytes([hash_type, size_log2]))


def post_entry(seed, index, prev, ref):
    return tagged_hash("BTCE/PoST/entry", seed + index.to_bytes(8, 'little') + prev + ref)


def post_ref_index(index, prev):
    assert index >= 1
    lower = index - POST_WINDOW if index > POST_WINDOW else 0
    return lower + int.from_bytes(prev[:8], 'little') % (index - lower)


def post_node(left, right):
    return tagged_hash("BTCE/PoST/node", left + right)


def build_datastore(seed, size_log2):
    """Return the Merkle levels; levels[0] are the entries, levels[-1][0] is the root."""
    zero = bytes(32)
    entries = [post_entry(seed, 0, zero, zero)]
    for i in range(1, 1 << size_log2):
        entries.append(post_entry(seed, i, entries[i - 1], entries[post_ref_index(i, entries[i - 1])]))
    levels = [entries]
    while len(levels[-1]) > 1:
        below = levels[-1]
        levels.append([post_node(below[i], below[i + 1]) for i in range(0, len(below), 2)])
    return levels


# Sections 6.5-6.7: attempt digest and proof

def post_challenge(header_hash, root):
    return tagged_hash("BTCE/PoST/challenge", header_hash + root)


def post_challenge_index(digest, size_log2):
    return int.from_bytes(digest[:8], 'little') & ((1 << size_log2) - 1)


def post_mix(digest, entry):
    return tagged_hash("BTCE/PoST/mix", digest + entry)


def post_digest(levels, header_hash, hash_type=POST_HASH_TYPE_SHA256):
    size_log2 = len(levels) - 1
    digest = post_challenge(header_hash, levels[-1][0])
    challenges = POST_VC_CHALLENGES if hash_type == POST_HASH_TYPE_VC else POST_CHALLENGES
    for _ in range(challenges):
        digest = post_mix(digest, levels[0][post_challenge_index(digest, size_log2)])
    return digest


def post_prove(levels, header_hash, hash_type=POST_HASH_TYPE_SHA256):
    size_log2 = len(levels) - 1

    def opening(index):
        return levels[0][index] + b''.join(levels[level][(index >> level) ^ 1] for level in range(size_log2))

    proof = b''
    digest = post_challenge(header_hash, levels[-1][0])
    challenges = POST_VC_CHALLENGES if hash_type == POST_HASH_TYPE_VC else POST_CHALLENGES
    for _ in range(challenges):
        index = post_challenge_index(digest, size_log2)
        proof += opening(index)
        if index > 0:
            proof += opening(index - 1)
            proof += opening(post_ref_index(index, levels[0][index - 1]))
        digest = post_mix(digest, levels[0][index])
    return proof


def post_verify(header_hash, seed, root, size_log2, proof, hash_type=POST_HASH_TYPE_SHA256):
    """Return the attempt digest, or None if the proof is not valid for the root."""
    opening_size = 32 * (1 + size_log2)
    pos = 0

    def opening(index):
        nonlocal pos
        if len(proof) - pos < opening_size:
            return None
        entry = proof[pos:pos + 32]
        node = entry
        for level in range(size_log2):
            sibling = proof[pos + 32 * (level + 1):pos + 32 * (level + 2)]
            node = post_node(sibling, node) if (index >> level) & 1 else post_node(node, sibling)
        pos += opening_size
        return entry if node == root else None

    digest = post_challenge(header_hash, root)
    challenges = POST_VC_CHALLENGES if hash_type == POST_HASH_TYPE_VC else POST_CHALLENGES
    for _ in range(challenges):
        index = post_challenge_index(digest, size_log2)
        entry = opening(index)
        if entry is None:
            return None
        prev = ref = bytes(32)
        if index > 0:
            prev = opening(index - 1)
            if prev is None:
                return None
            ref = opening(post_ref_index(index, prev))
            if ref is None:
                return None
        if entry != post_entry(seed, index, prev, ref):
            return None
        digest = post_mix(digest, entry)
    return digest if pos == len(proof) else None


def check_post_work(digest, size_log2, min_size_log2, max_size_log2, bits, limit):
    target = target_from_compact(bits)
    if target == 0 or target > limit:
        return False
    if size_log2 < min_size_log2 or size_log2 > max_size_log2:
        return False
    return int.from_bytes(digest, 'little') >> (size_log2 - min_size_log2) <= target


# Section 7: difficulty

def pocp_bits(initial_bits, limit, time_delta, lane_blocks, lane_spacing, half_life):
    target = target_from_compact(initial_bits)
    if target.bit_length() > 239:
        return compact_from_target(target)

    numerator = (time_delta - lane_spacing * lane_blocks) * 65536
    exponent = abs(numerator) // half_life
    if numerator < 0:
        exponent = -exponent
    shifts = exponent >> 16
    frac = exponent & 0xffff
    factor = 65536 + ((195766423245049 * frac + 971821376 * frac ** 2 + 5127 * frac ** 3 + (1 << 47)) >> 48)

    target *= factor
    shifts -= 16
    if shifts <= 0:
        target >>= -shifts
    elif shifts >= 256 or (target << shifts) >= (1 << 256):
        target = limit
    else:
        target <<= shifts

    if target == 0:
        target = 1
    elif target > limit:
        target = limit
    return compact_from_target(target)


def pocp_window_time(block_time, window):
    """The block time the schedule sees: the start of its window, or the time itself without windows."""
    if window <= 1:
        return block_time
    return block_time - block_time % window


def pocp_schedule_time(parent_time, block_time, grace, window=0):
    """Time a block is scheduled by: its parent's, or its own once it is late."""
    return max(parent_time, pocp_window_time(block_time, window) - grace)


def pocp_bits_max_time(parent_time, block_time, grace, window=0):
    """Latest block time that needs the same nBits as block_time."""
    latest = max(parent_time + grace, block_time)
    if window <= 1:
        return latest
    return pocp_window_time(latest, window) + window - 1


def pocp_lane_bits(initial_bits, limit, fork_time, parent_time, block_time, lane_blocks, lane_spacing, half_life, grace, window=0):
    """nBits of a block, given the number of earlier blocks of its lane above the fork height."""
    time_delta = pocp_schedule_time(parent_time, block_time, grace, window) - fork_time
    return pocp_bits(initial_bits, limit, time_delta, lane_blocks, lane_spacing, half_life)
