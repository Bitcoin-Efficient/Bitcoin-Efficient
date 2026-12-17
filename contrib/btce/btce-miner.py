#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Bitcoin Efficient miner for both Proof of Computation lanes, on a GPU or CPU.

The miner takes block templates from a Bitcoin Efficient node over RPC
(getblocktemplate), searches for a block in the hashcash lane or the PoST
lane, and submits it (submitblock). The search runs on an OpenCL device,
normally a GPU, or in plain Python on the CPU, which is slow and meant for
testing. Every result from an OpenCL device is recomputed on the CPU before
it is submitted.

GPU mining needs the Python packages pyopencl and numpy and an OpenCL driver.
The rules implemented here are those of doc/pocp-specification.md.

Examples:
  btce-miner.py --list-devices
  btce-miner.py --selftest
  btce-miner.py --benchmark 10 --lane post --post-size 22
  btce-miner.py --rpccookiefile ~/.bitcoin-efficient/.cookie --address btce1q... --lane hashcash
"""
import argparse
import base64
import hashlib
import http.client
import json
import os
import struct
import sys
import time
import urllib.parse

ALGO_HASHCASH = 0
ALGO_POST = 1
VERSION_ALGO_MASK = 0xF << 8
VERSION_POCP_V11_MASK = 1 << 29
POST_HASH_TYPE_SHA256 = 1
POST_HASH_TYPE_VC = 2
POST_CHALLENGES = 16
POST_VC_CHALLENGES = 32
POST_WINDOW = 1 << 20
MAX_FOUND = 63
UINT256_MAX = (1 << 256) - 1


class MinerError(Exception):
    pass


# Hashing

SHA256_K = [
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2]
SHA256_IV = [0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19]


def sha256(data):
    return hashlib.sha256(data).digest()


def sha256d(data):
    return sha256(sha256(data))


def sha256_midstate(block):
    """SHA-256 state after one 64-byte block, as eight words. hashlib does not expose it."""
    assert len(block) == 64
    w = list(struct.unpack(">16I", block))
    for i in range(16, 64):
        s0 = ((w[i - 15] >> 7) | (w[i - 15] << 25)) ^ ((w[i - 15] >> 18) | (w[i - 15] << 14)) ^ (w[i - 15] >> 3)
        s1 = ((w[i - 2] >> 17) | (w[i - 2] << 15)) ^ ((w[i - 2] >> 19) | (w[i - 2] << 13)) ^ (w[i - 2] >> 10)
        w.append((w[i - 16] + s0 + w[i - 7] + s1) & 0xffffffff)
    a, b, c, d, e, f, g, h = SHA256_IV
    for i in range(64):
        s1 = ((e >> 6) | (e << 26)) ^ ((e >> 11) | (e << 21)) ^ ((e >> 25) | (e << 7))
        t1 = (h + s1 + ((e & f) ^ (~e & g)) + SHA256_K[i] + w[i]) & 0xffffffff
        s0 = ((a >> 2) | (a << 30)) ^ ((a >> 13) | (a << 19)) ^ ((a >> 22) | (a << 10))
        t2 = (s0 + ((a & b) ^ (a & c) ^ (b & c))) & 0xffffffff
        a, b, c, d, e, f, g, h = (t1 + t2) & 0xffffffff, a, b, c, (d + t1) & 0xffffffff, e, f, g
    return [(x + y) & 0xffffffff for x, y in zip(SHA256_IV, (a, b, c, d, e, f, g, h))]


class Tagged:
    """SHA256(SHA256(tag) || SHA256(tag) || data), with the tag part hashed once."""
    def __init__(self, tag):
        tag_hash = sha256(tag.encode())
        self.start = hashlib.sha256(tag_hash + tag_hash)
        self.midstate = sha256_midstate(tag_hash + tag_hash)

    def __call__(self, data):
        h = self.start.copy()
        h.update(data)
        return h.digest()


POST_SEED = Tagged("BTCE/PoST/seed")
POST_ENTRY = Tagged("BTCE/PoST/entry")
POST_NODE = Tagged("BTCE/PoST/node")
POST_CHALLENGE = Tagged("BTCE/PoST/challenge")
POST_MIX = Tagged("BTCE/PoST/mix")


def target_from_compact(bits):
    size = bits >> 24
    mantissa = bits & 0x007fffff
    if bits & 0x00800000:
        return 0
    return mantissa >> (8 * (3 - size)) if size <= 3 else mantissa << (8 * (size - 3))


def difficulty(target):
    return (0xffff << 208) / target if target else float("inf")


# PoST datastore (specification, section 6)

class Datastore:
    """Entries and Merkle tree of a PoST datastore. levels[0] holds the entries."""
    def __init__(self, seed, size_log2, progress=None, hash_type=POST_HASH_TYPE_SHA256):
        self.seed = seed
        self.size_log2 = size_log2
        self.hash_type = hash_type
        count = 1 << size_log2
        entries = bytearray(32 * count)
        entry = POST_ENTRY.start.copy()
        entry.update(seed + bytes(8) + bytes(64))
        entries[0:32] = entry.digest()
        start = POST_ENTRY.start
        for i in range(1, count):
            prev = entries[32 * i - 32:32 * i]
            lower = i - POST_WINDOW if i > POST_WINDOW else 0
            ref = lower + int.from_bytes(prev[:8], "little") % (i - lower)
            h = start.copy()
            h.update(seed + i.to_bytes(8, "little") + prev + entries[32 * ref:32 * ref + 32])
            entries[32 * i:32 * i + 32] = h.digest()
            if progress and not i & 0xfffff:
                progress("datastore", i, count)
        self.levels = [entries]
        node = POST_NODE.start
        while len(self.levels[-1]) > 32:
            below = self.levels[-1]
            level = bytearray(len(below) // 2)
            for i in range(0, len(below), 64):
                h = node.copy()
                h.update(below[i:i + 64])
                level[i // 2:i // 2 + 32] = h.digest()
            self.levels.append(level)
        self.root = bytes(self.levels[-1])

    def entry(self, index):
        return bytes(self.levels[0][32 * index:32 * index + 32])

    def digest(self, header_hash):
        mask = (1 << self.size_log2) - 1
        digest = POST_CHALLENGE(header_hash + self.root)
        challenges = POST_VC_CHALLENGES if self.hash_type == POST_HASH_TYPE_VC else POST_CHALLENGES
        for _ in range(challenges):
            digest = POST_MIX(digest + self.entry(int.from_bytes(digest[:8], "little") & mask))
        return digest

    def opening(self, index):
        return self.entry(index) + b"".join(
            bytes(self.levels[level][32 * ((index >> level) ^ 1):32 * ((index >> level) ^ 1) + 32]) for level in range(self.size_log2))

    def prove(self, header_hash):
        mask = (1 << self.size_log2) - 1
        proof = b""
        digest = POST_CHALLENGE(header_hash + self.root)
        challenges = POST_VC_CHALLENGES if self.hash_type == POST_HASH_TYPE_VC else POST_CHALLENGES
        for _ in range(challenges):
            index = int.from_bytes(digest[:8], "little") & mask
            proof += self.opening(index)
            if index > 0:
                prev = self.entry(index - 1)
                lower = index - POST_WINDOW if index > POST_WINDOW else 0
                proof += self.opening(index - 1)
                proof += self.opening(lower + int.from_bytes(prev[:8], "little") % (index - lower))
            digest = POST_MIX(digest + self.entry(index))
        return proof


def post_seed(epoch_seed, key, size_log2, hash_type=POST_HASH_TYPE_SHA256):
    return POST_SEED(epoch_seed + key + bytes([hash_type, size_log2]))


def post_commitment_script(size_log2, key, root, hash_type=POST_HASH_TYPE_SHA256):
    payload = b"PoST" + bytes([hash_type, size_log2]) + key + root
    return bytes([0x6a, len(payload)]) + payload


def post_effective_target(target, shift):
    """Largest digest that satisfies `digest >> shift <= target`."""
    return min(UINT256_MAX, ((target + 1) << shift) - 1)


# Search engines. A job is a dict with the 80-byte header (nonce field ignored),
# the target a result must not exceed, and for PoST the datastore.

class CpuEngine:
    name = "CPU (Python)"
    default_batch = {ALGO_HASHCASH: 1 << 14, ALGO_POST: 1 << 9}
    max_batch = {ALGO_HASHCASH: 1 << 16, ALGO_POST: 1 << 11}

    def prepare(self, job):
        pass

    def search(self, job, first_nonce, count):
        base = hashlib.sha256(job["header"][:76])
        target = job["target"]
        datastore = job.get("datastore")
        found = []
        for nonce in range(first_nonce, min(first_nonce + count, 1 << 32)):
            h = base.copy()
            h.update(struct.pack("<I", nonce))
            result = sha256(h.digest())
            if datastore is not None:
                result = datastore.digest(result)
            if int.from_bytes(result, "little") <= target:
                found.append(nonce)
        return found


OPENCL_SOURCE = r"""
#define ROTR(x, n) rotate((uint)(x), (uint)(32 - (n)))
#define BSWAP(x) ((((x) & 0xffU) << 24) | (((x) & 0xff00U) << 8) | (((x) >> 8) & 0xff00U) | ((x) >> 24))
#define MAX_FOUND 63U

