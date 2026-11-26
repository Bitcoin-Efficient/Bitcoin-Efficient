#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test downloading the block chain up to the fork block from Bitcoin nodes.

A node whose chain is below the fork block connects to nodes of the Bitcoin
network (-bitcoinhistory), speaks to them with Bitcoin's message start, and
asks them for headers and blocks up to the fork height and for nothing else.
Here the Bitcoin network is a Python peer that holds a chain mined by node 0,
which runs without a fork, and is given to the nodes under test with
-bitcoinhistorypeer.
"""
import threading
import time

from test_framework.messages import (
    CAddress,
    CBlock,
    CBlockHeader,
    CInv,
    FromHex,
    MSG_BLOCK,
    MSG_TYPE_MASK,
    NODE_NETWORK,
    NODE_NETWORK_LIMITED,
    NODE_WITNESS,
    msg_addr,
    msg_block,
    msg_feefilter,
    msg_getaddr,
    msg_getdata,
    msg_getheaders,
    msg_headers,
    msg_inv,
    msg_mempool,
    msg_sendcmpct,
    msg_sendheaders,
)
from test_framework.p2p import P2PInterface, p2p_lock
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import MAX_NODES, assert_equal, p2p_port

FORK = 160
CHAIN = 190
# While Bitcoin nodes are connected, peers of our own network are asked only
# for the blocks less than this many below the fork block.
OWN_NETWORK_BLOCKS = 100
# What a node sends to a node of the Bitcoin network.
REQUESTS = {"version", "verack", "ping", "pong", "getheaders", "getdata"}


class BitcoinNode(P2PInterface):
    """A node of the Bitcoin network, as far as a node that downloads history can tell."""

    def __init__(self, blocks, *, height=None, serve_headers=True, serve_blocks=True):
        super().__init__()
        self.blocks = blocks  # blocks[i] is the block at height i + 1
        self.by_hash = {block.sha256: block for block in blocks}
        self.height_of = {block.sha256: height for height, block in enumerate(blocks, start=1)}
        self.height = len(blocks) if height is None else height
        self.serve_headers = serve_headers
        self.serve_blocks = serve_blocks
        self.serve_up_to = None
        self.requested = []
        self.held = []

    def on_getheaders(self, message):
        if not self.serve_headers:
            return
        start = 0
        for block_hash in message.locator.vHave:
            if block_hash in self.height_of:
                start = self.height_of[block_hash]
                break
        # Like a Bitcoin node, send what follows, beyond the fork height too.
        self.send_message(msg_headers([CBlockHeader(block) for block in self.blocks[start:start + 2000]]))

    def serves(self, block_hash):
        return self.serve_blocks and (self.serve_up_to is None or self.height_of[block_hash] <= self.serve_up_to)

    def on_getdata(self, message):
        for inv in message.inv:
            assert_equal(inv.type & MSG_TYPE_MASK, MSG_BLOCK)
            self.requested.append(inv.hash)
            if self.serves(inv.hash):
                self.send_message(msg_block(self.by_hash[inv.hash]))
            else:
                self.held.append(inv.hash)

    def release_blocks(self, up_to=None):
        """Send the blocks asked for so far, and from now on, up to a height if one is given."""
        with p2p_lock:
            self.serve_blocks = True
            self.serve_up_to = up_to
            ready = [block_hash for block_hash in self.held if self.serves(block_hash)]
            self.held = [block_hash for block_hash in self.held if not self.serves(block_hash)]
        for block_hash in ready:
            self.send_message(msg_block(self.by_hash[block_hash]))

    def received_types(self):
        with p2p_lock:
            return {msgtype for msgtype, count in self.message_count.items() if count}


class HeadersOnlyPeer(P2PInterface):
    """A peer of our own network that has every header but gives out only some blocks."""

    def __init__(self, blocks, served, answer_getheaders=False):
        super().__init__()
        self.blocks = blocks
        self.by_hash = {block.sha256: block for block in blocks}
        self.height_of = {block.sha256: height for height, block in enumerate(blocks, start=1)}
        self.served = served
        self.answer_getheaders = answer_getheaders
        self.requested = []

    def on_getheaders(self, message):
        if not self.answer_getheaders:
            return
        start = 0
        for block_hash in message.locator.vHave:
            if block_hash in self.height_of:
                start = self.height_of[block_hash]
                break
        self.send_message(msg_headers([CBlockHeader(block) for block in self.blocks[start:]]))

    def on_getdata(self, message):
        for inv in message.inv:
            self.requested.append(inv.hash)
            if inv.hash in self.served:
                self.send_message(msg_block(self.by_hash[inv.hash]))


class BitcoinHistoryTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 4

    def setup_network(self):
        # The nodes stay unconnected: nodes 1 to 3 get their chain from the
        # test's Bitcoin node.
        self.setup_nodes()

    def listen(self, peer, index, services=NODE_NETWORK | NODE_WITNESS, net="mainnet"):
        """Let `peer`, by default a Bitcoin node, take the next connection to the port of `index`."""
        listening = threading.Event()
        peer.peer_accept_connection(connect_cb=lambda address, port: listening.set(), connect_id=index, net=net,
                                    timeout_factor=self.options.timeout_factor, services=services)()
        if isinstance(peer, BitcoinNode):
            peer.on_connection_send_msg.nStartingHeight = peer.height
        assert listening.wait(30)
        return p2p_port(MAX_NODES - index)

    def fork_args(self, index, fork_hash=None):
        return ["-btceforkheight={}".format(FORK), "-btceforkblockhash={}".format(fork_hash or self.fork_hash),
                "-bitcoinhistorypeer=127.0.0.1:{}".format(p2p_port(MAX_NODES - index))]

    def stays_unconnected(self, peer, seconds=7):
        time.sleep(seconds)
        assert not peer.is_connected
        assert_equal(peer.received_types(), set())

    def wait_for_visit(self, peer):
        """Wait until the node has connected to `peer` and has been disconnected again."""
        peer.wait_until(lambda: peer.message_count["version"] > 0 and not peer.is_connected, check_connected=False)

    def run_test(self):
        source, node, strict, mixed = self.nodes
        address = source.get_deterministic_priv_key().address

        self.log.info("Bitcoin's chain: {} blocks, mined by a node without a fork".format(CHAIN))
        hashes = source.generatetoaddress(CHAIN, address)
        blocks = []
        for block_hash in hashes:
            block = FromHex(CBlock(), source.getblock(block_hash, 0))
            block.rehash()
            blocks.append(block)
        self.fork_hash = hashes[FORK - 1]
        up_to_fork = {block.sha256 for block in blocks[:FORK]}

        self.log.info("A node below the fork block connects to the Bitcoin node")
        bitcoin = BitcoinNode(blocks, serve_blocks=False)
        self.listen(bitcoin, 1)
        self.restart_node(1, self.fork_args(1))
        bitcoin.wait_for_connect()
        bitcoin.wait_for_verack()
        bitcoin.sync_with_ping()

        self.log.info("It announces no services and no transaction relay, and is not taken for a Bitcoin node")
        version = bitcoin.last_message["version"]
        assert_equal(version.nServices, 0)
        assert_equal(version.relay, 0)
        assert "BitcoinEfficient" in version.strSubVer
        assert_equal(version.nStartingHeight, 0)
        peer_info = node.getpeerinfo()
        assert_equal(len(peer_info), 1)
        assert_equal(peer_info[0]["connection_type"], "bitcoin-history")
        assert_equal(peer_info[0]["inbound"], False)
        assert_equal(peer_info[0]["relaytxes"], False)

        self.log.info("It takes the headers up to the fork height and asks for those blocks only")
        self.wait_until(lambda: node.getblockchaininfo()["headers"] == FORK)
        bitcoin.wait_until(lambda: len(bitcoin.requested) > 0)
        assert_equal(node.getblockcount(), 0)

        self.log.info("What else a Bitcoin node says is ignored, without disconnecting it")
        above = blocks[FORK + 19]
        addr = CAddress()
        addr.time = int(time.time())
        addr.nServices = NODE_NETWORK | NODE_WITNESS
        addr.ip = "8.8.8.8"
        addr.port = 8333
        addresses = msg_addr()
        addresses.addrs = [addr]
        ask_headers = msg_getheaders()
        ask_headers.locator.vHave = [int(source.getblockhash(0), 16)]
        for message in (msg_sendheaders(), msg_sendcmpct(announce=True, version=2), msg_feefilter(1000), addresses,
                        msg_inv([CInv(MSG_BLOCK, above.sha256)]), msg_headers([CBlockHeader(block) for block in blocks[FORK:FORK + 10]]),
                        msg_headers([CBlockHeader(above)]), msg_block(above), msg_block(blocks[FORK]), ask_headers,
                        msg_getdata([CInv(MSG_BLOCK, blocks[0].sha256)]), msg_mempool(), msg_getaddr()):
            bitcoin.send_message(message)
        bitcoin.sync_with_ping()
        assert_equal(bitcoin.received_types() - REQUESTS, set())
        assert_equal(node.getblockchaininfo()["headers"], FORK)
        assert_equal(max(tip["height"] for tip in node.getchaintips()), FORK)
        assert_equal(node.getnodeaddresses(0), [])
        assert_equal(len(node.getpeerinfo()), 1)

        self.log.info("With the blocks it reaches the fork block and hangs up")
        bitcoin.release_blocks()
        self.wait_until(lambda: node.getblockcount() == FORK)
        bitcoin.wait_for_disconnect()
        assert_equal(node.getbestblockhash(), self.fork_hash)
        assert_equal(node.getchaintips(), [{"height": FORK, "hash": self.fork_hash, "branchlen": 0, "status": "active"}])
        assert_equal(set(bitcoin.requested), up_to_fork)
        assert_equal(len(bitcoin.requested), FORK)
        assert_equal(bitcoin.received_types() - REQUESTS, set())
        self.wait_until(lambda: node.getpeerinfo() == [])
        assert_equal(node.listbanned(), [])

        self.log.info("At the fork block it does not connect to Bitcoin nodes again, also after a restart and a block of its own")
        again = BitcoinNode(blocks)
        self.listen(again, 1)
        self.stays_unconnected(again)
        self.restart_node(1, self.fork_args(1))
        self.stays_unconnected(again)
        own_block = node.generatetoaddress(1, address, 1000000, "hashcash")[0]
        own = FromHex(CBlock(), node.getblock(own_block, 0))
        own.rehash()
        assert_equal(node.getblockcount(), FORK + 1)
        self.stays_unconnected(again, 4)
        assert_equal(node.getpeerinfo(), [])

        self.log.info("A Bitcoin node that has not reached the fork height is of no use")
        behind = BitcoinNode(blocks, height=FORK - 1)
        self.listen(behind, 2)
        with strict.assert_debug_log(["cannot serve the chain up to the fork block"]):
            self.restart_node(2, self.fork_args(2))
            self.wait_for_visit(behind)
        assert_equal(behind.received_types() - {"version", "verack"}, set())

        self.log.info("Nor is one that does not serve the whole chain")
        pruned = BitcoinNode(blocks)
        with strict.assert_debug_log(["does not offer the expected services"]):
            self.listen(pruned, 2, services=NODE_NETWORK_LIMITED | NODE_WITNESS)
            self.wait_for_visit(pruned)
        assert_equal(pruned.requested, [])
        assert_equal(strict.getblockchaininfo()["headers"], 0)

        self.log.info("A chain without the fork block at the fork height is refused")
        self.stop_node(2)
        other = BitcoinNode(blocks)
        self.listen(other, 2)
        with strict.assert_debug_log(["bad-btce-fork-block"]):
            self.start_node(2, self.fork_args(2, fork_hash=hashes[FORK - 2]))
            self.wait_for_visit(other)
        assert_equal(strict.getblockchaininfo()["headers"], FORK - 1)
        assert strict.getblockcount() < FORK
        assert_equal(other.received_types() - REQUESTS, set())

        self.log.info("With -bitcoinhistory=0 no Bitcoin node is connected to")
        self.stop_node(2)
        unused = BitcoinNode(blocks)
        self.listen(unused, 2)
        self.start_node(2, self.fork_args(2) + ["-bitcoinhistory=0"])
        self.stays_unconnected(unused)
        assert_equal(strict.getpeerinfo(), [])

        self.log.info("Once it has the headers up to the fork block, it asks a peer of our own network for what follows")
        # A day after the tip, so that headers are asked of one peer at a time.
        day_later = ["-mocktime={}".format(int(time.time()) + 2 * 24 * 60 * 60)]
        self.stop_node(2)
        holder = BitcoinNode(blocks, serve_blocks=False)
        self.listen(holder, 2)
        self.start_node(2, self.fork_args(2) + day_later)
        holder.wait_for_connect()
        self.wait_until(lambda: strict.getblockchaininfo()["headers"] == FORK)
        answering = HeadersOnlyPeer(blocks[:FORK] + [own], served=set(), answer_getheaders=True)
        strict.add_outbound_p2p_connection(answering, p2p_idx=5)
        self.wait_until(lambda: strict.getblockchaininfo()["headers"] == FORK + 1)
        assert strict.getblockcount() < FORK
        assert holder.is_connected
        assert_equal(holder.received_types() - REQUESTS, set())

        self.log.info("While the Bitcoin node is connected, that peer is asked only for the blocks near the fork block")
        answering.sync_with_ping()
        time.sleep(2)
        assert_equal(answering.requested, [])
        shared = FORK - OWN_NETWORK_BLOCKS

        self.log.info("A peer that the user named is asked for any block")
        chosen = HeadersOnlyPeer(blocks[:FORK] + [own], served={block.sha256 for block in blocks[:shared]})
        strict.addnode("127.0.0.1:{}".format(self.listen(chosen, 7, net="regtest")), "onetry")
        chosen.wait_for_connect()
        chosen.wait_for_verack()
        assert_equal(strict.getpeerinfo()[-1]["connection_type"], "manual")
        chosen.send_message(msg_headers([CBlockHeader(own)]))
        chosen.wait_until(lambda: any(chosen.height_of[block_hash] <= shared for block_hash in chosen.requested))

        self.log.info("With the blocks further below the fork block, the other peer is asked for those near it")
        holder.release_blocks(up_to=shared)
        self.wait_until(lambda: strict.getblockcount() == shared)
        answering.wait_until(lambda: len(answering.requested) > 0)
        assert min(answering.height_of[block_hash] for block_hash in answering.requested) > shared
        holder.wait_until(lambda: max(holder.height_of[block_hash] for block_hash in holder.requested) > shared)
        assert holder.is_connected

        self.log.info("Headers from a peer of our own network, blocks up to the fork block from the Bitcoin node")
        silent = BitcoinNode(blocks, serve_headers=False)
        self.listen(silent, 3)
        # With a tip older than a day the node stays in initial block
        # download, in which blocks are asked only of outbound peers while
        # there is one: here the Bitcoin node, which sends no headers.
        self.restart_node(3, self.fork_args(3) + day_later)
        silent.wait_for_connect()
        silent.wait_for_verack()
        ours = mixed.add_p2p_connection(HeadersOnlyPeer(blocks[:FORK] + [own], served={own.sha256}))
        ours.send_message(msg_headers([CBlockHeader(block) for block in blocks[:FORK] + [own]]))
        self.wait_until(lambda: mixed.getblockcount() == FORK + 1)
        assert_equal(mixed.getbestblockhash(), own_block)
        silent.wait_for_disconnect()
        assert_equal(set(silent.requested), up_to_fork)
        assert_equal(silent.received_types() - REQUESTS, set())
        assert own.sha256 in ours.requested
        self.wait_until(lambda: [peer["connection_type"] for peer in mixed.getpeerinfo()] == ["inbound"])


if __name__ == '__main__':
    BitcoinHistoryTest().main()
