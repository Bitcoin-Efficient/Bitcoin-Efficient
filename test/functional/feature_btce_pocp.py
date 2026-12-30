#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test Proof of Computation consensus above the BTCE fork height.

Regtest has no fork by default; -btceforkheight enables one. The proofs the
node produces are checked with test_framework/pocp.py, an implementation
written from doc/pocp-specification.md that shares no code with the node, and
a block mined by that implementation must be accepted by the node.
"""
import copy

from test_framework import pocp
from test_framework.blocktools import create_block, create_coinbase
from test_framework.messages import CBlock, FromHex, ToHex, ser_uint256
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error

FORK = 105
EPOCH_LENGTH = 20
SEED_LAG = 2
MIN_SIZE = 6
MAX_SIZE = 12
MAX_CONSECUTIVE = 3
REGTEST_LIMIT = (1 << 255) - 1
REGTEST_BITS = "207fffff"
RPC_INTERNAL_ERROR = -32603


class PoCPTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 3
        self.extra_args = [["-btceforkheight={}".format(FORK)]] * 3

    def setup_network(self):
        # Node 2 stays isolated until the fork block test.
        self.setup_nodes()
        self.connect_nodes(0, 1)

    def block_hash_bytes(self, node, height):
        return bytes.fromhex(node.getblockhash(height))[::-1]

    def mine(self, node, count, algo):
        return node.generatetoaddress(count, self.address, 1000000, algo)

    def verify_post_block(self, node, block_hash):
        """Check a PoST block against the specification and return its commitment."""
        header = node.getblockheader(block_hash)
        assert_equal(header["algo"], "post")
        assert_equal(pocp.version_algo(header["version"]), pocp.ALGO_POST)
        height = header["height"]

        block = FromHex(CBlock(), node.getblock(block_hash, 0))
        block.rehash()
        assert_equal(block.hash, block_hash)
        coinbase = block.vtx[0]
        commitment = pocp.find_post_commitment([out.scriptPubKey for out in coinbase.vout])
        assert commitment is not None
        assert_equal(commitment["hash_type"], pocp.POST_HASH_TYPE_SHA256)

        stack = coinbase.wit.vtxinwit[0].scriptWitness.stack
        assert_equal(len(stack), 2)
        seed_height = pocp.post_seed_height(height, FORK, EPOCH_LENGTH, SEED_LAG)
        seed = pocp.post_seed(self.block_hash_bytes(node, seed_height), commitment["key"], commitment["hash_type"], commitment["size_log2"])
        digest = pocp.post_verify(ser_uint256(block.sha256), seed, commitment["root"], commitment["size_log2"], stack[1])
        assert digest is not None, "proof of block {} does not verify".format(block_hash)
        assert pocp.check_post_work(digest, commitment["size_log2"], MIN_SIZE, MAX_SIZE, block.nBits, REGTEST_LIMIT)
        return commitment

    def run_test(self):
        node0, node1, node2 = self.nodes
        self.address = node0.get_deterministic_priv_key().address

        self.log.info("Below the fork height only Bitcoin's rules apply")
        self.mine(node0, FORK - 1, "hashcash")
        info = node0.getblockchaininfo()
        assert_equal((info["btcefork"]["height"], info["btcefork"]["active"]), (FORK, False))
        assert "algo" not in node0.getblockheader(node0.getbestblockhash())
        assert "pocp" not in node0.getblocktemplate({"rules": ["segwit"]})
        assert_raises_rpc_error(-8, "PoST blocks are only valid above the BTCE fork height", self.mine, node0, 1, "post")
        assert_raises_rpc_error(-8, "algo must be", self.mine, node0, 1, "scrypt")

        # A version that would select the PoST lane has no meaning yet: the
        # block still needs Bitcoin's proof of work.
        tip = node0.getblockheader(node0.getbestblockhash())
        block = create_block(int(tip["hash"], 16), create_coinbase(FORK), tip["time"] + 1, version=0x20000100)
        while True:
            block.rehash()
            if block.sha256 > pocp.target_from_compact(block.nBits):
                break
            block.nNonce += 1
        assert_equal(node0.submitblock(ToHex(block)), "high-hash")
        block.solve()
        assert_equal(node0.submitblock(ToHex(block)), None)
        assert_equal(node0.getblockcount(), FORK)
        fork_block_hash = node0.getbestblockhash()
        assert_equal(node0.getblockchaininfo()["btcefork"]["active"], True)
        self.sync_blocks([node0, node1])

        self.log.info("The first block above the fork height may be a PoST block")
        template = node0.getblocktemplate({"rules": ["segwit"]})
        assert_equal(template["pocp"], {
            "algo": "hashcash",
            "postbits": REGTEST_BITS,
            # Regtest has the time window from the first block above the fork.
            "timewindow": 600,
            "pocpv11": False,
            "posthashtype": 1,
            "postepochseed": fork_block_hash,
            "postminsize": MIN_SIZE,
            "postmaxsize": MAX_SIZE,
        })
        work_before = int(node0.getblockheader(fork_block_hash)["chainwork"], 16)
        post_hash = self.mine(node0, 1, "post")[0]
        commitment = self.verify_post_block(node0, post_hash)
        assert_equal(commitment["size_log2"], MIN_SIZE)
        header = node0.getblockheader(post_hash)
        assert_equal(header["bits"], REGTEST_BITS)
        # A PoST block counts as much work as a hashcash block in its place.
        work_per_block = int(header["chainwork"], 16) - work_before
        self.sync_blocks([node0, node1])

        self.log.info("At most {} PoST blocks may follow each other".format(MAX_CONSECUTIVE))
        for block_hash in self.mine(node0, MAX_CONSECUTIVE - 1, "post"):
            self.verify_post_block(node0, block_hash)
        height = node0.getblockcount()
        assert_raises_rpc_error(RPC_INTERNAL_ERROR, "block not accepted", self.mine, node0, 1, "post")
        assert_equal(node0.getblockcount(), height)
        hashcash_hash = self.mine(node0, 1, "hashcash")[0]
        header = node0.getblockheader(hashcash_hash)
        assert_equal(header["algo"], "hashcash")
        assert_equal(pocp.version_algo(header["version"]), pocp.ALGO_HASHCASH)
        assert_equal(int(header["chainwork"], 16) - work_before, work_per_block * (MAX_CONSECUTIVE + 1))
        self.verify_post_block(node0, self.mine(node0, 1, "post")[0])
        self.sync_blocks([node0, node1])

        self.log.info("Unknown lanes are rejected")
        tip = node0.getblockheader(node0.getbestblockhash())
        block = create_block(int(tip["hash"], 16), create_coinbase(tip["height"] + 1), tip["time"] + 1, version=0x20000200)
        block.solve()
        assert_equal(node0.submitblock(ToHex(block)), "bad-pocp-algo")

        if self.is_wallet_compiled() and self.is_bdb_compiled():
            self.log.info("Transactions confirm in PoST blocks")
            node0.createwallet(wallet_name="pocp")
            node0.importprivkey(node0.get_deterministic_priv_key().key)
            txid = node0.sendtoaddress(node0.getnewaddress(), 1)
            block_hash = self.mine(node0, 1, "post")[0]
            self.verify_post_block(node0, block_hash)
            assert_equal(node0.gettransaction(txid)["blockhash"], block_hash)
            self.sync_blocks([node0, node1])
            assert_equal(node1.getrawtransaction(txid, True, block_hash)["confirmations"], 1)

        self.log.info("Datastores are bound to the epoch")
        epoch_roots = {}
        first_height = node0.getblockcount() + 1
        while node0.getblockcount() < FORK + 2 * EPOCH_LENGTH + 4:
            self.mine(node0, 1, "hashcash")
            block_hash = self.mine(node0, 1, "post")[0]
            commitment = self.verify_post_block(node0, block_hash)
            epoch = (node0.getblockcount() - FORK - 1) // EPOCH_LENGTH
            epoch_roots.setdefault(epoch, set()).add(commitment["root"])
        assert first_height <= FORK + EPOCH_LENGTH
        assert_equal(sorted(epoch_roots), [0, 1, 2])
        # The same key gives one datastore per epoch.
        assert all(len(roots) == 1 for roots in epoch_roots.values())
        assert_equal(len(set.union(*epoch_roots.values())), 3)
        template = node0.getblocktemplate({"rules": ["segwit"]})
        next_height = node0.getblockcount() + 1
        assert_equal(template["pocp"]["postepochseed"], node0.getblockhash(pocp.post_seed_height(next_height, FORK, EPOCH_LENGTH, SEED_LAG)))
        self.sync_blocks([node0, node1])

        self.log.info("Larger datastores are accepted up to the limit")
        self.restart_node(0, self.extra_args[0] + ["-postsize={}".format(MIN_SIZE + 2)])
        commitment = self.verify_post_block(node0, self.mine(node0, 1, "post")[0])
        assert_equal(commitment["size_log2"], MIN_SIZE + 2)
        self.restart_node(0, self.extra_args[0] + ["-postsize={}".format(MAX_SIZE + 1)])
        assert_raises_rpc_error(-8, "-postsize must be between {} and {}".format(MIN_SIZE, MAX_SIZE), self.mine, node0, 1, "post")
        self.restart_node(0, self.extra_args[0])
        self.connect_nodes(0, 1)
        self.sync_blocks([node0, node1])

        self.log.info("Proofs are witness data: a damaged copy does not condemn the block")
        self.disconnect_nodes(0, 1)
        self.mine(node0, 1, "hashcash")
        hashcash_block = FromHex(CBlock(), node0.getblock(node0.getbestblockhash(), 0))
        good_hash = self.mine(node0, 1, "post")[0]
        good = FromHex(CBlock(), node0.getblock(good_hash, 0))

        # Only PoST blocks may carry a second coinbase witness item.
        extra = copy.deepcopy(hashcash_block)
        extra.vtx[0].wit.vtxinwit[0].scriptWitness.stack.append(b"\x00" * 32)
        assert_equal(node1.submitblock(ToHex(extra)), "bad-witness-nonce-size")
        assert_equal(node1.submitblock(ToHex(hashcash_block)), None)
        tip_before = node1.getbestblockhash()
        node1_blocks = node1.getblockcount()

        damaged = copy.deepcopy(good)
        proof = bytearray(damaged.vtx[0].wit.vtxinwit[0].scriptWitness.stack[1])
        proof[len(proof) // 2] ^= 0x01
        damaged.vtx[0].wit.vtxinwit[0].scriptWitness.stack[1] = bytes(proof)
        assert_equal(node1.submitblock(ToHex(damaged)), "bad-post-proof")

        truncated = copy.deepcopy(good)
        truncated.vtx[0].wit.vtxinwit[0].scriptWitness.stack[1] = truncated.vtx[0].wit.vtxinwit[0].scriptWitness.stack[1][:-32]
        assert_equal(node1.submitblock(ToHex(truncated)), "bad-post-proof")

        stripped = copy.deepcopy(good)
        del stripped.vtx[0].wit.vtxinwit[0].scriptWitness.stack[1]
        assert_equal(node1.submitblock(ToHex(stripped)), "bad-post-proof-missing")
        assert_equal(node1.getbestblockhash(), tip_before)

        self.log.info("An independent implementation can mine, and its failures are rejected")
        commitment = pocp.find_post_commitment([out.scriptPubKey for out in good.vtx[0].vout])
        height = node1_blocks + 1
        seed = pocp.post_seed(self.block_hash_bytes(node0, pocp.post_seed_height(height, FORK, EPOCH_LENGTH, SEED_LAG)),
                              commitment["key"], commitment["hash_type"], commitment["size_log2"])
        levels = pocp.build_datastore(seed, commitment["size_log2"])
        assert_equal(levels[-1][0], commitment["root"])

        def with_nonce(nonce):
            block = copy.deepcopy(good)
            block.nNonce = nonce
            block.rehash()
            header_hash = ser_uint256(block.sha256)
            block.vtx[0].wit.vtxinwit[0].scriptWitness.stack[1] = pocp.post_prove(levels, header_hash)
            digest = pocp.post_digest(levels, header_hash)
            return block, pocp.check_post_work(digest, commitment["size_log2"], MIN_SIZE, MAX_SIZE, block.nBits, REGTEST_LIMIT)

        python_block = failing_block = None
        nonce = good.nNonce
        while python_block is None or failing_block is None:
            nonce += 1
            block, meets_target = with_nonce(nonce)
            if meets_target and python_block is None:
                python_block = block
            if not meets_target and failing_block is None:
                failing_block = block
        # The proof is correct but the digest misses the target.
        assert_equal(node1.submitblock(ToHex(failing_block)), "high-post-hash")
        assert_equal(node1.getbestblockhash(), tip_before)
        assert_equal(node1.submitblock(ToHex(python_block)), None)
        assert_equal(node1.getbestblockhash(), python_block.hash)
        self.verify_post_block(node1, python_block.hash)

        # The block whose damaged copies were refused is still acceptable.
        assert node1.submitblock(ToHex(good)) in (None, "inconclusive")
        assert good_hash in [tip["hash"] for tip in node1.getchaintips()]
        self.connect_nodes(0, 1)
        self.mine(node0, 1, "hashcash")
        self.sync_blocks([node0, node1])

        self.log.info("Lane bookkeeping survives a restart and a reindex")
        tip = node0.getbestblockhash()
        chainwork = node0.getblockheader(tip)["chainwork"]
        self.restart_node(0, self.extra_args[0])
        assert_equal(node0.getbestblockhash(), tip)
        assert_equal(node0.getblockheader(tip)["chainwork"], chainwork)
        self.restart_node(1, self.extra_args[1] + ["-reindex"])
        self.wait_until(lambda: node1.getblockcount() == node0.getblockcount())
        assert_equal(node1.getbestblockhash(), tip)
        assert_equal(node1.getblockheader(tip)["chainwork"], chainwork)
        self.connect_nodes(0, 1)
        self.verify_post_block(node0, self.mine(node0, 1, "post")[0])
        self.sync_blocks([node0, node1])
        assert_equal(node0.getblockchaininfo()["chainwork"], node1.getblockchaininfo()["chainwork"])

        self.log.info("A chain without the pinned fork block is refused")
        wrong_hash = node0.getblockhash(FORK - 1)
        self.restart_node(2, self.extra_args[2] + ["-btceforkblockhash={}".format(wrong_hash)])
        assert_equal(node2.getblockchaininfo()["btcefork"]["hash"], wrong_hash)
        for height in range(1, FORK):
            assert_equal(node2.submitblock(node0.getblock(node0.getblockhash(height), 0)), None)
        assert_equal(node2.submitblock(node0.getblock(fork_block_hash, 0)), "bad-btce-fork-block")
        assert_equal(node2.getblockcount(), FORK - 1)
        assert_raises_rpc_error(-5, "Block not found", node2.getblockheader, fork_block_hash)

        self.restart_node(2, self.extra_args[2] + ["-btceforkblockhash={}".format(fork_block_hash)])
        self.connect_nodes(0, 2)
        self.sync_blocks([node0, node2])
        assert_equal(node2.getbestblockhash(), node0.getbestblockhash())


if __name__ == '__main__':
    PoCPTest().main()