__constant uint K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

void init(uint *s)
{
    s[0] = 0x6a09e667; s[1] = 0xbb67ae85; s[2] = 0x3c6ef372; s[3] = 0xa54ff53a;
    s[4] = 0x510e527f; s[5] = 0x9b05688c; s[6] = 0x1f83d9ab; s[7] = 0x5be0cd19;
}

/* One SHA-256 compression. The block is consumed. */
void compress(uint *s, uint *w)
{
    uint a = s[0], b = s[1], c = s[2], d = s[3], e = s[4], f = s[5], g = s[6], h = s[7];
    for (int i = 0; i < 64; ++i) {
        if (i >= 16) {
            const uint w15 = w[(i + 1) & 15], w2 = w[(i + 14) & 15];
            w[i & 15] += (ROTR(w15, 7) ^ ROTR(w15, 18) ^ (w15 >> 3)) + w[(i + 9) & 15] + (ROTR(w2, 17) ^ ROTR(w2, 19) ^ (w2 >> 10));
        }
        const uint t1 = h + (ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25)) + (g ^ (e & (f ^ g))) + K[i] + w[i & 15];
        const uint t2 = (ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22)) + ((a & b) | (c & (a | b)));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s[0] += a; s[1] += b; s[2] += c; s[3] += d; s[4] += e; s[5] += f; s[6] += g; s[7] += h;
}

