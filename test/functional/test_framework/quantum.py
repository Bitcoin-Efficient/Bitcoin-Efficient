#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Bitcoin Efficient post-quantum outputs, for tests.

A second implementation of what the node does: SLH-DSA-SHA2-256s (FIPS 205),
the sequences and the layered hashing of the New Field proposal, and the
message a post-quantum input signs. It is written for clarity and is slow:
a signature takes several seconds.
"""
import hashlib
import hmac
import math
from fractions import Fraction

from .address import program_to_witness
from .pocp import btce_sighash
from .script import CScript, OP_2, SegwitV0SignatureHash

N = 32           # bytes of a hash value
D = 8            # layers of the hypertree
HP = 8           # height of each of its trees
A = 14           # height of a FORS tree
K = 22           # number of FORS trees
W = 16           # Winternitz parameter
LEN1 = 64        # base-w digits of a message
LEN = 67         # ... with those of its checksum
MD_SIZE = 39     # bytes of the message digest that select the FORS leaves
PUBLIC_KEY_SIZE = 2 * N
SECRET_KEY_SIZE = 4 * N
SIGNATURE_SIZE = N + K * (A + 1) * N + D * (LEN + HP) * N
assert SIGNATURE_SIZE == 29792

WOTS_HASH, WOTS_PK, TREE, FORS_TREE, FORS_ROOTS, WOTS_PRF, FORS_PRF = range(7)
WORDS = [i.to_bytes(4, "big") for i in range(1 << 16)]

CONTEXT = b"BTCE"
WITNESS_VERSION = 2
NEW_FIELD_LAYERS = 8


def word(i):
    return WORDS[i] if i < len(WORDS) else i.to_bytes(4, "big")


class Hasher:
    """The tweakable hash functions of one key pair (FIPS 205, 11.2.2, category 5)."""

    def __init__(self, pk_seed, sk_seed=None):
        self.f = hashlib.sha256(pk_seed + bytes(64 - N))
        self.t = hashlib.sha512(pk_seed + bytes(128 - N))
        self.sk_seed = sk_seed

    @staticmethod
    def address(layer, tree, kind):
        """The start of a compressed address: layer, tree and type."""
        return bytes([layer]) + tree.to_bytes(8, "big") + bytes([kind])

    def F(self, address, value):
        h = self.f.copy()
        h.update(address + value)
        return h.digest()

    def T(self, address, values):
        h = self.t.copy()
        h.update(address + values)
        return h.digest()[:N]

    def chain(self, value, start, steps, prefix):
        """Apply F steps times from step start; prefix is the address without its hash index."""
        f = self.f
        for j in range(start, start + steps):
            h = f.copy()
            h.update(prefix + WORDS[j] + value)
            value = h.digest()
        return value

    @staticmethod
    def wots_digits(message):
        digits = []
        for byte in message:
            digits += [byte >> 4, byte & 15]
        checksum = sum(W - 1 - digit for digit in digits)
        return digits + [(checksum >> 8) & 15, (checksum >> 4) & 15, checksum & 15]

    def wots_secret(self, layer, tree, leaf, i):
        return self.F(self.address(layer, tree, WOTS_PRF) + word(leaf) + word(i) + word(0), self.sk_seed)

    def wots_public_key(self, layer, tree, leaf):
        base = self.address(layer, tree, WOTS_HASH) + word(leaf)
        ends = b"".join(self.chain(self.wots_secret(layer, tree, leaf, i), 0, W - 1, base + word(i)) for i in range(LEN))
        return self.T(self.address(layer, tree, WOTS_PK) + word(leaf) + bytes(8), ends)

    def wots_sign(self, message, layer, tree, leaf):
        base = self.address(layer, tree, WOTS_HASH) + word(leaf)
        return b"".join(self.chain(self.wots_secret(layer, tree, leaf, i), 0, digit, base + word(i)) for i, digit in enumerate(self.wots_digits(message)))

    def wots_public_key_from_signature(self, signature, message, layer, tree, leaf):
        base = self.address(layer, tree, WOTS_HASH) + word(leaf)
        ends = b"".join(self.chain(signature[i * N:(i + 1) * N], digit, W - 1 - digit, base + word(i)) for i, digit in enumerate(self.wots_digits(message)))
        return self.T(self.address(layer, tree, WOTS_PK) + word(leaf) + bytes(8), ends)

    def xmss_tree(self, layer, tree, leaf=None):
        """The root of a tree of the hypertree and the authentication path of a leaf."""
        nodes = [self.wots_public_key(layer, tree, i) for i in range(1 << HP)]
        path = b""
        base = self.address(layer, tree, TREE) + word(0)
        for height in range(1, HP + 1):
            if leaf is not None:
                path += nodes[(leaf >> (height - 1)) ^ 1]
            nodes = [self.T(base + word(height) + word(i), nodes[2 * i] + nodes[2 * i + 1]) for i in range(len(nodes) // 2)]
        return nodes[0], path

    def xmss_root_from_signature(self, leaf, signature, message, layer, tree):
        node = self.wots_public_key_from_signature(signature, message, layer, tree, leaf)
        path = signature[LEN * N:]
        base = self.address(layer, tree, TREE) + word(0)
        for k in range(HP):
            sibling = path[k * N:(k + 1) * N]
            pair = sibling + node if (leaf >> k) & 1 else node + sibling
            node = self.T(base + word(k + 1) + word(leaf >> (k + 1)), pair)
        return node

    def hypertree_sign(self, message, tree, leaf):
        signature = b""
        root = message
        for layer in range(D):
            if layer > 0:
                leaf = tree & ((1 << HP) - 1)
                tree >>= HP
            signature += self.wots_sign(root, layer, tree, leaf)
            root, path = self.xmss_tree(layer, tree, leaf)
            signature += path
        return signature

    def hypertree_root(self, message, signature, tree, leaf):
        node = message
        size = (LEN + HP) * N
        for layer in range(D):
            if layer > 0:
                leaf = tree & ((1 << HP) - 1)
                tree >>= HP
            node = self.xmss_root_from_signature(leaf, signature[layer * size:(layer + 1) * size], node, layer, tree)
        return node

    @staticmethod
    def fors_indices(md):
        bits = int.from_bytes(md, "big") >> (8 * MD_SIZE - K * A)
        return [(bits >> (A * (K - 1 - i))) & ((1 << A) - 1) for i in range(K)]

    def fors_sign(self, md, tree, leaf):
        secret_base = self.address(0, tree, FORS_PRF) + word(leaf) + word(0)
        node_base = self.address(0, tree, FORS_TREE) + word(leaf)
        signature = b""
        for i, index in enumerate(self.fors_indices(md)):
            secrets = [self.F(secret_base + word((i << A) + j), self.sk_seed) for j in range(1 << A)]
            signature += secrets[index]
            nodes = [self.F(node_base + word(0) + word((i << A) + j), secret) for j, secret in enumerate(secrets)]
            for height in range(1, A + 1):
                signature += nodes[(index >> (height - 1)) ^ 1]
                nodes = [self.T(node_base + word(height) + word((i << (A - height)) + j), nodes[2 * j] + nodes[2 * j + 1]) for j in range(len(nodes) // 2)]
        return signature

    def fors_public_key_from_signature(self, signature, md, tree, leaf):
        node_base = self.address(0, tree, FORS_TREE) + word(leaf)
        roots = b""
        size = (A + 1) * N
        for i, index in enumerate(self.fors_indices(md)):
            part = signature[i * size:(i + 1) * size]
            node = self.F(node_base + word(0) + word((i << A) + index), part[:N])
            for j in range(A):
                sibling = part[(j + 1) * N:(j + 2) * N]
                pair = sibling + node if (index >> j) & 1 else node + sibling
                node = self.T(node_base + word(j + 1) + word((i << (A - j - 1)) + (index >> (j + 1))), pair)
            roots += node
        return self.T(self.address(0, tree, FORS_ROOTS) + word(leaf) + bytes(8), roots)


def message_digest(randomizer, public_key, message):
    """H_msg and the split of its output into the FORS message, a tree and a leaf."""
    inner = hashlib.sha512(randomizer + public_key + message).digest()
    mask = hashlib.sha512(randomizer + public_key[:N] + inner + bytes(4)).digest()
    return mask[:MD_SIZE], int.from_bytes(mask[MD_SIZE:MD_SIZE + 7], "big"), mask[MD_SIZE + 7]


def keygen(seed):
    """slh_keygen_internal: (secret key, public key) of SK.seed || SK.prf || PK.seed."""
    assert len(seed) == 3 * N
    sk_seed, pk_seed = seed[:N], seed[2 * N:]
    root, _ = Hasher(pk_seed, sk_seed).xmss_tree(D - 1, 0)
    return seed + root, pk_seed + root


def sign_internal(message, secret_key, addrnd=None):
    sk_seed, sk_prf, public_key = secret_key[:N], secret_key[N:2 * N], secret_key[2 * N:]
    randomizer = hmac.new(sk_prf, (addrnd or public_key[:N]) + message, hashlib.sha512).digest()[:N]
    md, tree, leaf = message_digest(randomizer, public_key, message)
    hasher = Hasher(public_key[:N], sk_seed)
    fors_signature = hasher.fors_sign(md, tree, leaf)
    fors_public_key = hasher.fors_public_key_from_signature(fors_signature, md, tree, leaf)
    signature = randomizer + fors_signature + hasher.hypertree_sign(fors_public_key, tree, leaf)
    assert len(signature) == SIGNATURE_SIZE
    return signature


def verify_internal(message, signature, public_key):
    if len(signature) != SIGNATURE_SIZE or len(public_key) != PUBLIC_KEY_SIZE:
        return False
    md, tree, leaf = message_digest(signature[:N], public_key, message)
    hasher = Hasher(public_key[:N])
    fors_size = K * (A + 1) * N
    fors_public_key = hasher.fors_public_key_from_signature(signature[N:N + fors_size], md, tree, leaf)
    return hasher.hypertree_root(fors_public_key, signature[N + fors_size:], tree, leaf) == public_key[N:]


def with_context(message, context):
    assert len(context) <= 255
    return bytes([0, len(context)]) + context + message


def sign(message, secret_key, context=CONTEXT, addrnd=None):
    """slh_sign."""
    return sign_internal(with_context(message, context), secret_key, addrnd)


def verify(message, signature, public_key, context=CONTEXT):
    """slh_verify."""
    return verify_internal(with_context(message, context), signature, public_key)


# The New Field sequences, exactly.

def integer_sequence(n):
    """a(n) = 4^(n^2) + n!, OEIS A309675."""
    return 4 ** (n * n) + math.factorial(n)


def rational_sequence(n):
    """4 n! / (2!)^n."""
    return Fraction(4 * math.factorial(n), 2 ** n)


def expanded_sequence(n):
    """(4 n! / (2!)^n * 2)^n."""
    return (rational_sequence(n) * 2) ** n


def tagged(tag, data):
    tag_hash = hashlib.sha256(tag).digest()
    return hashlib.sha256(tag_hash + tag_hash + data).digest()


def new_field_digest(value):
    """Eight layers of hashing along three paths, one for each sequence."""
    def number(v):
        return v.to_bytes(32, "big")
    for n in range(NEW_FIELD_LAYERS):
        b, c = rational_sequence(n), expanded_sequence(n)
        paths = tagged(b"BTCE/NewField/a", number(integer_sequence(n)) + value)
        paths += tagged(b"BTCE/NewField/b", number(b.numerator) + number(b.denominator) + value)
        paths += tagged(b"BTCE/NewField/c", number(c.numerator) + number(c.denominator) + value)
        value = tagged(b"BTCE/NewField", bytes([n]) + paths)
    return value


# Outputs and inputs.

def program(public_key):
    return hashlib.sha256(public_key).digest()


def script_pubkey(public_key):
    return CScript([OP_2, program(public_key)])


def address(public_key):
    return program_to_witness(WITNESS_VERSION, program(public_key))


def signature_message(tx, index, hash_type, amount, spent_script):
    """What the signature of a post-quantum input commits to."""
    return new_field_digest(btce_sighash(SegwitV0SignatureHash(spent_script, tx, index, hash_type, amount)))


def sign_input(tx, index, hash_type, amount, secret_key):
    """The witness stack that spends the output of the key as input index of tx."""
    public_key = secret_key[2 * N:]
    signature = sign(signature_message(tx, index, hash_type, amount, script_pubkey(public_key)), secret_key)
    return [signature + bytes([hash_type]), public_key]


def verify_input(tx, index, amount, spent_script, stack):
    """Whether a witness stack spends a post-quantum output, as the node decides it."""
    if len(stack) != 2 or len(stack[1]) != PUBLIC_KEY_SIZE or CScript([OP_2, program(stack[1])]) != spent_script:
        return False
    if len(stack[0]) != SIGNATURE_SIZE + 1 or (stack[0][-1] & ~0x80) not in (1, 2, 3):
        return False
    return verify(signature_message(tx, index, stack[0][-1], amount, spent_script), stack[0][:-1], stack[1])
