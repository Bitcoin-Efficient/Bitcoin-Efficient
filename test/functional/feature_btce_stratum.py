#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test the stratum server, contrib/btce/btce-stratum.py.

The server is run as a separate program against a node. This test plays the
miners: it speaks the stratum protocol, builds block headers from the work it
is sent with code of its own, and searches them on the CPU. The node decides
whether the blocks the server passes on are valid.
"""
import glob
import hashlib
import json
import math
import os
import socket
import struct
import subprocess
import sys
import time

from test_framework import pocp
from test_framework.address import program_to_witness
from test_framework.messages import CBlock, FromHex, hash256, uint256_from_compact
from test_framework.script import CScript
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, p2p_port, rpc_port
from test_framework.wallet import MiniWallet

FORK = 120
CREATOR_SCRIPT = bytes.fromhex("0014") + bytes(range(20))
ROLLING_MASK = 0x1fffe000
WINDOW = 600  # The time window of the block target in regtest, from the first block above the fork
DIFFICULTY_1_TARGET = 0xffff << 208
# A share target of 2^246: about a thousand attempts for a share, and a block
# takes about 2^17 with -pocpretarget.
SHARE_TARGET = 1 << 246
DIFFICULTY = DIFFICULTY_1_TARGET / SHARE_TARGET
TAG = b"/btce-stratum/"

ERROR_OTHER = 20
ERROR_STALE = 21
ERROR_DUPLICATE = 22
ERROR_LOW_DIFFICULTY = 23
ERROR_UNAUTHORIZED = 24
ERROR_NOT_SUBSCRIBED = 25


def share_target(difficulty):
    return min((1 << 256) - 1, int(DIFFICULTY_1_TARGET / difficulty))


def previous_of(job):
    """The previous block hash of a job, as the node writes hashes."""
    swapped = bytes.fromhex(job[1])
    return b"".join(swapped[i:i + 4][::-1] for i in range(0, 32, 4))[::-1].hex()


def search(prefix, above, upto):
    """A nonce for which the header's hash, as a number, is above `above` and at most `upto`."""
    first = hashlib.sha256(prefix[:64])
    tail = prefix[64:]
    for nonce in range(1 << 32):
        h = first.copy()
        h.update(tail + struct.pack("<I", nonce))
        if above < int.from_bytes(hashlib.sha256(h.digest()).digest(), "little") <= upto:
            return nonce
    raise AssertionError("no nonce found")