/* The final block of a message of `bits` bits that ended on a block boundary. */
void compress_padding(uint *s, uint bits)
{
    uint w[16];
    w[0] = 0x80000000;
    for (int i = 1; i < 15; ++i) w[i] = 0;
    w[15] = bits;
    compress(s, w);
}

/* SHA-256 of the 32 bytes held in s, into s. */
void hash32(uint *s)
{
    uint w[16];
    for (int i = 0; i < 8; ++i) w[i] = s[i];
    w[8] = 0x80000000;
    for (int i = 9; i < 15; ++i) w[i] = 0;
    w[15] = 256;
    init(s);
    compress(s, w);
}

/* Whether the hash, read as a little-endian number, is at most the target (eight limbs, least significant first). */
int meets(const uint *s, __global const uint *target)
{
    for (int i = 7; i >= 0; --i) {
        const uint v = BSWAP(s[i]);
        if (v < target[i]) return 1;
        if (v > target[i]) return 0;
    }
    return 1;
}

void report(volatile __global uint *out, uint nonce)
{
    const uint slot = atomic_inc(out);
    if (slot < MAX_FOUND) out[1 + slot] = nonce;
}

/* p: [0..7] state after the first 64 header bytes, [8..10] header words 16..18, [11..18] target, [19] first nonce */
__kernel void search_hashcash(__global const uint *p, __global uint *out)
{
    const uint nonce = p[19] + (uint)get_global_id(0);
    uint s[8], w[16];
    for (int i = 0; i < 8; ++i) s[i] = p[i];
    w[0] = p[8]; w[1] = p[9]; w[2] = p[10]; w[3] = BSWAP(nonce);
    w[4] = 0x80000000;
    for (int i = 5; i < 15; ++i) w[i] = 0;
    w[15] = 640;
    compress(s, w);
    hash32(s);
    if (meets(s, p + 11)) report(out, nonce);
}

/* p: [0..7] state after the first 64 header bytes, [8..10] header words 16..18, [11..18] effective target,
 *    [19] first nonce, [20..21] index mask, [22..29] root, [30..37] challenge tag state, [38..45] mix tag state
 * [46] verifiable-compute round count. ds: datastore entries, eight big-endian words each */
