#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test which networks a Bitcoin Efficient node will start on.

There is no Bitcoin Efficient test network or signet. The main network starts
only once its launch parameters (fork block and creator script) have been set
in src/btcelaunch.h; before that it starts with -prelaunch, which keeps the
node off the network, so that the creator address can be made beforehand.
"""
import os
import re
import subprocess

from test_framework.test_framework import BitcoinTestFramework
from test_framework.test_node import ErrorMatch
from test_framework.util import assert_equal, p2p_port, rpc_port

EXPECTED_ERROR = re.escape("Error: Bitcoin Efficient (BTCE) live networks are disabled")
CHAIN_STATE = ["blocks", "chainstate", "peers.dat", "banlist.dat", "debug.log", ".lock"]


class LiveNetworksTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1

    def launch_is_final(self):
        header = os.path.join(self.config["environment"]["SRCDIR"], "src", "btcelaunch.h")
        with open(header, encoding="utf8") as f:
            return re.search(r"constexpr bool FINAL\{(true|false)\}", f.read()).group(1) == "true"

    def run_test(self):
        node = self.nodes[0]

        self.log.info("Regtest runs and identifies as Bitcoin Efficient")
        assert_equal(node.getblockchaininfo()["chain"], "regtest")
        assert node.getnetworkinfo()["subversion"].startswith("/BitcoinEfficient:")
        self.stop_node(0)

        refused = [("test", "testnet3"), ("signet", "signet")]
        if not self.launch_is_final():
            refused.append(("main", ""))
        for chain, subdir in refused:
            self.log.info("Startup on chain '{}' is refused".format(chain))
            datadir = os.path.join(self.options.tmpdir, "live_" + chain)
            os.mkdir(datadir)
            node.assert_start_raises_init_error(
                extra_args=["-datadir=" + datadir, "-chain=" + chain, "-listen=0", "-connect=0"],
                expected_msg=EXPECTED_ERROR,
                match=ErrorMatch.PARTIAL_REGEX,
            )
            for name in CHAIN_STATE:
                assert not os.path.exists(os.path.join(datadir, subdir, name)), "{} created for chain {}".format(name, chain)

        self.log.info("With -prelaunch the main network starts, offline")
        datadir = os.path.join(self.options.tmpdir, "prelaunch")
        os.mkdir(datadir)
        port_args = ["-datadir=" + datadir, "-rpcport={}".format(rpc_port(7))]
        daemon = subprocess.Popen([self.options.bitcoind] + port_args + ["-prelaunch", "-port={}".format(p2p_port(7)), "-fallbackfee=0.1", "-printtoconsole=0"])

        def cli(*args):
            return subprocess.check_output([self.options.bitcoincli] + port_args + ["-rpcwait"] + list(args), universal_newlines=True).strip()

        try:
            assert '"chain": "main"' in cli("getblockchaininfo")
            assert_equal(cli("getblockcount"), "0")
            network = cli("getnetworkinfo")
            assert '"networkactive": false' in network
            assert '"connections": 0' in network
            # The main network counts in BTCE of 100,000 satoshis: the relay minimum of 1000 satoshis.
            assert '"relayfee": 0.01000,' in network
            assert_equal(cli("getconnectioncount"), "0")

            # Addresses are Bitcoin Efficient's own; private keys keep Bitcoin's format.
            assert '"isvalid": false' in cli("validateaddress", "1BvBMSEYstWetqTFn5Au4m4GFg7xJaNVN2")
            assert '"isvalid": false' in cli("validateaddress", "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4")
            if self.is_wallet_compiled() and self.is_bdb_compiled():
                cli("createwallet", "creator")
                bech32 = cli("getnewaddress")
                assert bech32.startswith("btce1q")
                legacy = cli("getnewaddress", "", "legacy")
                assert legacy.startswith("E")
                assert cli("getnewaddress", "", "p2sh-segwit").startswith("e")
                assert '"isvalid": true' in cli("validateaddress", bech32)
                assert cli("dumpprivkey", legacy)[0] in "KL"
        finally:
            cli("stop")
            daemon.wait(timeout=60)
        assert_equal(daemon.returncode, 0)


if __name__ == '__main__':
    LiveNetworksTest().main()