class Miner:
    """A stratum client, as far as this test needs one."""
    def __init__(self, port):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=60)
        self.buffer = b""
        self.count = 0
        self.difficulty = None
        self.difficulties = []
        self.job = None
        self.jobs = {}
        self.job_difficulty = {}
        self.extranonce1 = None
        self.worker = None

    def close(self):
        self.sock.close()

    def read(self, timeout=60):
        """The next message, or None if none arrives in time. EOFError once the server has closed the connection."""
        deadline = time.time() + timeout
        while b"\n" not in self.buffer:
            remaining = deadline - time.time()
            if remaining <= 0:
                return None
            self.sock.settimeout(remaining)
            try:
                data = self.sock.recv(65536)
            except socket.timeout:
                return None
            except ConnectionError:
                raise EOFError
            if not data:
                raise EOFError
            self.buffer += data
        line, _, self.buffer = self.buffer.partition(b"\n")
        return json.loads(line.decode())

    def note(self, message):
        assert_equal(message["id"], None)
        if message["method"] == "mining.set_difficulty":
            self.difficulty = message["params"][0]
            self.difficulties.append(self.difficulty)
        elif message["method"] == "mining.set_extranonce":
            self.extranonce1 = bytes.fromhex(message["params"][0])
            assert_equal(message["params"][1], 8)
        elif message["method"] == "mining.notify":
            self.job = message["params"]
            self.jobs[self.job[0]] = self.job
            self.job_difficulty[self.job[0]] = self.difficulty
        else:
            raise AssertionError("unexpected message {}".format(message))

    def request(self, method, *params):
        self.count += 1
        try:
            self.sock.sendall((json.dumps({"id": self.count, "method": method, "params": list(params)}) + "\n").encode())
        except ConnectionError:
            raise EOFError
        while True:
            message = self.read()
            assert message is not None, "no answer to {}".format(method)
            if message.get("id") == self.count:
                return message["result"], message["error"]
            self.note(message)

    def listen(self, seconds):
        """Take in whatever the server sends during this time."""
        deadline = time.time() + max(seconds, 0.05)
        while time.time() < deadline:
            message = self.read(deadline - time.time())
            if message is not None:
                self.note(message)

    def wait_job(self, test, timeout=60):
        deadline = time.time() + timeout
        while self.job is None or not test(self.job):
            message = self.read(deadline - time.time())
            assert message is not None, "the expected work did not arrive"
            self.note(message)
        return self.job

    def login(self, name, password="x", session=None, agent="feature_btce_stratum/1.0"):
        result, error = self.request("mining.subscribe", agent, *([session] if session else []))
        assert_equal(error, None)
        assert_equal([entry[0] for entry in result[0]], ["mining.set_difficulty", "mining.notify"])
        assert_equal(result[2], 8)
        self.extranonce1 = bytes.fromhex(result[1])
        assert_equal(len(self.extranonce1), 4)
        assert_equal(self.request("mining.authorize", name, password), (True, None))
        self.worker = name
        self.wait_job(lambda job: True)
        return self

    def header(self, job, extranonce2, block_time=None, version=None):
        """The first 76 bytes of the block header this miner would search, and its coinbase transaction."""
        coinbase = bytes.fromhex(job[2]) + self.extranonce1 + extranonce2 + bytes.fromhex(job[3])
        root = hash256(coinbase)
        for sibling in job[4]:
            root = hash256(root + bytes.fromhex(sibling))
        swapped = bytes.fromhex(job[1])
        previous = b"".join(swapped[i:i + 4][::-1] for i in range(0, 32, 4))
        version = int(job[5], 16) if version is None else version
        block_time = int(job[7], 16) if block_time is None else block_time
        return struct.pack("<I", version) + previous + root + struct.pack("<II", block_time, int(job[6], 16)), coinbase

    def submit(self, job, extranonce2, nonce, block_time=None, version_bits=None, worker=None):
        params = [self.worker if worker is None else worker, job[0], extranonce2.hex(),
                  job[7] if block_time is None else "{:08x}".format(block_time), "{:08x}".format(nonce)]
        if version_bits is not None:
            params.append("{:08x}".format(version_bits))
        return self.request("mining.submit", *params)

    def share(self, job=None, above=None, upto=None, **kwargs):
        """Find and submit a share. By default it meets the job's share target and is not a block."""
        job = job or self.job
        extranonce2 = os.urandom(8)
        version = None
        if kwargs.get("version_bits") is not None:
            version = (int(job[5], 16) & ~ROLLING_MASK) | kwargs["version_bits"]
        prefix, _ = self.header(job, extranonce2, block_time=kwargs.get("block_time"), version=version)
        network = uint256_from_compact(int(job[6], 16))
        upto = share_target(self.job_difficulty[job[0]]) if upto is None else upto
        nonce = search(prefix, min(network, upto - 1) if above is None else above, upto)
        return self.submit(job, extranonce2, nonce, **kwargs), (job, extranonce2, nonce)


class StratumTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        # With -pocpretarget a block takes about 2^17 attempts instead of two,
        # so that a share need not be a block.
        self.node_args = ["-btceforkheight={}".format(FORK), "-btcecreatorscript={}".format(CREATOR_SCRIPT.hex()), "-pocpretarget"]
        self.extra_args = [self.node_args]

    def server_command(self, *options, credentials=None):
        node = self.nodes[0]
        credentials = credentials or ["--rpccookiefile", os.path.join(node.datadir, self.chain, ".cookie")]
        return [sys.executable, os.path.join(self.config["environment"]["SRCDIR"], "contrib", "btce", "btce-stratum.py"),
                "--listen", "127.0.0.1", "--rpcurl", "http://127.0.0.1:{}".format(rpc_port(0))] + credentials + [str(option) for option in options]

    def start_server(self, index, *options):
        """Start a server and wait until it accepts connections. Returns its port."""
        port = p2p_port(4 + index)
        log_path = os.path.join(self.options.tmpdir, "stratum-{}.log".format(index))
        log_file = open(log_path, "w", encoding="utf8")
        process = subprocess.Popen(self.server_command("--port", port, "--refresh", 2, "--poll", 0.1, "--block-dir", self.options.tmpdir, *options),
                                   stdout=log_file, stderr=subprocess.STDOUT)
        self.servers.append((process, log_file, log_path))
        for _ in range(300):
            assert process.poll() is None, "the server stopped: {}".format(self.server_log(index))
            try:
                socket.create_connection(("127.0.0.1", port), timeout=1).close()
                return port
            except OSError:
                time.sleep(0.1)
        raise AssertionError("the server does not listen")

    def server_log(self, index=0):
        with open(self.servers[index][2], encoding="utf8") as f:
            return f.read()

    def pinned(self):
        """Options that keep the share difficulty where this test wants it."""
        return ["--start-difficulty", repr(DIFFICULTY), "--min-difficulty", repr(DIFFICULTY), "--max-difficulty", repr(DIFFICULTY)]

    def current_job(self, miner):
        tip = self.nodes[0].getbestblockhash()
        return miner.wait_job(lambda job: previous_of(job) == tip)

    def mine_block(self, miner, version_bits=None, job=None, expected_txids=(), block_time=None):
        """Have a miner find a block and check what the node made of it."""
        node = self.nodes[0]
        height = node.getblockcount()
        job = job or self.current_job(miner)
        extranonce2 = os.urandom(8)
        version = int(job[5], 16)
        if version_bits is not None:
            version = (version & ~ROLLING_MASK) | version_bits
        prefix, coinbase = miner.header(job, extranonce2, block_time=block_time, version=version)
        nonce = search(prefix, -1, uint256_from_compact(int(job[6], 16)))
        assert_equal(miner.submit(job, extranonce2, nonce, block_time=block_time, version_bits=version_bits), (True, None))
        block_hash = hash256(prefix + struct.pack("<I", nonce))[::-1].hex()
        assert_equal(node.getbestblockhash(), block_hash)
        assert_equal(node.getblockcount(), height + 1)

        block = FromHex(CBlock(), node.getblock(block_hash, 0))
        assert_equal(block.vtx[0].serialize_without_witness(), coinbase)
        assert_equal(block.nVersion & 0xffffffff, version)
        script_sig = block.vtx[0].vin[0].scriptSig
        # Regtest asks for the height in the coinbase only from block 500; the main network always does.
        assert script_sig.startswith(CScript([height + 1]))
        assert miner.extranonce1 + extranonce2 in script_sig
        assert script_sig.endswith(bytes([len(TAG)]) + TAG)
        outputs = block.vtx[0].vout
        assert_equal(outputs[0].scriptPubKey, miner.script)
        total = sum(out.nValue for out in outputs)
        # Nothing of the subsidy and fees is left unclaimed.
        assert_equal(total, (50 * 100000000 >> ((height + 1) // 150)) + sum(self.fees[txid] for txid in expected_txids))
        if height + 1 > FORK:
            assert_equal(node.getblockheader(block_hash)["algo"], "hashcash")
            # The server pays the creator exactly the share, out of the whole payout.
            assert_equal(outputs[1].scriptPubKey, CREATOR_SCRIPT)
            assert_equal(outputs[1].nValue, pocp.creator_share(total))
            assert_equal(outputs[0].nValue, total - pocp.creator_share(total))
        else:
            assert all(out.scriptPubKey != CREATOR_SCRIPT for out in outputs)
        for txid in expected_txids:
            assert txid in node.getblock(block_hash)["tx"]
        return block_hash

    def miner_for(self, port, address, worker="", password="x"):
        miner = Miner(port)
        miner.script = bytes.fromhex(self.nodes[0].validateaddress(address)["scriptPubKey"])
        return miner.login(address + worker, password)

    def spend(self, count):
        txids = []
        for _ in range(count):
            txid = self.wallet.send_self_transfer(from_node=self.nodes[0])["txid"]
            self.fees[txid] = int(self.nodes[0].getmempoolentry(txid)["fee"] * 100000000)
            assert self.fees[txid] > 0
            txids.append(txid)
        return txids

    def run_test(self):
        self.servers = []
        try:
            self.run_checks()
        finally:
            for process, log_file, _ in self.servers:
                if process.poll() is None:
                    process.kill()
                    process.wait()
                log_file.close()

    def run_checks(self):
        node = self.nodes[0]
        self.wallet = MiniWallet(node)
        self.wallet.generate(8)
        node.generatetoaddress(FORK - 10, node.get_deterministic_priv_key().address)
        self.fees = {}
        address_a = program_to_witness(0, bytes(range(100, 120)))
        address_b = node.get_deterministic_priv_key().address
        address_quantum = program_to_witness(2, bytes(range(200, 232)))

        self.log.info("The server refuses to start without access to the node")
        result = subprocess.run(self.server_command("--port", p2p_port(4), credentials=["--rpcuser", "x", "--rpcpassword", "y"]),
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True, timeout=60)
        assert_equal(result.returncode, 1)
        assert "refused the RPC credentials" in result.stdout
        result = subprocess.run(self.server_command("--start-difficulty", 1, "--min-difficulty", 2),
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True, timeout=60)
        assert_equal(result.returncode, 1)
        assert "--min-difficulty <= --start-difficulty" in result.stdout

        port = self.start_server(0, *self.pinned())

        self.log.info("A miner's user name must be an address of the node's network")
        miner = Miner(port)
        result, error = miner.request("mining.subscribe", "feature_btce_stratum/1.0")
        assert_equal(error, None)
        for name in ("someone", "btce1qw508d6qejxtdg4y5r3zarvary0c5xw7kxxxxxx", address_a[:-1] + ("q" if address_a[-1] != "q" else "p"), "", 5):
            result, error = miner.request("mining.authorize", name, "x")
            assert_equal(result, False)
            assert_equal(error[0], ERROR_UNAUTHORIZED if isinstance(name, str) else ERROR_OTHER)
        assert_equal(miner.read(0.5), None)
        miner.close()

        self.log.info("Work is sent after the miner has subscribed and named its address")
        a = self.miner_for(port, address_a, ".rig1")
        job = a.job
        # Here a block is easier to find than a share at the server's difficulty. The miner
        # is given the block's difficulty: it reports nothing that does not meet its share target.
        assert uint256_from_compact(int(job[6], 16)) > SHARE_TARGET
        assert_equal(a.difficulties, [DIFFICULTY_1_TARGET / uint256_from_compact(int(job[6], 16))])
        assert_equal(job[8], True)
        assert_equal([len(job[1]), len(job[5]), len(job[6]), len(job[7])], [64, 8, 8, 8])
        assert_equal(previous_of(job), node.getbestblockhash())
        assert_equal(job[6], node.getblocktemplate({"rules": ["segwit"]})["bits"])
        self.log.info("Refreshing work at the same tip does not clear the miner")
        deadline = time.time() + 10
        while time.time() < deadline:
            a.listen(0.2)
            if a.job[8] is False:
                break
        assert_equal(a.job[8], False)

        self.log.info("Below the fork height the server produces Bitcoin-style blocks")
        assert node.getblockcount() < FORK
        self.mine_block(a)
        self.mine_block(a)
        assert_equal(node.getblockcount(), FORK)
        assert_equal(node.getblockchaininfo()["btcefork"]["active"], True)

        self.log.info("Above it, blocks pay the miner and the launch share, with transactions from the node")
        self.mine_block(a)
        assert_equal(a.difficulties[-1], DIFFICULTY)
        assert_equal(len(a.difficulties), 2)
        txids = self.spend(1)
        job = a.wait_job(lambda job: len(job[4]) == 1 and previous_of(job) == node.getbestblockhash())
        self.mine_block(a, job=job, expected_txids=txids)
        txids = self.spend(4)
        job = a.wait_job(lambda job: len(job[4]) == 3 and previous_of(job) == node.getbestblockhash())
        self.mine_block(a, job=job, expected_txids=txids)
        assert_equal(node.getrawmempool(), [])
        assert "accepted, paying {}".format(address_a) in self.server_log()

        self.log.info("A share that is not a block is counted and nothing more")
        height = node.getblockcount()
        job = self.current_job(a)
        network = uint256_from_compact(int(job[6], 16))
        assert network < SHARE_TARGET
        (result, error), (job, extranonce2, nonce) = a.share(job)
        assert_equal((result, error), (True, None))
        assert_equal(node.getblockcount(), height)

        self.log.info("Shares the server must refuse")
        assert_equal(a.submit(job, extranonce2, nonce)[1][0], ERROR_DUPLICATE)
        assert_equal(a.share(job, above=SHARE_TARGET, upto=(1 << 256) - 1)[0][1][0], ERROR_LOW_DIFFICULTY)
        assert_equal(a.share(job, block_time=int(job[7], 16) - 1)[0], (True, None))
        assert_equal(a.share(job, block_time=int(job[7], 16) - 90)[0], (True, None))
        assert_equal(a.share(job, block_time=int(job[7], 16) - 7001)[0][1][0], ERROR_OTHER)
        assert_equal(a.share(job, block_time=int(job[7], 16) + 7001)[0][1][0], ERROR_OTHER)
        assert_equal(a.share(job, worker=address_a + ".other")[0][1][0], ERROR_UNAUTHORIZED)
        assert_equal(a.share(job, version_bits=0x2000)[0][1][0], ERROR_OTHER)
        unknown = list(job)
        unknown[0] = "none"
        assert_equal(a.submit(unknown, extranonce2, nonce + 1)[1][0], ERROR_STALE)
        assert_equal(a.request("mining.submit", a.worker, job[0], extranonce2.hex()[:14], job[7], "00000000")[1][0], ERROR_OTHER)
        assert_equal(a.request("mining.submit", a.worker, job[0], extranonce2.hex(), job[7], "-1234567")[1][0], ERROR_OTHER)
        assert_equal(a.request("mining.submit", a.worker, job[0], extranonce2.hex(), job[7], 5)[1][0], ERROR_OTHER)
        assert_equal(a.request("mining.submit", a.worker)[1][0], ERROR_OTHER)
        assert_equal(node.getblockcount(), height)
        # A time moved forward within the limit is taken.
        assert_equal(a.share(job, block_time=int(job[7], 16) + 30)[0], (True, None))

        self.log.info("A block found elsewhere makes the miners' work stale")
        node.generatetoaddress(1, address_b)
        new = self.current_job(a)
        assert_equal(new[8], True)
        assert_equal(a.submit(job, extranonce2, nonce + 1)[1][0], ERROR_STALE)
        assert_equal(a.share(new)[0], (True, None))

        self.log.info("Each miner is paid at its own address")
        b = self.miner_for(port, address_b)
        assert b.extranonce1 != a.extranonce1
        assert b.script != a.script
        self.mine_block(b)
        self.mine_block(a)
        quantum = self.miner_for(port, address_quantum, ".farm")
        assert_equal(quantum.script.hex(), "5220" + bytes(range(200, 232)).hex())
        self.mine_block(quantum)
        quantum.close()
        assert_equal(b.request("mining.authorize", address_b + ".second", "x"), (True, None))
        result, error = b.request("mining.authorize", address_a, "x")
        assert_equal((result, error[0]), (False, ERROR_UNAUTHORIZED))
        assert_equal(b.share(self.current_job(b), worker=address_b + ".second")[0], (True, None))

        self.log.info("Work stays valid on another connection that mines to the same address")
        # A rental service's proxy reconnects, and passes on shares for work it was sent before.
        job = self.current_job(a)
        again = self.miner_for(port, address_a, ".rig2")
        assert again.extranonce1 != a.extranonce1
        assert not set(again.jobs) & set(a.jobs)
        extranonce2 = os.urandom(8)
        prefix, _ = a.header(job, extranonce2)
        upto = share_target(a.job_difficulty[job[0]])
        nonce = search(prefix, min(uint256_from_compact(int(job[6], 16)), upto - 1), upto)
        assert_equal(again.submit(job, extranonce2, nonce), (True, None))
        # It counts once, on whichever connection it arrives.
        assert_equal(a.submit(job, extranonce2, nonce)[1][0], ERROR_DUPLICATE)
        # A connection that mines to another address cannot use it.
        assert_equal(b.submit(job, extranonce2, nonce + 1)[1][0], ERROR_STALE)
        # A block found that way pays the address the work was sent for.
        nonce = search(prefix, -1, uint256_from_compact(int(job[6], 16)))
        assert_equal(again.submit(job, extranonce2, nonce), (True, None))
        block_hash = hash256(prefix + struct.pack("<I", nonce))[::-1].hex()
        assert_equal(node.getbestblockhash(), block_hash)
        assert_equal(FromHex(CBlock(), node.getblock(block_hash, 0)).vtx[0].vout[0].scriptPubKey, a.script)
        again.close()

        self.log.info("A miner that reconnects and names its session keeps its extranonce")
        gone = self.miner_for(port, address_a, ".rig3")
        session = gone.extranonce1.hex()
        gone.close()
        back = Miner(port)
        back.script = a.script
        back.login(address_a + ".rig3", session=session)
        assert_equal(back.extranonce1.hex(), session)
        self.mine_block(back)
        # Also while another connection is working with it: a rental proxy that reconnects
        # for the same rig before its earlier connection has gone must get its extranonce
        # back, or the rig's shares could not be checked. Both connections can submit.
        assert_equal(back.share(self.current_job(back))[0], (True, None))
        other = Miner(port)
        other.script = a.script
        other.login(address_a + ".rig4", session=session)
        assert_equal(other.extranonce1.hex(), session)
        assert_equal(other.share(self.current_job(other))[0], (True, None))
        assert_equal(back.share(self.current_job(back))[0], (True, None))
        # Something that is not a session name is ignored.
        odd = Miner(port)
        assert_equal(odd.request("mining.subscribe", "x/1.0", "not a session")[1], None)
        for miner in (back, other, odd):
            miner.close()

        self.log.info("Version rolling leaves the bits that name the lane alone")
        roller = Miner(port)
        result, error = roller.request("mining.configure", ["version-rolling", "minimum-difficulty"],
                                       {"version-rolling.mask": "ffffffff", "version-rolling.min-bit-count": 2})
        assert_equal(error, None)
        assert_equal(result, {"version-rolling": True, "version-rolling.mask": "{:08x}".format(ROLLING_MASK), "minimum-difficulty": False})
        roller.script = b.script
        roller.login(address_b + ".roller")
        block_hash = self.mine_block(roller, version_bits=0x00a02000)
        assert_equal(node.getblockheader(block_hash)["version"] & ROLLING_MASK, 0x00a02000)
        job = self.current_job(roller)
        for outside in (0x100, 0xf00, 0x20000000, 0x1000, 1):
            result, error = roller.share(job, version_bits=outside)[0]
            assert_equal((result, error[0]), (False, ERROR_OTHER))
        assert_equal(roller.share(job, version_bits=ROLLING_MASK)[0], (True, None))
        assert_equal(roller.share(job, version_bits=0)[0], (True, None))
        narrow = Miner(port)
        assert_equal(narrow.request("mining.configure", ["version-rolling"], {"version-rolling.mask": "00c00300"})[0],
                     {"version-rolling": True, "version-rolling.mask": "00c00000"})
        assert_equal(narrow.request("mining.configure", ["version-rolling"], {"version-rolling.mask": "00000f00"})[0],
                     {"version-rolling": False, "version-rolling.mask": "00000000"})
        assert_equal(narrow.request("mining.configure", ["version-rolling"], {"version-rolling.mask": "zz"})[1][0], ERROR_OTHER)
        dict_config = narrow.request("mining.configure",
                     {"version-rolling.mask": "1fffe000",
                      "subscribe-extranonce": True,
                      "minimum-difficulty.value": 1000000})[0]
        assert_equal(dict_config, {"version-rolling": True,
                                   "version-rolling.mask": "{:08x}".format(ROLLING_MASK),
                                   "subscribe-extranonce": True,
                                   "minimum-difficulty": True})
        assert_equal(narrow.request("mining.configure", ["subscribe-extranonce"], {"version-rolling.mask": "1fffe000"})[0],
                     {"subscribe-extranonce": True})
        assert_equal(narrow.request("mining.configure",
                     ["version-rolling", "subscribe-extranonce"],
                     {"version-rolling.mask": "1fffe000", "version-rolling.min-bit-count": 16})[0],
                     {"version-rolling": True, "version-rolling.mask": "1fffe000", "subscribe-extranonce": True})
        subscribed = narrow.request("mining.subscribe", "braiins/hashpower")
        assert_equal(subscribed[1], None)
        # The extranonce notification follows the answer the miner is waiting for.
        narrow.listen(0.5)
        assert_equal(narrow.extranonce1.hex(), subscribed[0][1])
        narrow.close()
        mrr = Miner(port)
        mrr.script = a.script
        mrr.login(address_a + ".mrr", agent="whatsminer/v1.1")
        # The MiningRigRentals proxy suggests a difficulty after it has been given work and
        # waits for the pool to confirm the difficulty in force before the rig gets the job.
        jobs_before, difficulties_before = len(mrr.jobs), len(mrr.difficulties)
        assert_equal(mrr.request("mining.suggest_difficulty", DIFFICULTY / 64), (True, None))
        mrr.listen(1)
        assert_equal(mrr.difficulties[difficulties_before:], [DIFFICULTY])
        assert len(mrr.jobs) > jobs_before
        mrr_job = self.current_job(mrr)
        assert_equal(mrr.share(mrr_job, block_time=int(mrr_job[7], 16) - 7001)[0], (True, None))
        mrr.close()
        roller.close()

        self.log.info("Requests the server does not know, or cannot read")
        assert_equal(a.request("mining.nonsense", 1, 2), (None, [ERROR_OTHER, "Unknown method", None]))
        assert_equal(a.request("mining.extranonce.subscribe"), (True, None))
        assert_equal(a.request("mining.get_transactions"), ([], None))
        early = Miner(port)
        assert_equal(early.request("mining.authorize", address_a, "x"), (True, None))
        assert_equal(early.request("mining.submit", address_a, "1", "00" * 8, "00000000", "00000000")[1][0], ERROR_NOT_SUBSCRIBED)
        assert_equal(early.read(0.5), None)
        early.close()
        for garbage in (b"hello\n", b"[1, 2]\n", b'{"id": 1, "method": "mining.subscribe", "params": [\n', b"x" * 10000 + b"\n", b"\xff\xfe\n"):
            raw = Miner(port)
            raw.sock.sendall(garbage)
            try:
                assert_equal(raw.read(10), None)
                raise AssertionError("the server kept a connection that sent {}".format(garbage[:20]))
            except EOFError:
                pass
            raw.close()
        assert_equal(a.share(self.current_job(a))[0], (True, None))

        self.log.info("The server and its miners outlast a node that is restarted")
        job = self.current_job(a)
        height = node.getblockcount()
        started = time.time()
        self.stop_node(0)
        # The server does not hold the node up: a node waits half a minute for a connection left open.
        assert time.time() - started < 15
        assert_equal(a.share(job)[0], (True, None))
        # A block found while the node is away is kept in a file.
        extranonce2 = os.urandom(8)
        prefix, _ = a.header(job, extranonce2)
        nonce = search(prefix, -1, uint256_from_compact(int(job[6], 16)))
        assert_equal(a.submit(job, extranonce2, nonce), (True, None))
        block_hash = hash256(prefix + struct.pack("<I", nonce))[::-1].hex()
        files = glob.glob(os.path.join(self.options.tmpdir, "btce-stratum-block-*.hex"))
        assert_equal([os.path.basename(path) for path in files], ["btce-stratum-block-{}.hex".format(block_hash)])
        late = Miner(port)
        late.request("mining.subscribe")
        try:
            late.request("mining.authorize", program_to_witness(0, bytes(range(50, 70))), "x")
            raise AssertionError("a miner was let in although its address could not be checked")
        except EOFError:
            pass
        self.start_node(0, self.node_args)
        node = self.nodes[0]
        assert_equal(node.getblockcount(), height)
        with open(files[0], encoding="utf8") as f:
            kept = f.read().strip()
        # The block is complete as written: submitblock would add a missing witness reserved value.
        assert_equal(FromHex(CBlock(), kept).vtx[0].wit.vtxinwit[0].scriptWitness.stack, [bytes(32)])
        assert_equal(node.submitblock(kept), None)
        assert_equal(node.getbestblockhash(), block_hash)
        self.mine_block(a)
        self.mine_block(b)
        log = self.server_log()
        assert "is the node running?" in log or "Cannot reach the node" in log
        assert "the node gives out work again" in log

        self.log.info("While the chain waits for a block, the target depends on the block's time, by time windows")
        # Work carries the first time of the node's current window; its target holds for the whole window.
        mock = int(time.time()) + 3 * 3600
        mock -= mock % WINDOW
        node.setmocktime(mock + 1)
        first = a.wait_job(lambda job: int(job[7], 16) == mock)
        assert_equal(node.getblocktemplate({"rules": ["segwit"]})["pocp"]["timewindow"], WINDOW)
        node.setmocktime(mock + WINDOW)
        second = a.wait_job(lambda job: int(job[7], 16) == mock + WINDOW)
        # A new window at the same tip is new work that miners must take up, so that a time they
        # roll forward does not leave the window the old work's target holds for.
        assert_equal(second[8], True)
        assert_equal(previous_of(second), previous_of(first))
        assert uint256_from_compact(int(second[6], 16)) > uint256_from_compact(int(first[6], 16))
        # Work that was sent earlier stays valid: a block's target goes by the time in the block,
        # anywhere in the work's window.
        self.mine_block(a, job=first, block_time=mock + WINDOW - 1)

        mock += 4 * 3600
        node.setmocktime(mock)
        job = a.wait_job(lambda job: int(job[7], 16) == mock)
        height = node.getblockcount()
        # A miner that moves the time out of the window meets the share target, but its block has the wrong target for its time.
        (result, error), _ = a.share(job, above=-1, upto=uint256_from_compact(int(job[6], 16)), block_time=mock + WINDOW)
        assert_equal((result, error), (True, None))
        assert_equal(node.getblockcount(), height)
        log = self.server_log()
        assert "was not accepted: bad-diffbits" in log
        assert "outside the time window" in log
        self.mine_block(a, job=self.current_job(a))

        self.log.info("The share difficulty follows the miner, unless the miner fixes it")
        port = self.start_server(1, "--start-difficulty", repr(DIFFICULTY), "--min-difficulty", repr(DIFFICULTY / 1024),
                                 "--max-difficulty", repr(DIFFICULTY * 1024), "--share-interval", 0.2)
        fixed = self.miner_for(port, address_a, password="x,d={!r}".format(2 * DIFFICULTY))
        assert_equal(fixed.difficulties, [2 * DIFFICULTY])
        suggested = Miner(port)
        assert_equal(suggested.request("mining.suggest_difficulty", 3 * DIFFICULTY), (True, None))
        assert_equal(suggested.request("mining.suggest_difficulty", 0)[1][0], ERROR_OTHER)
        assert_equal(suggested.request("mining.suggest_difficulty", "many")[1][0], ERROR_OTHER)
        suggested.script = a.script
        suggested.login(address_a)
        assert_equal(suggested.difficulties, [3 * DIFFICULTY])
        suggested.close()

        varied = self.miner_for(port, address_b)
        assert_equal(varied.difficulties, [DIFFICULTY])

        def hurry(miner, limit):
            """Send shares one after the other until the server changes the difficulty, or `limit` of them."""
            for _ in range(limit):
                # The newest work, at whatever difficulty it came with.
                miner.listen(0)
                assert_equal(miner.share(self.current_job(miner))[0], (True, None))
                if len(miner.difficulties) > 1:
                    break

        hurry(varied, 5000)
        # Shares came far faster than one in 0.2 s, so the difficulty went up, by no more than a factor of four at once.
        assert_equal(len(varied.difficulties), 2)
        raised = varied.difficulties[1]
        assert DIFFICULTY < raised <= 2.0 ** round(math.log2(4 * DIFFICULTY))
        assert_equal(raised, 2.0 ** round(math.log2(raised)))
        # Work sent before the change keeps the difficulty it was sent with.
        new = self.current_job(varied)
        assert_equal(varied.job_difficulty[new[0]], raised)
        old = varied.jobs[next(job_id for job_id, difficulty in varied.job_difficulty.items() if difficulty == DIFFICULTY)]
        between = dict(above=max(share_target(raised), uint256_from_compact(int(new[6], 16))), upto=SHARE_TARGET)
        assert_equal(varied.share(new, **between)[0][1][0], ERROR_LOW_DIFFICULTY)
        assert_equal(varied.share(old, **between)[0], (True, None))
        # A miner that falls silent is given easier work, and so is one that never sent a share.
        quiet = self.miner_for(port, address_b)
        deadline = time.time() + 30
        while (len(varied.difficulties) < 3 or len(quiet.difficulties) < 2) and time.time() < deadline:
            varied.listen(0.2)
            quiet.listen(0.2)
        assert_equal(varied.difficulties[2], raised / 4)
        # The server rounds a difficulty it chooses to a power of two.
        assert_equal(quiet.difficulties[:2], [DIFFICULTY, 2.0 ** round(math.log2(DIFFICULTY / 4))])
        quiet.close()
        hurry(fixed, 40)
        fixed.listen(0.5)
        assert_equal(fixed.difficulties, [2 * DIFFICULTY])
        fixed.close()
        varied.close()

        self.log.info("Limits on connections")
        port = self.start_server(2, *self.pinned(), "--max-connections", 2, "--idle-timeout", 1.5)
        # start_server tried the port with a connection of its own, which the server has to see closed first.
        time.sleep(0.5)
        first, second = Miner(port), Miner(port)
        assert_equal(first.request("mining.subscribe")[1], None)
        assert_equal(second.request("mining.subscribe")[1], None)
        third = Miner(port)
        try:
            third.request("mining.subscribe")
            raise AssertionError("a third miner was let in")
        except EOFError:
            pass
        for silent in (first, second):
            try:
                assert_equal(silent.read(10), None)
                raise AssertionError("a silent miner was kept")
            except EOFError:
                pass

        self.log.info("A node that starts from nothing accepts the chain again")
        a.listen(0)
        tip = node.getbestblockhash()
        self.restart_node(0, self.node_args + ["-reindex", "-mocktime={}".format(mock)])
        self.wait_until(lambda: self.nodes[0].getbestblockhash() == tip)

        # While it reindexed the node had other tips, for which the server may have replaced the
        # miners' work. A miner that connects is given the server's current work.
        def settled():
            try:
                probe = self.miner_for(p2p_port(4), address_b)
            except EOFError:
                return False
            probe.close()
            return previous_of(probe.job) == tip

        self.wait_until(settled)
        a.listen(0)
        self.mine_block(a)

        self.log.info("The server stops when asked to")
        process = self.servers[0][0]
        process.terminate()
        if sys.platform == "win32":
            # TerminateProcess gives the server no chance to stop in order.
            process.wait(timeout=30)
            return
        assert_equal(process.wait(timeout=30), 0)
        assert "stopped; " in self.server_log()
        try:
            assert_equal(a.read(10), None)
            raise AssertionError("the server left a connection open")
        except EOFError:
            pass


if __name__ == '__main__':
    StratumTest().main()
