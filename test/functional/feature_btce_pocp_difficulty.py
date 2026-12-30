#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test per-lane Proof of Computation difficulty adjustment.

Regtest keeps both lanes at the minimum difficulty unless -pocpretarget is
given. With it, the target of every block mined here is compared with the
value computed by test_framework/pocp.py from doc/pocp-specification.md, and
the chain work of every block with the work of the hashcash target at its
height and time.
"""
import hashlib
import struct

from test_framework import pocp
from test_framework.messages import CBlockHeader, ToHex
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error

FORK = 10
INITIAL_BITS = 0x1e7fffff
LIMIT = (1 << 255) - 1
LANE_SPACING = 1200
HALF_LIFE = 86400
GRACE = 7200
# Regtest applies the time window from the first block above the fork.
WINDOW = 600
DAY = 86400
LANES = {"hashcash": pocp.ALGO_HASHCASH, "post": pocp.ALGO_POST}


def block_work(bits):
    return (1 << 256) // (pocp.target_from_compact(bits) + 1)


class PoCPDifficultyTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2
        self.extra_args = [["-btceforkheight={}".format(FORK), "-pocpretarget"]] * 2

    def setup_network(self):
        # Node 1 syncs the finished chain; large clock jumps would otherwise
        # make the outcome depend on peer timeouts.
        self.setup_nodes()

    def expected_bits(self, lane, block_time):
        """Target a block of the given lane and time must have on top of the current chain."""
        return pocp.pocp_lane_bits(INITIAL_BITS, LIMIT, self.fork_time, self.times[-1], block_time,
                                   self.lane_blocks[lane], LANE_SPACING, HALF_LIFE, GRACE, WINDOW)

    def expected_target(self, lane, block_time):
        return pocp.target_from_compact(self.expected_bits(lane, block_time))

    def advance_clock(self, seconds):
        self.now += seconds
        for node in self.nodes:
            node.setmocktime(self.now)

    def check_template(self):
        template = self.nodes[0].getblocktemplate({"rules": ["segwit"]})
        curtime = template["curtime"]
        assert_equal(template["bits"], "%08x" % self.expected_bits("hashcash", curtime))
        assert_equal(template["pocp"]["postbits"], "%08x" % self.expected_bits("post", curtime))
        assert_equal(template["pocp"]["bitsmaxtime"], pocp.pocp_bits_max_time(self.times[-1], curtime, GRACE, WINDOW))
        return template

    def mine(self, lane, advance=0):
        node = self.nodes[0]
        self.advance_clock(advance)
        self.check_template()

        block_hash = node.generatetoaddress(1, self.address, 100000000, lane)[0]
        header = node.getblockheader(block_hash)
        bits = self.expected_bits(lane, header["time"])
        assert_equal(header["algo"], lane)
        assert_equal(pocp.version_algo(header["version"]), LANES[lane])
        assert_equal(header["bits"], "%08x" % bits)
        # Every block counts the work of the hashcash lane at its height and time.
        self.chainwork += block_work(self.expected_bits("hashcash", header["time"]))
        assert_equal(int(header["chainwork"], 16), self.chainwork)

        self.times.append(header["time"])
        self.lane_blocks[lane] += 1
        self.targets[lane].append(pocp.target_from_compact(bits))
        return header

    def solved_header(self, block_time, bits):
        """A hashcash header on the tip that satisfies the given target."""
        header = CBlockHeader()
        header.nVersion = 0x20000000
        header.hashPrevBlock = int(self.nodes[0].getbestblockhash(), 16)
        header.hashMerkleRoot = 1
        header.nTime = block_time
        header.nBits = bits
        prefix = header.serialize()[:76]
        target = pocp.target_from_compact(bits)
        for nonce in range(1 << 32):
            digest = hashlib.sha256(hashlib.sha256(prefix + struct.pack("<I", nonce)).digest()).digest()
            if int.from_bytes(digest, "little") <= target:
                header.nNonce = nonce
                return ToHex(header)
        raise AssertionError("no nonce found")

    def run_test(self):
        node = self.nodes[0]
        self.address = node.get_deterministic_priv_key().address
        self.now = node.getblockheader(node.getbestblockhash())["time"]
        for _ in range(FORK):
            self.advance_clock(600)
            node.generatetoaddress(1, self.address)
        fork_block = node.getblockheader(node.getbestblockhash())
        self.chainwork = int(fork_block["chainwork"], 16)
        self.fork_time = fork_block["time"]
        assert_equal(self.fork_time, self.now)
        self.times = [self.fork_time]
        self.lane_blocks = {"hashcash": 0, "post": 0}
        self.targets = {"hashcash": [], "post": []}
        initial_target = pocp.target_from_compact(INITIAL_BITS)

        self.log.info("Both lanes start at their initial target")
        template = self.check_template()
        assert_equal(template["bits"], "%08x" % INITIAL_BITS)
        assert_equal(template["pocp"]["postbits"], "%08x" % INITIAL_BITS)
        assert_equal(template["pocp"]["bitsmaxtime"], pocp.pocp_bits_max_time(self.fork_time, template["curtime"], GRACE, WINDOW))
        self.advance_clock(GRACE)
        template = self.check_template()
        assert_equal(template["bits"], "%08x" % INITIAL_BITS)
        assert_equal(template["pocp"]["postbits"], "%08x" % INITIAL_BITS)

        self.log.info("While no block arrives, both lanes get easier with time")
        self.advance_clock(600)
        template = self.check_template()
        # The targets hold to the end of the ten-minute window the time falls in.
        assert_equal(template["pocp"]["bitsmaxtime"], template["curtime"] - template["curtime"] % WINDOW + WINDOW - 1)
        assert pocp.target_from_compact(int(template["bits"], 16)) > initial_target
        assert pocp.target_from_compact(int(template["pocp"]["postbits"], 16)) > initial_target
        # Four days after the grace period, the target has doubled four times,
        # less the part of the window the block's time is into: the schedule
        # sees the start of the window.
        self.mine("post", advance=4 * DAY - 600)
        assert_equal(self.times[-1], self.fork_time + GRACE + 4 * DAY)
        into_window = self.times[-1] % WINDOW
        assert 0 < into_window < WINDOW
        expected = pocp.pocp_bits(INITIAL_BITS, LIMIT, 4 * DAY - into_window, 0, LANE_SPACING, HALF_LIFE)
        assert_equal(self.targets["post"], [pocp.target_from_compact(expected)])
        assert initial_target << 3 < self.targets["post"][0] < initial_target << 4
        assert_equal(self.expected_bits("hashcash", self.now), self.expected_bits("hashcash", self.now + GRACE))

        self.log.info("The stalled block carries its time forward")
        # Its successors are scheduled by its time: the hashcash lane, still
        # without a block, stays eased, and the PoST lane is one block ahead.
        self.mine("hashcash")
        assert self.targets["hashcash"][0] > initial_target << 4
        assert self.targets["hashcash"][0] < initial_target << 5
        self.mine("post")
        assert self.targets["post"][-1] < self.targets["hashcash"][0]
        assert self.targets["post"][-1] > initial_target << 4

        self.log.info("Blocks faster than the schedule make their own lane harder")
        for _ in range(30):
            self.mine("hashcash")
        targets = self.targets["hashcash"]
        assert all(later < earlier for earlier, later in zip(targets, targets[1:]))
        # 30 further blocks while the clock stands still are 30 * 1200 seconds
        # ahead of schedule: 2^(-30 * 1200 / 86400) is about 0.749.
        assert targets[0] * 73 < targets[-1] * 100 < targets[0] * 77
        # The idle lane does not get harder because the other one is busy.
        post_before = self.expected_target("post", self.now)
        for _ in range(10):
            self.mine("hashcash")
        assert self.expected_target("post", self.now) >= post_before

        self.log.info("A block on schedule keeps its lane's target")
        self.mine("post", advance=3000)
        first = self.mine("hashcash", advance=LANE_SPACING)
        second = self.mine("hashcash", advance=LANE_SPACING)
        assert_equal(first["bits"], second["bits"])
        # Within the grace period a block's target depends on its parent's
        # time, not on its own.
        late = self.mine("hashcash", advance=LANE_SPACING + 600)
        assert_equal(late["bits"], second["bits"])
        assert self.expected_target("hashcash", self.now) > self.targets["hashcash"][-1]
        assert_equal(self.expected_bits("hashcash", self.now), self.expected_bits("hashcash", self.now + GRACE))

        self.log.info("A block later than the grace period is scheduled by its own time")
        parent_time = self.times[-1]
        on_time_bits = self.expected_bits("hashcash", parent_time + GRACE)
        late_time = parent_time + GRACE + DAY
        late_bits = self.expected_bits("hashcash", late_time)
        on_time_target = pocp.target_from_compact(on_time_bits)
        late_target = pocp.target_from_compact(late_bits)
        assert on_time_target * 199 < late_target * 100 < on_time_target * 201
        # The eased target is not valid for a block that claims to be on time,
        assert_raises_rpc_error(-25, "bad-diffbits", node.submitheader, self.solved_header(parent_time + GRACE, late_bits))
        assert_raises_rpc_error(-25, "bad-diffbits", node.submitheader, self.solved_header(parent_time + 600, late_bits))
        # nor is the on-time target valid for a late block: the target is exact
        # for the ten-minute window the block time falls in.
        assert_raises_rpc_error(-25, "bad-diffbits", node.submitheader, self.solved_header(late_time, on_time_bits))
        window_start = late_time - late_time % WINDOW
        assert_equal(self.expected_bits("hashcash", window_start), late_bits)
        assert_equal(self.expected_bits("hashcash", window_start + WINDOW - 1), late_bits)
        assert self.expected_bits("hashcash", window_start - 1) != late_bits
        assert self.expected_bits("hashcash", window_start + WINDOW) != late_bits
        # A block may not buy an easier target with a time further in the
        # future than nodes accept.
        future_time = self.now + 2 * 60 * 60 + 600
        assert_raises_rpc_error(-25, "time-too-new", node.submitheader, self.solved_header(future_time, self.expected_bits("hashcash", future_time)))
        tip = node.getbestblockhash()
        node.submitheader(self.solved_header(parent_time + GRACE, on_time_bits))
        assert_equal(node.getbestblockhash(), tip)
        # Within the window, mining hardware may advance nTime without the
        # target changing: a header at the end of the window is valid with
        # the bits computed at its start.
        self.advance_clock(late_time - self.now)
        node.submitheader(self.solved_header(window_start + WINDOW - 1, late_bits))
        assert_raises_rpc_error(-25, "bad-diffbits", node.submitheader, self.solved_header(window_start + WINDOW, late_bits))
        assert_equal(node.getbestblockhash(), tip)
        header = self.mine("hashcash")
        assert_equal(header["time"], late_time)
        assert_equal(header["bits"], "%08x" % late_bits)

        self.log.info("Mixed lanes and irregular timestamps")
        steps = [("post", 0), ("post", 5), ("hashcash", 1199), ("post", 1200), ("hashcash", 1201), ("hashcash", 86400),
                 ("post", 43200), ("post", 1), ("post", 0), ("hashcash", 7), ("post", 3600), ("hashcash", 600),
                 ("hashcash", 600), ("post", 600), ("post", 2400), ("hashcash", 65536), ("post", 86399), ("hashcash", 86401),
                 ("post", GRACE), ("hashcash", GRACE + 1), ("post", GRACE - 1), ("hashcash", GRACE)]
        for lane, advance in steps:
            self.mine(lane, advance)
        for i in range(24):
            self.mine("post" if i % 4 else "hashcash", advance=(i * 337) % 2000)
        # Neither lane reached a limit, so the arithmetic above was exercised.
        for lane in LANES:
            assert all(1 < target < LIMIT for target in self.targets[lane])
            assert len(set(self.targets[lane])) > len(self.targets[lane]) // 2

        self.log.info("Another node computes the same targets and work")
        self.connect_nodes(0, 1)
        self.sync_blocks()
        tip = node.getbestblockhash()
        assert_equal(self.nodes[1].getbestblockhash(), tip)
        assert_equal(int(self.nodes[1].getblockheader(tip)["chainwork"], 16), self.chainwork)

        self.log.info("Targets are recomputed identically after a reindex")
        self.restart_node(1, self.extra_args[1] + ["-reindex", "-mocktime={}".format(self.now)])
        self.wait_until(lambda: self.nodes[1].getblockcount() == node.getblockcount())
        assert_equal(self.nodes[1].getbestblockhash(), tip)
        assert_equal(int(self.nodes[1].getblockheader(tip)["chainwork"], 16), self.chainwork)
        self.connect_nodes(0, 1)
        self.mine("hashcash", advance=900)
        self.mine("post", advance=3 * DAY)
        self.sync_blocks()
        assert_equal(int(self.nodes[1].getblockchaininfo()["chainwork"], 16), self.chainwork)


if __name__ == '__main__':
    PoCPDifficultyTest().main()