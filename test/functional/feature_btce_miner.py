#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the stand-alone miner, contrib/btce/btce-miner.py.

The miner is run as a separate program against a node, in both lanes, with its
CPU engine and, where an OpenCL device is usable, with its OpenCL engine. The
node decides whether its blocks are valid, and test_framework/pocp.py checks
the PoST proofs independently.
"""
import os
import subprocess
import sys

from test_framework import pocp
from test_framework.messages import CBlock, FromHex, ser_uint256
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, rpc_port
from test_framework.wallet import MiniWallet

FORK = 105
EPOCH_LENGTH = 20
SEED_LAG = 2
MIN_SIZE = 6
MAX_SIZE = 12
LIMIT = (1 << 255) - 1
CREATOR_SCRIPT = bytes.fromhex("0014") + bytes(range(20))
PAYOUT_SCRIPT = bytes.fromhex("0014") + bytes(range(100, 120))
OPENCL_SETUP_ERRORS = ("could not compile the miner", "needs the Python packages", "No OpenCL")


class MinerTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2
        # With -pocpretarget a block takes about 2^17 attempts instead of two.
        # Node 1 is a separate chain on which segwit is not yet in force.
        self.extra_args = [["-btceforkheight={}".format(FORK), "-btcecreatorscript={}".format(CREATOR_SCRIPT.hex()), "-pocpretarget"],
                           ["-segwitheight=50"]]

    def setup_network(self):
        self.setup_nodes()

    def miner(self, *args, timeout=600, node_index=0):
        node = self.nodes[node_index]
        command = [sys.executable, os.path.join(self.config["environment"]["SRCDIR"], "contrib", "btce", "btce-miner.py"),
                   "--rpcurl", "http://127.0.0.1:{}".format(rpc_port(node_index)),
                   "--rpccookiefile", os.path.join(node.datadir, self.chain, ".cookie"),
                   "--script", PAYOUT_SCRIPT.hex()] + [str(arg) for arg in args]
        return subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True, timeout=timeout)

    def mine(self, lane, blocks, *args, expected_txids=()):
        """Run the miner for a number of blocks and check each of them."""
        node = self.nodes[0]
        height = node.getblockcount()
        result = self.miner("--lane", lane, "--blocks", blocks, *args)
        assert_equal(result.returncode, 0)
        assert_equal(node.getblockcount(), height + blocks)
        assert_equal(result.stdout.count("accepted"), blocks)
        for block_height in range(height + 1, height + blocks + 1):
            self.check_block(block_height, lane, expected_txids if block_height == height + 1 else ())
        return result.stdout

    def check_block(self, height, lane, expected_txids):
        node = self.nodes[0]
        block_hash = node.getblockhash(height)
        header = node.getblockheader(block_hash)
        block = FromHex(CBlock(), node.getblock(block_hash, 0))
        block.rehash()
        coinbase = block.vtx[0]
        assert_equal(coinbase.vout[0].scriptPubKey, PAYOUT_SCRIPT)
        for txid in expected_txids:
            assert txid in node.getblock(block_hash)["tx"]

        total = sum(out.nValue for out in coinbase.vout)
        if height > FORK:
            assert_equal(header["algo"], lane)
            # The miner pays the creator exactly the share, out of the whole payout.
            assert_equal(coinbase.vout[1].scriptPubKey, CREATOR_SCRIPT)
            assert_equal(coinbase.vout[1].nValue, pocp.creator_share(total))
            assert_equal(sum(out.nValue for out in coinbase.vout if out.scriptPubKey == CREATOR_SCRIPT), pocp.creator_share(total))
        else:
            assert all(out.scriptPubKey != CREATOR_SCRIPT for out in coinbase.vout)
        # Nothing of the subsidy and fees is left unclaimed.
        assert_equal(total, 50 * 100000000 + sum(self.fees.get(txid, 0) for txid in expected_txids))

        if lane == "post":
            commitment = pocp.find_post_commitment([out.scriptPubKey for out in coinbase.vout])
            assert commitment is not None
            stack = coinbase.wit.vtxinwit[0].scriptWitness.stack
            assert_equal(len(stack), 2)
            epoch_seed = bytes.fromhex(node.getblockhash(pocp.post_seed_height(height, FORK, EPOCH_LENGTH, SEED_LAG)))[::-1]
            seed = pocp.post_seed(epoch_seed, commitment["key"], commitment["hash_type"], commitment["size_log2"])
            digest = pocp.post_verify(ser_uint256(block.sha256), seed, commitment["root"], commitment["size_log2"], stack[1])
            assert digest is not None
            assert pocp.check_post_work(digest, commitment["size_log2"], MIN_SIZE, MAX_SIZE, block.nBits, LIMIT)
            return commitment
        return None

    def run_test(self):
        node = self.nodes[0]
        wallet = MiniWallet(node)
        wallet.generate(1)
        node.generatetoaddress(FORK - 3, node.get_deterministic_priv_key().address)
        self.fees = {}

        self.log.info("Options are checked before any work")
        result = self.miner("--device", "cpu", "--blocks", 1, "--address", "x")
        assert_equal(result.returncode, 1)
        assert "Give either --address or --script" in result.stdout
        result = subprocess.run([sys.executable, os.path.join(self.config["environment"]["SRCDIR"], "contrib", "btce", "btce-miner.py"),
                                 "--rpcurl", "http://127.0.0.1:{}".format(rpc_port(0)), "--rpcuser", "x", "--rpcpassword", "y",
                                 "--device", "cpu", "--address", "bcrt1qnotanaddress"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True, timeout=60)
        assert_equal(result.returncode, 1)
        assert "refused the RPC credentials" in result.stdout

        self.log.info("Before segwit is in force the miner's blocks carry no witness")
        old = self.nodes[1]
        result = self.miner("--device", "cpu", "--blocks", 2, node_index=1)
        assert_equal(result.returncode, 0)
        assert_equal(old.getblockcount(), 2)
        block = FromHex(CBlock(), old.getblock(old.getbestblockhash(), 0))
        assert block.vtx[0].wit.is_null()
        assert_equal([out.scriptPubKey for out in block.vtx[0].vout], [PAYOUT_SCRIPT])

        self.log.info("Below the fork height the miner produces Bitcoin-style blocks, and no PoST blocks")
        result = self.miner("--device", "cpu", "--lane", "post", "--blocks", 1)
        assert_equal(result.returncode, 1)
        assert "PoST blocks are only valid above the fork block" in result.stdout
        self.mine("hashcash", 2, "--device", "cpu")
        assert_equal(node.getblockcount(), FORK)
        assert_equal(node.getblockchaininfo()["btcefork"]["active"], True)

        self.log.info("Hashcash lane on the CPU engine, with a transaction and the creator share")
        transaction = wallet.send_self_transfer(from_node=node)
        self.fees[transaction["txid"]] = int(node.getmempoolentry(transaction["txid"])["fee"] * 100000000)
        assert self.fees[transaction["txid"]] > 0
        self.mine("hashcash", 1, "--device", "cpu", expected_txids=[transaction["txid"]])
        assert_equal(node.getrawmempool(), [])

        self.log.info("PoST lane on the CPU engine")
        output = self.mine("post", 3, "--device", "cpu", "--post-size", 8)
        assert "building a PoST datastore of 2^8 entries" in output
        result = self.miner("--device", "cpu", "--lane", "post", "--blocks", 1, "--post-size", MAX_SIZE + 1)
        assert_equal(result.returncode, 1)
        assert "--post-size must be between {} and {}".format(MIN_SIZE, MAX_SIZE) in result.stdout

        self.log.info("After three PoST blocks in a row the miner waits for a hashcash block")
        height = node.getblockcount()
        try:
            self.miner("--device", "cpu", "--lane", "post", "--blocks", 1, "--post-size", 8, timeout=20)
            raise AssertionError("the miner did not wait")
        except subprocess.TimeoutExpired as e:
            output = e.stdout.decode() if isinstance(e.stdout, bytes) else e.stdout
            assert "the chain allows no further PoST block in a row" in output
        assert_equal(node.getblockcount(), height)

        self.log.info("Both lanes on an OpenCL device")
        listing = self.miner("--list-devices", timeout=120)
        devices = [line.split(":")[0] for line in listing.stdout.splitlines() if line[:1].isdigit()] if listing.returncode == 0 else []
        used = None
        for device in devices:
            height = node.getblockcount()
            result = self.miner("--device", "gpu", "--device-index", device, "--lane", "hashcash", "--blocks", 1)
            if result.returncode == 0:
                used = device
                assert_equal(node.getblockcount(), height + 1)
                self.check_block(height + 1, "hashcash", ())
                break
            # Only a device that cannot be set up may be passed over. One that
            # runs the miner and computes wrong results is a failure.
            assert_equal(result.returncode, 1)
            assert any(reason in result.stdout for reason in OPENCL_SETUP_ERRORS), result.stdout
            assert_equal(node.getblockcount(), height)
        if used is None:
            self.log.warning("No usable OpenCL device ({}): the OpenCL engine was not exercised".format(
                listing.stdout.strip().splitlines()[-1] if listing.stdout.strip() else "none listed"))
        else:
            self.log.info("Using OpenCL device {}".format(next(line for line in listing.stdout.splitlines() if line.startswith(used + ":"))))
            transaction = wallet.send_self_transfer(from_node=node)
            self.fees[transaction["txid"]] = int(node.getmempoolentry(transaction["txid"])["fee"] * 100000000)
            self.mine("post", 1, "--device", "gpu", "--device-index", used, "--post-size", 10, expected_txids=[transaction["txid"]])
            self.mine("hashcash", 1, "--device", "gpu", "--device-index", used)

        self.log.info("A restarted node accepts the miner's chain again")
        tip = node.getbestblockhash()
        self.restart_node(0, self.extra_args[0] + ["-reindex"])
        self.wait_until(lambda: node.getbestblockhash() == tip)


if __name__ == '__main__':
    MinerTest().main()