__kernel void search_post(__global const uint *p, __global const uint *ds, __global uint *out)
{
    const uint nonce = p[19] + (uint)get_global_id(0);
    uint s[8], d[8], w[16];
    for (int i = 0; i < 8; ++i) s[i] = p[i];
    w[0] = p[8]; w[1] = p[9]; w[2] = p[10]; w[3] = BSWAP(nonce);
    w[4] = 0x80000000;
    for (int i = 5; i < 15; ++i) w[i] = 0;
    w[15] = 640;
    compress(s, w);
    hash32(s);

    for (int i = 0; i < 8; ++i) { d[i] = p[30 + i]; w[i] = s[i]; w[8 + i] = p[22 + i]; }
    compress(d, w);
    compress_padding(d, 1024);

    const ulong mask = ((ulong)p[21] << 32) | p[20];
    for (int round = 0; round < (int)p[46]; ++round) {
        const ulong index = ((((ulong)BSWAP(d[1])) << 32) | BSWAP(d[0])) & mask;
        for (int i = 0; i < 8; ++i) { s[i] = p[38 + i]; w[i] = d[i]; w[8 + i] = ds[index * 8 + i]; }
        compress(s, w);
        compress_padding(s, 1024);
        for (int i = 0; i < 8; ++i) d[i] = s[i];
    }
    if (meets(d, p + 11)) report(out, nonce);
}
"""


def list_opencl_devices():
    try:
        import pyopencl as cl
    except ImportError:
        raise MinerError("GPU mining needs the Python packages pyopencl and numpy (pip install pyopencl numpy).")
    devices = []
    try:
        for platform in cl.get_platforms():
            for device in platform.get_devices():
                devices.append((platform, device))
    except cl.Error as e:
        raise MinerError("No OpenCL driver could be loaded: {}".format(e))
    return devices


class OpenCLEngine:
    # Small first calls, so that a slow device is not kept busy for long; the miner then adapts.
    default_batch = {ALGO_HASHCASH: 1 << 14, ALGO_POST: 1 << 10}
    max_batch = {ALGO_HASHCASH: 1 << 28, ALGO_POST: 1 << 24}

    def __init__(self, index=None):
        import numpy
        import pyopencl as cl
        self.np, self.cl = numpy, cl
        devices = list_opencl_devices()
        if not devices:
            raise MinerError("No OpenCL device found.")
        if index is None:
            # Prefer a GPU.
            index = next((i for i, (_, d) in enumerate(devices) if d.type & cl.device_type.GPU), 0)
        if not 0 <= index < len(devices):
            raise MinerError("There is no OpenCL device {}. See --list-devices.".format(index))
        platform, self.device = devices[index]
        self.name = "{} ({})".format(self.device.name.strip(), platform.name.strip())
        self.is_gpu = bool(self.device.type & cl.device_type.GPU)
        self.context = cl.Context([self.device])
        self.queue = cl.CommandQueue(self.context)
        try:
            program = cl.Program(self.context, OPENCL_SOURCE).build()
            self.kernel_hashcash = cl.Kernel(program, "search_hashcash")
            self.kernel_post = cl.Kernel(program, "search_post")
        except cl.Error as e:
            raise MinerError("The OpenCL driver of {} could not compile the miner: {}".format(self.name, " ".join(str(e).split())[:400]))
        flags = cl.mem_flags
        self.params = numpy.zeros(47, dtype=numpy.uint32)
        self.params_buffer = cl.Buffer(self.context, flags.READ_ONLY, self.params.nbytes)
        self.out = numpy.zeros(1 + MAX_FOUND, dtype=numpy.uint32)
        self.out_buffer = cl.Buffer(self.context, flags.READ_WRITE, self.out.nbytes)
        self.datastore = None
        self.datastore_buffer = None

    def prepare(self, job):
        """Upload the job's datastore to the device, once."""
        datastore = job.get("datastore")
        if datastore is None or datastore is self.datastore:
            return
        np, cl = self.np, self.cl
        size = len(datastore.levels[0])
        if size > self.device.max_mem_alloc_size:
            raise MinerError("A datastore of {} MiB does not fit this device, which allows {} MiB in one buffer. Use a smaller --post-size.".format(
                size >> 20, self.device.max_mem_alloc_size >> 20))
        words = np.frombuffer(datastore.levels[0], dtype=">u4").astype(np.uint32)
        self.datastore_buffer = None
        self.datastore_buffer = cl.Buffer(self.context, cl.mem_flags.READ_ONLY | cl.mem_flags.COPY_HOST_PTR, hostbuf=words)
        self.datastore = datastore

    def search(self, job, first_nonce, count):
        np, cl = self.np, self.cl
        header = job["header"]
        p = self.params
        p[0:8] = sha256_midstate(header[:64])
        p[8:11] = struct.unpack(">3I", header[64:76])
        target = job["target"]
        p[11:19] = [(target >> (32 * i)) & 0xffffffff for i in range(8)]
        p[19] = first_nonce
        count = min(count, (1 << 32) - first_nonce)
        datastore = job.get("datastore")
        if datastore is not None:
            self.prepare(job)
            mask = (1 << datastore.size_log2) - 1
            p[20], p[21] = mask & 0xffffffff, mask >> 32
            p[22:30] = struct.unpack(">8I", datastore.root)
            p[30:38] = POST_CHALLENGE.midstate
            p[38:46] = POST_MIX.midstate
            p[46] = POST_VC_CHALLENGES if datastore.hash_type == POST_HASH_TYPE_VC else POST_CHALLENGES
        self.out[0] = 0
        cl.enqueue_copy(self.queue, self.params_buffer, p)
        cl.enqueue_copy(self.queue, self.out_buffer, self.out)
        if datastore is not None:
            self.kernel_post.set_args(self.params_buffer, self.datastore_buffer, self.out_buffer)
            cl.enqueue_nd_range_kernel(self.queue, self.kernel_post, (count,), None)
        else:
            self.kernel_hashcash.set_args(self.params_buffer, self.out_buffer)
            cl.enqueue_nd_range_kernel(self.queue, self.kernel_hashcash, (count,), None)
        cl.enqueue_copy(self.queue, self.out, self.out_buffer)
        self.queue.finish()
        return sorted(int(n) for n in self.out[1:1 + min(int(self.out[0]), MAX_FOUND)])


def check_result(job, nonce):
    """Recompute a result on the CPU."""
    result = sha256d(job["header"][:76] + struct.pack("<I", nonce))
    if job.get("datastore") is not None:
        result = job["datastore"].digest(result)
    return int.from_bytes(result, "little") <= job["target"]


# Blocks

def compact_size(n):
    if n < 253:
        return bytes([n])
    if n <= 0xffff:
        return b"\xfd" + struct.pack("<H", n)
    if n <= 0xffffffff:
        return b"\xfe" + struct.pack("<I", n)
    return b"\xff" + struct.pack("<Q", n)


def script_number(n):
    """How CScript serializes a non-negative integer, as the height in a coinbase must be."""
    if n == 0:
        return b"\x00"
    if n <= 16:
        return bytes([0x50 + n])
    data = b""
    while n:
        data += bytes([n & 0xff])
        n >>= 8
    if data[-1] & 0x80:
        data += b"\x00"
    return bytes([len(data)]) + data


def merkle_root(hashes):
    hashes = list(hashes)
    while len(hashes) > 1:
        if len(hashes) & 1:
            hashes.append(hashes[-1])
        hashes = [sha256d(hashes[i] + hashes[i + 1]) for i in range(0, len(hashes), 2)]
    return hashes[0]


class Work:
    """A block under construction from one template."""
    def __init__(self, template, lane, payout_script, extranonce_prefix):
        self.template = template
        self.lane = lane
        self.height = template["height"]
        self.previous = template["previousblockhash"]
        self.time = template["curtime"]
        pocp = template.get("pocp")
        if lane == ALGO_POST and pocp is None:
            raise MinerError("PoST blocks are only valid above the fork block; the next block is at height {}.".format(self.height))
        self.bits = int(pocp["postbits"] if lane == ALGO_POST else template["bits"], 16)
        self.target = target_from_compact(self.bits)
        self.version = (template["version"] & ~VERSION_ALGO_MASK) | (lane << 8 if pocp is not None else 0)
        if pocp is not None and pocp.get("pocpv11"):
            self.version |= VERSION_POCP_V11_MASK
        self.payout_script = payout_script
        self.extranonce_prefix = extranonce_prefix
        self.extranonce = 0
        self.txids = [bytes.fromhex(tx["txid"])[::-1] for tx in template["transactions"]]
        # Blocks carry witness data only where segwit is in force, which it is everywhere above the fork block.
        self.segwit = any(rule.lstrip("!") == "segwit" for rule in template.get("rules", []))
        self.post_commitment = None
        self.datastore = None

    def outputs(self):
        value = self.template["coinbasevalue"]
        creator = self.template.get("btcecreator")
        outputs = []
        if creator:
            # The creator share is part of the payout, not an addition to it.
            value -= creator["value"]
            outputs.append((creator["value"], bytes.fromhex(creator["script"])))
        outputs.insert(0, (value, self.payout_script))
        commitment = self.template.get("default_witness_commitment")
        if commitment and self.segwit:
            outputs.append((0, bytes.fromhex(commitment)))
        if self.post_commitment:
            outputs.append((0, self.post_commitment))
        return outputs

    def coinbase(self, witness=None):
        script_sig = script_number(self.height) + bytes([len(self.extranonce_prefix) + 4]) + self.extranonce_prefix + struct.pack("<I", self.extranonce)
        tx = struct.pack("<i", 2)
        if witness is not None:
            tx += b"\x00\x01"
        tx += b"\x01" + bytes(32) + b"\xff\xff\xff\xff" + compact_size(len(script_sig)) + script_sig + b"\xff\xff\xff\xff"
        outputs = self.outputs()
        tx += compact_size(len(outputs))
        for value, script in outputs:
            tx += struct.pack("<q", value) + compact_size(len(script)) + script
        if witness is not None:
            tx += compact_size(len(witness)) + b"".join(compact_size(len(item)) + item for item in witness)
        return tx + struct.pack("<I", 0)

    def header(self, nonce=0):
        root = merkle_root([sha256d(self.coinbase())] + self.txids)
        return struct.pack("<i", self.version) + bytes.fromhex(self.previous)[::-1] + root + struct.pack("<III", self.time, self.bits, nonce)

    def job(self):
        job = {"header": self.header(), "target": self.target}
        if self.lane == ALGO_POST:
            shift = self.datastore.size_log2 - self.template["pocp"]["postminsize"]
            job["target"] = post_effective_target(self.target, shift)
            job["datastore"] = self.datastore
        return job

    def block(self, nonce):
        header = self.header(nonce)
        witness = None
        if self.segwit and self.template.get("default_witness_commitment"):
            # The witness reserved value, and for a PoST block its proof.
            witness = [bytes(32)]
            if self.lane == ALGO_POST:
                witness.append(self.datastore.prove(sha256d(header)))
        block = header + compact_size(1 + len(self.txids)) + self.coinbase(witness)
        return block + b"".join(bytes.fromhex(tx["data"]) for tx in self.template["transactions"])


# Node

class RpcError(Exception):
    def __init__(self, code, message):
        super().__init__("{} ({})".format(message, code))
        self.code = code
        self.message = message


class Rpc:
    def __init__(self, url, user=None, password=None, cookie_file=None):
        parts = urllib.parse.urlsplit(url)
        if parts.scheme != "http" or not parts.hostname:
            raise MinerError("The RPC URL must look like http://host:port.")
        self.host, self.port, self.path = parts.hostname, parts.port or 8632, parts.path or "/"
        self.user, self.password, self.cookie_file = user or parts.username, password or parts.password, cookie_file
        self.connection = None
        self.count = 0

    def authorization(self):
        if self.cookie_file:
            try:
                with open(os.path.expanduser(self.cookie_file), encoding="utf8") as f:
                    credentials = f.read().strip()
            except OSError as e:
                raise MinerError("Cannot read the RPC cookie file: {}".format(e))
        elif self.user is not None and self.password is not None:
            credentials = "{}:{}".format(self.user, self.password)
        else:
            raise MinerError("Give --rpccookiefile, or --rpcuser and --rpcpassword.")
        return "Basic " + base64.b64encode(credentials.encode()).decode()

    def __call__(self, method, *params):
        self.count += 1
        body = json.dumps({"jsonrpc": "1.0", "id": self.count, "method": method, "params": list(params)})
        headers = {"Authorization": self.authorization(), "Content-Type": "application/json"}
        for attempt in range(2):
            try:
                if self.connection is None:
                    self.connection = http.client.HTTPConnection(self.host, self.port, timeout=120)
                self.connection.request("POST", self.path, body, headers)
                response = self.connection.getresponse()
                data = response.read()
                break
            except (OSError, http.client.HTTPException) as e:
                self.connection = None
                if attempt:
                    raise MinerError("Cannot reach the node at {}:{}: {}".format(self.host, self.port, e))
        if response.status == 401:
            raise MinerError("The node refused the RPC credentials.")
        try:
            reply = json.loads(data)
        except ValueError:
            raise MinerError("Unexpected reply from the node (HTTP {}).".format(response.status))
        if reply.get("error"):
            raise RpcError(reply["error"].get("code"), reply["error"].get("message"))
        return reply["result"]


def format_rate(rate):
    for unit in ("H/s", "kH/s", "MH/s", "GH/s", "TH/s"):
        if rate < 1000 or unit == "TH/s":
            return "{:.2f} {}".format(rate, unit)
        rate /= 1000


def log(message):
    print("{} {}".format(time.strftime("%H:%M:%S"), message), flush=True)


def progress(what, done, total):
    log("building {}: {:.0f}%".format(what, 100.0 * done / total))


class Miner:
    def __init__(self, rpc, engine, lane, payout_script, post_size, refresh, batch):
        self.rpc, self.engine, self.lane, self.payout_script = rpc, engine, lane, payout_script
        self.post_size, self.refresh = post_size, refresh
        self.batch = batch or engine.default_batch[lane]
        self.fixed_batch = bool(batch)
        self.datastore = None
        self.datastore_key = None
        self.extranonce_prefix = os.urandom(4)
        self.attempts = 0
        self.mined = []
        self.rejected = 0

    def datastore_for(self, template):
        pocp = template["pocp"]
        size = self.post_size or pocp["postminsize"]
        hash_type = pocp.get("posthashtype", POST_HASH_TYPE_SHA256)
        if not pocp["postminsize"] <= size <= pocp["postmaxsize"]:
            raise MinerError("--post-size must be between {} and {} on this network.".format(pocp["postminsize"], pocp["postmaxsize"]))
        key = sha256(self.payout_script)
        identity = (pocp["postepochseed"], key, size, hash_type)
        if identity != self.datastore_key:
            lane_name = "verifiable-compute" if hash_type == POST_HASH_TYPE_VC else "PoST"
            log("building a {} datastore of 2^{} entries ({} MiB) for epoch seed {}...".format(lane_name, size, max(1, (32 << size) >> 20), pocp["postepochseed"][:16]))
            started = time.time()
            self.datastore = Datastore(post_seed(bytes.fromhex(pocp["postepochseed"])[::-1], key, size, hash_type), size, progress, hash_type)
            self.datastore.key = key
            self.datastore_key = identity
            log("datastore built in {:.1f} s".format(time.time() - started))
        return self.datastore

    def template(self):
        while True:
            try:
                return self.rpc("getblocktemplate", {"rules": ["segwit"]})
            except RpcError as e:
                # -9: not connected, -10: still synchronising
                if e.code not in (-9, -10):
                    raise
                log("the node cannot give out work yet: {}. Retrying in 10 s.".format(e.message))
                time.sleep(10)

    def wait_for_new_tip(self, previous):
        while self.rpc("getbestblockhash") == previous:
            time.sleep(1)

    def mine(self, blocks):
        lane_name = "PoST" if self.lane == ALGO_POST else "hashcash"
        log("mining the {} lane on {}".format(lane_name, self.engine.name))
        report_time, report_attempts = time.time(), 0
        while blocks == 0 or len(self.mined) < blocks:
            template = self.template()
            work = Work(template, self.lane, self.payout_script, self.extranonce_prefix)
            if self.lane == ALGO_POST:
                    work.datastore = self.datastore_for(template)
                    work.post_commitment = post_commitment_script(work.datastore.size_log2, work.datastore.key, work.datastore.root, work.datastore.hash_type)
            job = work.job()
            self.engine.prepare(job)
            deadline = time.time() + self.refresh
            tip_check = time.time() + 1
            nonce = 0
            stale = False
            while not stale and time.time() < deadline:
                if nonce >= 1 << 32:
                    # All nonces tried: change the coinbase, and with it the header.
                    work.extranonce += 1
                    job = work.job()
                    nonce = 0
                started = time.time()
                found = self.engine.search(job, nonce, self.batch)
                elapsed = time.time() - started
                tried = min(self.batch, (1 << 32) - nonce)
                nonce += tried
                self.attempts += tried
                if not self.fixed_batch:
                    # Aim for a quarter of a second per call, so that new work is picked up quickly.
                    if elapsed < 0.125 and self.batch < self.engine.max_batch[self.lane]:
                        self.batch *= 2
                    elif elapsed > 0.5 and self.batch > 256:
                        self.batch //= 2
                if found:
                    winner = found[0]
                    if not check_result(job, winner):
                        raise MinerError("The device returned nonce {}, which does not meet the target. Its results cannot be trusted; run --selftest.".format(winner))
                    result = self.rpc("submitblock", work.block(winner).hex())
                    block_hash = sha256d(work.header(winner))[::-1].hex()
                    if result is None:
                        self.mined.append(block_hash)
                        self.rejected = 0
                        log("block {} at height {} accepted ({} lane)".format(block_hash, work.height, lane_name))
                    elif result == "bad-post-consecutive":
                        log("the chain allows no further PoST block in a row; waiting for a hashcash block")
                        self.wait_for_new_tip(work.previous)
                    else:
                        log("block {} at height {} was not accepted: {}".format(block_hash, work.height, result))
                        # A block can lose a race now and then. Several refusals in a row mean
                        # this miner builds blocks the node will never take.
                        self.rejected += 1
                        if self.rejected >= 3:
                            raise MinerError("The node refused {} blocks in a row, the last with '{}'. Stopping.".format(self.rejected, result))
                    stale = True
                now = time.time()
                if now >= tip_check:
                    tip_check = now + 1
                    stale = stale or self.rpc("getbestblockhash") != work.previous
                if now - report_time >= 10:
                    log("{} lane: {}, difficulty {:.6g}, height {}".format(
                        lane_name, format_rate((self.attempts - report_attempts) / (now - report_time)), difficulty(work.target), work.height))
                    report_time, report_attempts = now, self.attempts
        return self.mined


# Checks without a node

def synthetic_job(lane, post_size, target, post_hash_type=POST_HASH_TYPE_SHA256):
    header = struct.pack("<i", 0x20000000 | (lane << 8)) + sha256(b"previous") + sha256(b"merkle root") + struct.pack("<III", 1700000000, 0x1d00ffff, 0)
    job = {"header": header, "target": target}
    if lane == ALGO_POST:
        job["datastore"] = Datastore(post_seed(sha256(b"epoch seed"), sha256(b"key"), post_size, post_hash_type), post_size, progress, post_hash_type)
    return job


def selftest(engine):
    """Compare the device with the CPU on both lanes. Returns whether they agree."""
    reference = CpuEngine()
    ok = True
    cases = (("hashcash", ALGO_HASHCASH, None, 1 << 14, UINT256_MAX >> 10, POST_HASH_TYPE_SHA256),
             ("PoST", ALGO_POST, 8, 1 << 11, UINT256_MAX >> 7, POST_HASH_TYPE_SHA256),
             ("PoST, larger datastore", ALGO_POST, 12, 1 << 11, post_effective_target(UINT256_MAX >> 12, 5), POST_HASH_TYPE_SHA256),
             ("verifiable compute", ALGO_POST, 8, 1 << 11, UINT256_MAX >> 7, POST_HASH_TYPE_VC))
    for name, lane, size, count, target, post_hash_type in cases:
        job = synthetic_job(lane, size, target, post_hash_type)
        for first in (0, 0xfffff000, (1 << 32) - count):
            expected = reference.search(job, first, count)
            got = engine.search(job, first, count)
            agree = got == expected
            ok = ok and agree
            log("{}: nonces {}..{}: {} winners on the CPU, {} on the device: {}".format(
                name, first, min(first + count, 1 << 32) - 1, len(expected), len(got), "agree" if agree else "DISAGREE"))
            if not expected:
                ok = False
                log("{}: the case found no winner, so it tested nothing".format(name))
    return ok


def benchmark(engine, lane, post_size, seconds):
    job = synthetic_job(lane, post_size or 20, 0)
    engine.prepare(job)
    batch = engine.default_batch[lane]
    engine.search(job, 0, min(batch, 1 << 12))
    attempts, nonce, started = 0, 0, time.time()
    while time.time() - started < seconds:
        call = time.time()
        if engine.search(job, nonce, batch):
            raise MinerError("The device reported a result for an impossible target.")
        attempts += batch
        nonce = (nonce + batch) % (1 << 32)
        if time.time() - call < 0.25 and batch < engine.max_batch[lane]:
            batch *= 2
    return attempts / (time.time() - started)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--lane", choices=("hashcash", "post"), default="hashcash", help="lane to mine (default: hashcash)")
    parser.add_argument("--device", choices=("gpu", "cpu"), default="gpu", help="gpu: an OpenCL device; cpu: plain Python, for testing (default: gpu)")
    parser.add_argument("--device-index", type=int, help="OpenCL device to use, as numbered by --list-devices (default: the first GPU)")
    parser.add_argument("--list-devices", action="store_true", help="list OpenCL devices and exit")
    parser.add_argument("--selftest", action="store_true", help="compare the device's results with the CPU's on both lanes and exit")
    parser.add_argument("--benchmark", type=float, metavar="SECONDS", help="measure the device's rate on the chosen lane and exit")
    parser.add_argument("--rpcurl", default="http://127.0.0.1:8632", help="node RPC address (default: http://127.0.0.1:8632)")
    parser.add_argument("--rpcuser")
    parser.add_argument("--rpcpassword")
    parser.add_argument("--rpccookiefile", help="the node's .cookie file, instead of user and password")
    parser.add_argument("--address", help="address that receives the block reward")
    parser.add_argument("--script", help="scriptPubKey (hexadecimal) that receives the block reward, instead of --address")
    parser.add_argument("--post-size", type=int, metavar="K", help="PoST datastore of 2^K entries (default: the network's smallest)")
    parser.add_argument("--blocks", type=int, default=0, help="stop after this many accepted blocks (default: 0, never)")
    parser.add_argument("--refresh", type=float, default=15, metavar="SECONDS", help="fetch new work, with a new time and target, at least this often (default: 15)")
    parser.add_argument("--batch", type=int, help="attempts per device call (default: adjusted automatically)")
    args = parser.parse_args()

    try:
        if args.list_devices:
            for i, (platform, device) in enumerate(list_opencl_devices()):
                import pyopencl as cl
                print("{}: {} | {} | {} | {} MiB, largest buffer {} MiB".format(
                    i, device.name.strip(), platform.name.strip(), cl.device_type.to_string(device.type),
                    device.global_mem_size >> 20, device.max_mem_alloc_size >> 20))
            return 0

        lane = ALGO_POST if args.lane == "post" else ALGO_HASHCASH
        if args.device == "cpu":
            engine = CpuEngine()
        else:
            try:
                engine = OpenCLEngine(args.device_index)
            except ImportError:
                raise MinerError("GPU mining needs the Python packages pyopencl and numpy (pip install pyopencl numpy).")

        if args.selftest:
            log("checking {} against the CPU".format(engine.name))
            if not selftest(engine):
                log("FAILED: this device computes wrong results and must not be used")
                return 1
            log("passed")
            return 0
        if args.benchmark:
            rate = benchmark(engine, lane, args.post_size, args.benchmark)
            what = "PoST attempts on a datastore of 2^{} entries".format(args.post_size or 20) if lane == ALGO_POST else "hashcash attempts"
            print("{}: {} ({})".format(engine.name, format_rate(rate), what))
            return 0

        rpc = Rpc(args.rpcurl, args.rpcuser, args.rpcpassword, args.rpccookiefile)
        if (args.address is None) == (args.script is None):
            raise MinerError("Give either --address or --script for the block reward.")
        if args.address:
            info = rpc("validateaddress", args.address)
            if not info.get("isvalid"):
                raise MinerError("{} is not a valid address on the node's network.".format(args.address))
            payout_script = bytes.fromhex(info["scriptPubKey"])
        else:
            try:
                payout_script = bytes.fromhex(args.script)
            except ValueError:
                raise MinerError("--script is not hexadecimal.")
        if args.refresh <= 0 or args.blocks < 0 or (args.batch is not None and args.batch < 1):
            raise MinerError("--refresh and --batch must be positive, and --blocks not negative.")

        Miner(rpc, engine, lane, payout_script, args.post_size, args.refresh, args.batch).mine(args.blocks)
        return 0
    except MinerError as e:
        print("Error: {}".format(e), file=sys.stderr)
        return 1
    except RpcError as e:
        print("Error: the node answered: {}".format(e), file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
