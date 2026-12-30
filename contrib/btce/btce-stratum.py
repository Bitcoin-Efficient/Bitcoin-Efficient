#!/usr/bin/env python3
# Copyright (c) 2021-Present The Bitcoin Efficient developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Stratum server for the hashcash lane of Bitcoin Efficient.

SHA-256 mining hardware speaks the stratum protocol; a Bitcoin Efficient node
hands out work with getblocktemplate. This server stands between the two. It
takes block templates from a node over RPC, gives each connected miner work
that pays that miner, checks what the miners send back, and passes every
block it finds to the node (submitblock).

It is a solo server: nothing is pooled or shared out. A miner's user name is
its own Bitcoin Efficient address, optionally followed by a dot and a worker
name, and a block found by that miner pays that address. Every block also
pays the launch share the consensus rules require, which the server adds.

The password is ignored, except that "d=<number>" in it fixes the miner's
share difficulty. Otherwise the difficulty follows the miner's hash rate.
Shares only measure hash rate and keep the connection alive; they earn
nothing.

The server needs Python 3.7 or later and nothing else. The node it uses must
run with -solomining while the network waits for its first block. The rules
implemented here are those of doc/pocp-specification.md.

Examples:
  btce-stratum.py --rpccookiefile ~/.bitcoin-efficient/.cookie
  btce-stratum.py --rpccookiefile ~/.bitcoin-efficient/.cookie --port 3333 --start-difficulty 65536

A miner then connects to stratum+tcp://<this host>:3333 with the user name
btce1q... (its address) and any password.
"""
import argparse
import asyncio
import base64
import collections
import concurrent.futures
import functools
import hashlib
import http.client
import json
import math
import os
import re
import signal
import struct
import sys
import time
import urllib.parse

VERSION_ALGO_MASK = 0xF << 8
# The bits BIP 320 leaves to miners. They do not include the algoType bits.
VERSION_ROLLING_MASK = 0x1fffe000
DIFFICULTY_1_TARGET = 0xffff << 208
UINT256_MAX = (1 << 256) - 1
EXTRANONCE1_SIZE = 4
EXTRANONCE2_SIZE = 8
MAX_LINE = 8192
MAX_WRITE_BUFFER = 1 << 20
# Work stays valid this long after it was sent, on any connection that mines to the same address.
# Rental services reconnect often and pass on shares for work they were sent on an earlier connection.
JOB_LIFETIME = 600
# The hash rate in the log is measured over this many seconds.
RATE_WINDOW = 60
# How far a miner may move a job's time forward. Blocks more than two hours
# ahead of the node's clock are invalid.
MAX_TIME_ROLL = 7000
MAX_CONSECUTIVE_REJECTS = 200
# The share difficulty is looked at again after the time in which this many shares are expected,
# and lowered for a miner that has been silent for the time of IDLE_SHARES. It changes no more
# often than that: every change means new work for the miner.
RETARGET_SHARES = 6
IDLE_SHARES = 30
ADDRESS_PATTERN = re.compile(r"[A-Za-z0-9]{14,100}")
HEX_8 = re.compile(r"[0-9a-fA-F]{8}")
HEX_SESSION = re.compile(r"[0-9a-fA-F]{%d}" % (2 * EXTRANONCE1_SIZE))
HEX_EXTRANONCE2 = re.compile(r"[0-9a-fA-F]{%d}" % (2 * EXTRANONCE2_SIZE))

# Error codes miners know.
ERROR_OTHER = 20
ERROR_STALE = 21
ERROR_DUPLICATE = 22
ERROR_LOW_DIFFICULTY = 23
ERROR_UNAUTHORIZED = 24
ERROR_NOT_SUBSCRIBED = 25


class StratumError(Exception):
    pass


class Reject(Exception):
    """A request the server answers with an error."""
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code
        self.message = message


def log(message):
    print("{} {}".format(time.strftime("%Y-%m-%d %H:%M:%S"), message), flush=True)


def sha256d(data):
    return hashlib.sha256(hashlib.sha256(data).digest()).digest()


def target_from_compact(bits):
    size = bits >> 24
    mantissa = bits & 0x007fffff
    if bits & 0x00800000:
        return 0
    return mantissa >> (8 * (3 - size)) if size <= 3 else mantissa << (8 * (size - 3))


def difficulty_of(target):
    return DIFFICULTY_1_TARGET / target if target else float("inf")


def share_target(difficulty):
    return min(UINT256_MAX, int(DIFFICULTY_1_TARGET / difficulty))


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


def merkle_branch(txids):
    """The hashes a miner combines with the coinbase's, one after the other, to get the merkle root."""
    branch = []
    level = [None] + list(txids)
    while len(level) > 1:
        if len(level) & 1:
            level.append(level[-1])
        branch.append(level[1])
        level = [None] + [sha256d(level[i] + level[i + 1]) for i in range(2, len(level), 2)]
    return branch


def format_rate(rate):
    for unit in ("H/s", "kH/s", "MH/s", "GH/s", "TH/s", "PH/s", "EH/s"):
        if rate < 1000 or unit == "EH/s":
            return "{:.2f} {}".format(rate, unit)
        rate /= 1000


def printable(text, limit=60):
    return "".join(c if 32 <= ord(c) < 127 else "?" for c in str(text))[:limit]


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
            raise StratumError("The RPC URL must look like http://host:port.")
        self.host, self.port, self.path = parts.hostname, parts.port or 8632, parts.path or "/"
        self.user, self.password, self.cookie_file = user or parts.username, password or parts.password, cookie_file
        self.count = 0

    def authorization(self):
        if self.cookie_file:
            try:
                with open(os.path.expanduser(self.cookie_file), encoding="utf8") as f:
                    credentials = f.read().strip()
            except OSError as e:
                raise StratumError("Cannot read the RPC cookie file (is the node running?): {}".format(e))
        elif self.user is not None and self.password is not None:
            credentials = "{}:{}".format(self.user, self.password)
        else:
            raise StratumError("Give --rpccookiefile, or --rpcuser and --rpcpassword.")
        return "Basic " + base64.b64encode(credentials.encode()).decode()

    def __call__(self, method, *params):
        self.count += 1
        body = json.dumps({"jsonrpc": "1.0", "id": self.count, "method": method, "params": list(params)})
        # The cookie changes when the node restarts, so it is read for every request. Each request
        # gets a connection of its own: a node waits for open connections before it shuts down.
        headers = {"Authorization": self.authorization(), "Content-Type": "application/json", "Connection": "close"}
        connection = http.client.HTTPConnection(self.host, self.port, timeout=120)
        try:
            connection.request("POST", self.path, body, headers)
            response = connection.getresponse()
            data = response.read()
        except (OSError, http.client.HTTPException) as e:
            raise StratumError("Cannot reach the node at {}:{}: {}".format(self.host, self.port, e))
        finally:
            connection.close()
        if response.status == 401:
            raise StratumError("The node refused the RPC credentials.")
        try:
            reply = json.loads(data)
        except ValueError:
            raise StratumError("Unexpected reply from the node (HTTP {}).".format(response.status))
        if reply.get("error"):
            raise RpcError(reply["error"].get("code"), reply["error"].get("message"))
        return reply["result"]


# Blocks

class Work:
    """What one block template gives every miner: all of a block except the miner's own part."""
    def __init__(self, template):
        self.height = template["height"]
        self.previous = template["previousblockhash"]
        self.previous_bytes = bytes.fromhex(self.previous)[::-1]
        pocp = template.get("pocp") or {}
        # Above the time-window height the node's targets hold for a whole window of
        # block times. Work is sent with the window's first allowed time, so that a
        # miner may advance nTime for the rest of the window without the block
        # becoming invalid (bad-diffbits).
        self.window = max(1, int(pocp.get("timewindow", 1)))
        self.curtime = template["curtime"]
        self.time = max(self.curtime - self.curtime % self.window, template.get("mintime", 0))
        self.bits = int(template["bits"], 16)
        self.target = target_from_compact(self.bits)
        self.version = template["version"] & 0xffffffff
        if template.get("pocp") is not None and self.version & VERSION_ALGO_MASK:
            # Above the fork block these bits name the lane, and hashcash is lane 0.
            raise StratumError("The node's template is not for the hashcash lane (version {:08x}).".format(self.version))
        self.value = template["coinbasevalue"]
        creator = template.get("btcecreator")
        self.creator = (creator["value"], bytes.fromhex(creator["script"])) if creator else None
        # Blocks carry witness data only where segwit is in force, which it is everywhere above the fork block.
        segwit = any(rule.lstrip("!") == "segwit" for rule in template.get("rules", []))
        commitment = template.get("default_witness_commitment")
        self.commitment = bytes.fromhex(commitment) if commitment and segwit else None
        self.transactions = [tx["data"] for tx in template["transactions"]]
        self.branch = merkle_branch([bytes.fromhex(tx["txid"])[::-1] for tx in template["transactions"]])

    def coinbase_parts(self, payout_script, tag):
        """The coinbase transaction before and after the place where the miner's extranonce goes."""
        outputs = []
        value = self.value
        if self.creator:
            # The launch share is part of the payout, not an addition to it.
            value -= self.creator[0]
            outputs.append(self.creator)
        outputs.insert(0, (value, payout_script))
        if self.commitment:
            outputs.append((0, self.commitment))
        height = script_number(self.height)
        tag_push = bytes([len(tag)]) + tag if tag else b""
        extranonce_size = EXTRANONCE1_SIZE + EXTRANONCE2_SIZE
        script_size = len(height) + 1 + extranonce_size + len(tag_push)
        before = struct.pack("<i", 2) + b"\x01" + bytes(32) + b"\xff\xff\xff\xff" + compact_size(script_size) + height + bytes([extranonce_size])
        after = tag_push + b"\xff\xff\xff\xff" + compact_size(len(outputs))
        for amount, script in outputs:
            after += struct.pack("<q", amount) + compact_size(len(script)) + script
        return before, after + struct.pack("<I", 0)

    def block(self, header, coinbase):
        if self.commitment:
            # The coinbase's witness is the witness reserved value.
            coinbase = coinbase[:4] + b"\x00\x01" + coinbase[4:-4] + b"\x01\x20" + bytes(32) + coinbase[-4:]
        return header + compact_size(1 + len(self.transactions)) + coinbase + b"".join(bytes.fromhex(tx) for tx in self.transactions)

    def bits_hold_at(self, block_time):
        """Whether this work's nBits is the one a block with this time needs."""
        return block_time // self.window == self.time // self.window if self.window > 1 else block_time == self.time

    def window_passed(self, now):
        """Whether the clock has moved into a later window than this work's."""
        return self.window > 1 and now // self.window > self.time // self.window


Job = collections.namedtuple("Job", "work before after difficulty target seen script created")


# Miners

class Connection:
    def __init__(self, server, writer):
        self.server = server
        self.writer = writer
        peer = writer.get_extra_info("peername") or ("?", 0)
        self.peer = "{}:{}".format(peer[0], peer[1])
        self.extranonce1 = server.new_extranonce()
        self.closed = False
        self.subscribed = False
        self.agent = ""
        self.workers = set()
        self.address = None
        self.payout_script = None
        self.version_mask = 0
        self.subscribe_extranonce = False
        self.set_extranonce_sent = False
        self.difficulty = server.args.start_difficulty
        self.fixed_difficulty = False
        self.sent_difficulty = None
        now = time.monotonic()
        self.window_start = now
        self.window_shares = 0
        self.started = now
        self.last_active = now
        self.accepted = 0
        self.rejected = 0
        self.consecutive_rejects = 0
        self.reject_reasons = collections.Counter()
        self.work_done = 0.0

    @property
    def ready(self):
        return self.subscribed and self.payout_script is not None

    def is_rental_proxy(self):
        return any(token in self.agent.lower()
                   for token in ("whatsminer", "braiins", "hashpower", "mrr"))

    def describe(self):
        return "{} ({})".format(self.address or "not authorized", self.peer)

    def close(self, reason=None):
        if not self.closed:
            self.closed = True
            if reason:
                log("closing {}: {}".format(self.describe(), reason))
            self.writer.close()

    def send(self, message):
        if self.closed:
            return
        try:
            self.writer.write((json.dumps(message) + "\n").encode())
            if self.writer.transport.get_write_buffer_size() > MAX_WRITE_BUFFER:
                self.close("it does not read what it is sent")
        except (OSError, RuntimeError):
            self.close()

    def reply(self, request_id, result, error=None):
        self.send({"id": request_id, "result": result, "error": [error.code, error.message, None] if error else None})

    def effective_difficulty(self):
        """The share difficulty the miner is given. A share is never harder to find than a block:
        a miner only reports what meets its share target, and would keep a block to itself."""
        work = self.server.work
        return self.difficulty if work is None else min(self.difficulty, difficulty_of(work.target))

    def needs_difficulty(self):
        return self.ready and self.server.work is not None and self.sent_difficulty != self.effective_difficulty()

    def push_work(self, clean):
        """Send the current work, and before it the difficulty if that has changed."""
        work = self.server.work
        if not self.ready or work is None:
            return
        difficulty = self.effective_difficulty()
        if self.sent_difficulty != difficulty:
            self.sent_difficulty = difficulty
            self.send({"id": None, "method": "mining.set_difficulty", "params": [int(difficulty) if difficulty == int(difficulty) else difficulty]})
        before, after = work.coinbase_parts(self.payout_script, self.server.tag)
        job_id = self.server.add_job(Job(work, before + self.extranonce1, after, difficulty, max(share_target(difficulty), work.target),
                                         set(), self.payout_script, time.monotonic()))
        # Miners expect the previous block hash with each of its eight words byte-swapped.
        previous = b"".join(work.previous_bytes[i:i + 4][::-1] for i in range(0, 32, 4))
        # Clean jobs replace the miner's work. Refreshes at the same tip must stay clean=false:
        # telling a hardware miner that every nTime refresh invalidated the job makes it discard
        # work continuously and can reduce useful hash rate sharply.
        self.send({"id": None, "method": "mining.notify", "params": [
            job_id, previous.hex(), before.hex(), after.hex(), [h.hex() for h in work.branch],
            "{:08x}".format(work.version), "{:08x}".format(work.bits), "{:08x}".format(work.time), clean]})

    def set_difficulty(self, difficulty):
        difficulty = min(self.server.args.max_difficulty, max(self.server.args.min_difficulty, difficulty))
        if difficulty != self.difficulty:
            self.difficulty = difficulty
            self.window_start, self.window_shares = time.monotonic(), 0
            if self.needs_difficulty():
                self.push_work(False)

    def retarget(self, now):
        """Move the share difficulty towards one share per --share-interval seconds."""
        if self.fixed_difficulty or not self.ready or self.server.work is None:
            return
        interval = self.server.args.share_interval
        elapsed = now - self.window_start
        if self.window_shares > 0 and elapsed >= RETARGET_SHARES * interval:
            factor = self.window_shares * interval / elapsed
        elif self.window_shares == 0 and elapsed >= IDLE_SHARES * interval:
            factor = 0.25
        else:
            return
        self.window_start, self.window_shares = now, 0
        if 0.67 <= factor <= 1.5:
            return
        difficulty = self.difficulty * min(4.0, max(0.25, factor))
        self.set_difficulty(2.0 ** round(math.log2(difficulty)))

    async def process(self, message):
        self.last_active = time.monotonic()
        request_id = message.get("id")
        method = message.get("method")
        if not isinstance(method, str):
            # An answer to something the server never asked.
            return
        params = message.get("params")
        if not isinstance(params, list):
            params = []
        handler = {
            "mining.subscribe": self.on_subscribe,
            "mining.authorize": self.on_authorize,
            "mining.configure": self.on_configure,
            "mining.submit": self.on_submit,
            "mining.suggest_difficulty": self.on_suggest_difficulty,
            "mining.extranonce.subscribe": self.on_extranonce_subscribe,
            "mining.multi_version": self.on_false,
            "mining.get_transactions": self.on_empty,
        }.get(method)
        was_ready = self.ready
        try:
            if handler is None:
                raise Reject(ERROR_OTHER, "Unknown method")
            try:
                result = await handler(params)
            except (ValueError, TypeError, IndexError, KeyError, AttributeError, OverflowError, struct.error):
                raise Reject(ERROR_OTHER, "Malformed request")
            self.reply(request_id, result)
            # A miner that asked for extranonce changes is told its extranonce once it has
            # both subscribed and asked, after the answer it is waiting for.
            if method in ("mining.subscribe", "mining.configure", "mining.extranonce.subscribe") and self.subscribed and self.subscribe_extranonce:
                if not self.set_extranonce_sent:
                    self.send({"id": None, "method": "mining.set_extranonce",
                               "params": [self.extranonce1.hex(), EXTRANONCE2_SIZE]})
                    self.set_extranonce_sent = True
            if method == "mining.submit":
                self.consecutive_rejects = 0
            # Work goes out after the answer, as miners expect: the first work once the
            # miner has subscribed and named its address, and again if it changed its difficulty.
            if self.ready and not was_ready:
                self.push_work(True)
            elif self.needs_difficulty():
                self.push_work(False)
        except Reject as e:
            self.reply(request_id, False if method in ("mining.submit", "mining.authorize") else None, e)
            if method == "mining.submit":
                self.rejected += 1
                self.consecutive_rejects += 1
                self.reject_reasons[e.message] += 1
                if self.server.args.verbose:
                    log("share from {} refused: {}".format(self.describe(), e.message))
                if self.consecutive_rejects >= MAX_CONSECUTIVE_REJECTS:
                    self.close("{} shares in a row were refused, the last with '{}'".format(self.consecutive_rejects, e.message))

    async def on_true(self, params):
        return True

    async def on_false(self, params):
        return False

    async def on_empty(self, params):
        return []

    async def on_subscribe(self, params):
        if not self.subscribed and len(params) > 1 and isinstance(params[1], str) and HEX_SESSION.fullmatch(params[1]):
            # The miner had a session before and asks to go on with it. Rental proxies keep
            # the extranonce they were first given for the rig behind them and reconnect
            # often, sometimes while an earlier connection is still open; refusing the
            # session would make their shares unverifiable, so it is always granted. Two
            # connections sharing an extranonce only means they may search the same space.
            self.extranonce1 = bytes.fromhex(params[1])
        self.subscribed = True
        if params:
            self.agent = printable(params[0])
        return [[["mining.set_difficulty", self.extranonce1.hex()], ["mining.notify", self.extranonce1.hex()]],
                self.extranonce1.hex(), EXTRANONCE2_SIZE]

    async def on_authorize(self, params):
        name = params[0]
        if not isinstance(name, str):
            raise ValueError
        password = params[1] if len(params) > 1 and isinstance(params[1], str) else ""
        address = name.split(".", 1)[0]
        script = await self.server.payout_script(address)
        if script is None:
            log("{} tried to authorize as '{}'{}".format(self.peer, printable(name), " with {}".format(self.agent) if self.agent else ""))
            raise Reject(ERROR_UNAUTHORIZED, "'{}' is not a Bitcoin Efficient address. Use your own address as the user name, "
                                             "optionally followed by a dot and a worker name.".format(printable(address)))
        if self.payout_script is not None and script != self.payout_script:
            raise Reject(ERROR_UNAUTHORIZED, "This connection already mines to {}. Use one connection for each address.".format(self.address))
        for option in password.split(","):
            if option.startswith("d="):
                difficulty = float(option[2:])
                if not (difficulty > 0 and math.isfinite(difficulty)):
                    raise ValueError
                self.fixed_difficulty = True
                self.difficulty = min(self.server.args.max_difficulty, max(self.server.args.min_difficulty, difficulty))
        if self.payout_script is None:
            self.address, self.payout_script = address, script
            log("{} mines to {}{}".format(self.peer, address, " with {}".format(self.agent) if self.agent else ""))
        self.workers.add(name)
        return True

    async def on_configure(self, params):
        if params and isinstance(params[0], dict):
            extensions = []
            for key in params[0]:
                if key.startswith("version-rolling"):
                    extension = "version-rolling"
                elif key == "minimum-difficulty.value":
                    extension = "minimum-difficulty"
                else:
                    extension = key
                if extension not in extensions:
                    extensions.append(extension)
            options = params[0]
        else:
            extensions = params[0] if params else []
            options = params[1] if len(params) > 1 and isinstance(params[1], dict) else {}
        if not isinstance(extensions, list):
            raise ValueError
        result = {}
        for extension in extensions:
            if extension == "version-rolling":
                requested = options.get("version-rolling.mask", "ffffffff")
                if not HEX_8.fullmatch(requested):
                    raise ValueError
                self.version_mask = int(requested, 16) & VERSION_ROLLING_MASK
                result["version-rolling"] = self.version_mask != 0
                result["version-rolling.mask"] = "{:08x}".format(self.version_mask)
            elif extension == "subscribe-extranonce":
                # Braiins/Hashpower and the MRR hash-power proxy use this extension.
                result["subscribe-extranonce"] = True
                self.subscribe_extranonce = True
            elif extension == "minimum-difficulty":
                requested = options.get("minimum-difficulty.value")
                if requested is not None:
                    difficulty = float(requested)
                    if not (difficulty > 0 and math.isfinite(difficulty)):
                        raise ValueError
                    self.fixed_difficulty = True
                    self.difficulty = min(
                        self.server.args.max_difficulty,
                        max(self.server.args.min_difficulty, difficulty),
                    )
                result["minimum-difficulty"] = True
            elif isinstance(extension, str):
                result[extension] = False
        return result

    async def on_suggest_difficulty(self, params):
        difficulty = float(params[0])
        if not (difficulty > 0 and math.isfinite(difficulty)):
            raise ValueError
        if not self.fixed_difficulty:
            self.difficulty = min(self.server.args.max_difficulty, max(self.server.args.min_difficulty, difficulty))
            self.window_start, self.window_shares = time.monotonic(), 0
        # The suggestion may be outside the server's bounds, so the miner must be told
        # the difficulty that is actually in force. Rental proxies such as
        # MiningRigRentals' wait for that set_difficulty before passing work on to the
        # rig, even when the difficulty did not change.
        self.sent_difficulty = None
        return True

    async def on_extranonce_subscribe(self, params):
        self.subscribe_extranonce = True
        return True

    async def on_submit(self, params):
        if not self.subscribed:
            raise Reject(ERROR_NOT_SUBSCRIBED, "Not subscribed")
        if params[0] not in self.workers:
            raise Reject(ERROR_UNAUTHORIZED, "Unauthorized worker")
        job_id, extranonce2, time_hex, nonce_hex = params[1:5]
        rental_proxy = self.is_rental_proxy()
        # The work may have been sent on another connection of the same miner: it pays the same
        # address and carries the extranonce it was sent with.
        job = self.server.jobs.get(job_id) if isinstance(job_id, str) else None
        current = self.server.work
        if job is None and current is not None:
            # MRR and other rental proxies reconnect frequently and may submit a job
            # identifier after the server's local job map has been replaced. In that
            # case, rebuild only the share from the current template and this
            # connection's extranonce instead of refusing the share as a stale job.
            before, after = current.coinbase_parts(self.payout_script, self.server.tag)
            difficulty = self.effective_difficulty()
            job = Job(current, before + self.extranonce1, after, difficulty,
                      max(share_target(difficulty), current.target),
                      set(), self.payout_script, time.monotonic())
        if job is None or current is None or job.script != self.payout_script:
            raise Reject(ERROR_STALE, "Job not found")
        if not (HEX_EXTRANONCE2.fullmatch(extranonce2) and HEX_8.fullmatch(time_hex) and HEX_8.fullmatch(nonce_hex)):
            raise ValueError
        work = job.work
        block_time, nonce = int(time_hex, 16), int(nonce_hex, 16)
        # Some miners keep an older nTime with a newly received job. Accept it for the
        # server's share window, as long as it is within the block-template grace period.
        # The node decides whether a block made with it is valid by submitting it only
        # if the share meets the network target.
        if rental_proxy or work.time - MAX_TIME_ROLL <= block_time <= work.time + MAX_TIME_ROLL:
            pass
        else:
            raise Reject(ERROR_OTHER, "Time out of range")
        version = work.version
        if len(params) > 5 and params[5] is not None:
            if not HEX_8.fullmatch(params[5]):
                raise ValueError
            version_bits = int(params[5], 16)
            if version_bits & ~self.version_mask:
                raise Reject(ERROR_OTHER, "Version bits outside the agreed mask")
            version = (version & ~self.version_mask) | version_bits
        key = (extranonce2.lower(), block_time, nonce, version)
        if key in job.seen:
            raise Reject(ERROR_DUPLICATE, "Duplicate share")

        coinbase = job.before + bytes.fromhex(extranonce2) + job.after
        root = sha256d(coinbase)
        for sibling in work.branch:
            root = sha256d(root + sibling)
        header = struct.pack("<I", version) + work.previous_bytes + root + struct.pack("<III", block_time, work.bits, nonce)
        block_hash = sha256d(header)
        value = int.from_bytes(block_hash, "little")
        if self.server.args.verbose:
            log("share from {}: job {}{}, difficulty {:.6g} of {:.6g} asked, ntime {:+d} s, version {:08x}".format(
                self.describe(), job_id, "" if job_id in self.server.jobs else " (rebuilt)",
                difficulty_of(value), job.difficulty, block_time - work.time, version))
        if value > job.target:
            raise Reject(ERROR_LOW_DIFFICULTY, "Low difficulty share")
        job.seen.add(key)
        self.accepted += 1
        self.work_done += job.difficulty
        self.server.shares.append((time.monotonic(), job.difficulty))
        self.window_shares += 1
        if value <= work.target:
            if not work.bits_hold_at(block_time):
                # The node is the judge, but say why it will refuse the block.
                log("warning: the block found by {} has nTime {:+d} s from its work, outside the time window its nBits holds for; "
                    "the node is likely to refuse it as bad-diffbits".format(self.describe(), block_time - work.time))
            await self.server.submit_block(self, work, header, coinbase, block_hash[::-1].hex())
        self.retarget(time.monotonic())
        return True


class Server:
    def __init__(self, args, rpc):
        self.args = args
        self.rpc = rpc
        self.tag = args.tag.encode()
        self.connections = set()
        self.work = None
        self.work_time = 0.0
        self.jobs = collections.OrderedDict()
        self.job_count = 0
        self.shares = collections.deque()
        self.started = time.monotonic()
        self.scripts = {}
        self.blocks = 0
        self.problem = None
        self.update_lock = asyncio.Lock()
        # One thread, so that the node gets one request at a time over one connection.
        self.executor = concurrent.futures.ThreadPoolExecutor(max_workers=1)

    async def call(self, method, *params):
        return await asyncio.get_running_loop().run_in_executor(self.executor, functools.partial(self.rpc, method, *params))

    def add_job(self, job):
        """Remember work that was sent to a miner. Job names are unique across connections."""
        limit = job.created - JOB_LIFETIME
        while self.jobs and next(iter(self.jobs.values())).created < limit:
            self.jobs.popitem(last=False)
        self.job_count += 1
        job_id = "{:08x}".format(self.job_count)
        self.jobs[job_id] = job
        return job_id

    def new_extranonce(self):
        used = {connection.extranonce1 for connection in self.connections}
        while True:
            extranonce = os.urandom(EXTRANONCE1_SIZE)
            if extranonce not in used:
                return extranonce

    async def payout_script(self, address):
        if not ADDRESS_PATTERN.fullmatch(address):
            return None
        if address not in self.scripts:
            info = await self.call("validateaddress", address)
            if len(self.scripts) >= 10000:
                self.scripts.clear()
            self.scripts[address] = bytes.fromhex(info["scriptPubKey"]) if info.get("isvalid") else None
        return self.scripts[address]

    async def update(self, force=False):
        """Fetch new work if the chain's tip has changed, if the work is old, if the clock has
        entered a new time window, or if asked to."""
        async with self.update_lock:
            tip = await self.call("getbestblockhash")
            now = time.monotonic()
            # The node's clock, as far as the last template tells: mock times in tests
            # need not agree with this machine's.
            new_window = self.work is not None and self.work.window_passed(self.work.curtime + int(now - self.work_time))
            if not (force or self.work is None or tip != self.work.previous or new_window or now - self.work_time >= self.args.refresh):
                return
            work = Work(await self.call("getblocktemplate", {"rules": ["segwit"]}))
            new_tip = self.work is None or work.previous != self.work.previous
            # Work of an earlier time window keeps its own, now older, nBits. Miners drop
            # it so that their nTime does not roll out of the window it is valid in.
            clean = new_tip or (self.work is not None and work.time // work.window != self.work.time // self.work.window)
            self.work, self.work_time = work, now
            if new_tip:
                # Work for the previous tip can no longer become a block.
                self.jobs.clear()
                log("work for block {}: difficulty {:.6g}, {} transactions, {} miners".format(
                    work.height, difficulty_of(work.target), len(work.transactions), sum(1 for c in self.connections if c.ready)))
            for connection in list(self.connections):
                connection.push_work(clean)

    async def submit_block(self, connection, work, header, coinbase, block_hash):
        block = work.block(header, coinbase).hex()
        log("{} found block {} at height {}".format(connection.describe(), block_hash, work.height))
        result = None
        for attempt in range(3):
            try:
                result = await self.call("submitblock", block)
                break
            except (StratumError, RpcError) as e:
                result = "could not be passed to the node: {}".format(e)
                await asyncio.sleep(1)
        if result is None:
            self.blocks += 1
            log("block {} at height {} accepted, paying {}".format(block_hash, work.height, connection.address))
        else:
            log("block {} at height {} was not accepted: {}".format(block_hash, work.height, result))
            if result.startswith("could not be passed"):
                # Too much work went into a block to lose it to a node that was restarting.
                path = os.path.join(self.args.block_dir, "btce-stratum-block-{}.hex".format(block_hash))
                try:
                    with open(path, "w", encoding="utf8") as f:
                        f.write(block + "\n")
                    log("the block was written to {}; pass its contents to the node with submitblock".format(path))
                except OSError as e:
                    log("the block could not be written to {} either: {}".format(path, e))
        try:
            await self.update(force=True)
        except (StratumError, RpcError):
            pass

    async def keep_work_current(self):
        report = time.monotonic()
        while True:
            try:
                await self.update()
                if self.problem:
                    log("the node gives out work again")
                    self.problem = None
            except (StratumError, RpcError) as e:
                # -9: not connected, -10: still synchronising
                problem = str(e)
                if isinstance(e, RpcError) and e.code in (-9, -10):
                    problem = "the node cannot give out work yet: {}. Before the network's first block, start the node with -solomining".format(e.message)
                if problem != self.problem:
                    log(problem)
                    self.problem = problem
                await asyncio.sleep(min(10, 5 * self.args.poll))
            now = time.monotonic()
            for connection in list(self.connections):
                connection.retarget(now)
            if now - report >= self.args.report:
                report = now
                self.report()
            await asyncio.sleep(self.args.poll)

    def report(self):
        miners = [c for c in self.connections if c.ready]
        if not miners or self.work is None:
            return
        now = time.monotonic()
        while self.shares and self.shares[0][0] < now - RATE_WINDOW:
            self.shares.popleft()
        window = max(min(RATE_WINDOW, now - self.started), 1)
        rate = sum(difficulty for _, difficulty in self.shares) * 4294967296 / window
        log("{} connections, {} addresses, about {} over the last {:.0f} s; block {}, difficulty {:.6g}; {} blocks found".format(
            len(miners), len({c.address for c in miners}), format_rate(rate), window, self.work.height, difficulty_of(self.work.target), self.blocks))

    async def handle(self, reader, writer):
        if len(self.connections) >= self.args.max_connections:
            writer.close()
            return
        connection = Connection(self, writer)
        self.connections.add(connection)
        try:
            while not connection.closed:
                try:
                    line = await asyncio.wait_for(reader.readline(), timeout=self.args.idle_timeout)
                except asyncio.TimeoutError:
                    connection.close("nothing received for {:.0f} s".format(self.args.idle_timeout))
                    break
                if not line:
                    break
                if not line.strip():
                    continue
                message = json.loads(line.decode())
                if not isinstance(message, dict):
                    raise ValueError
                await connection.process(message)
        except (ValueError, OSError, asyncio.IncompleteReadError):
            # Not JSON, a line that is too long, or a connection that broke.
            pass
        except (StratumError, RpcError) as e:
            log("closing {}: the node could not be asked: {}".format(connection.describe(), e))
        except Exception as e:  # a fault in this program must not take the other miners down
            log("closing {}: internal error: {!r}".format(connection.describe(), e))
        finally:
            self.connections.discard(connection)
            if connection.address and not connection.closed:
                reasons = ", ".join("{} {}".format(count, reason) for reason, count in connection.reject_reasons.most_common())
                log("{} disconnected after {} accepted and {} refused shares{}".format(
                    connection.describe(), connection.accepted, connection.rejected, " ({})".format(reasons) if reasons else ""))
            connection.close()


async def serve(args, rpc):
    server = Server(args, rpc)
    info = await server.call("getblockchaininfo")
    log("node: chain {}, {} blocks".format(info.get("chain"), info.get("blocks")))
    # A rental service connects many machines at the same moment.
    listener = await asyncio.start_server(server.handle, args.listen, args.port, limit=MAX_LINE, backlog=1024)
    log("listening on {}:{}; miners use their own address as the user name".format(args.listen, args.port))
    stop = asyncio.Event()
    loop = asyncio.get_running_loop()
    for name in ("SIGTERM", "SIGINT"):
        try:
            loop.add_signal_handler(getattr(signal, name), stop.set)
        except (NotImplementedError, AttributeError, ValueError):
            # Windows: Ctrl-C raises KeyboardInterrupt instead.
            pass
    updater = asyncio.ensure_future(server.keep_work_current())
    stopped = asyncio.ensure_future(stop.wait())
    try:
        await asyncio.wait([updater, stopped], return_when=asyncio.FIRST_COMPLETED)
        if updater.done():
            updater.result()
    finally:
        updater.cancel()
        stopped.cancel()
        listener.close()
        for connection in list(server.connections):
            connection.close()
        log("stopped; {} blocks found".format(server.blocks))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--listen", default="0.0.0.0", help="address to listen on (default: 0.0.0.0, every IPv4 address of this machine)")
    parser.add_argument("--port", type=int, default=3333, help="port to listen on (default: 3333)")
    parser.add_argument("--rpcurl", default="http://127.0.0.1:8632", help="node RPC address (default: http://127.0.0.1:8632)")
    parser.add_argument("--rpcuser")
    parser.add_argument("--rpcpassword")
    parser.add_argument("--rpccookiefile", help="the node's .cookie file, instead of user and password")
    parser.add_argument("--start-difficulty", type=float, default=1000000, help="share difficulty a miner starts with (default: 1000000)")
    parser.add_argument("--min-difficulty", type=float, default=31717, help="lowest share difficulty (default: 31717)")
    parser.add_argument("--max-difficulty", type=float, default=float(1 << 48), help="highest share difficulty (default: 2^48)")
    parser.add_argument("--share-interval", type=float, default=10, metavar="SECONDS", help="aim for one share from each miner in this time (default: 10)")
    parser.add_argument("--refresh", type=float, default=30, metavar="SECONDS", help="fetch new work, with a new time and target, at least this often (default: 30)")
    parser.add_argument("--poll", type=float, default=0.5, metavar="SECONDS", help="ask the node for its tip this often (default: 0.5)")
    parser.add_argument("--tag", default="/btce-stratum/", help="text put into the coinbase of blocks found (default: /btce-stratum/)")
    parser.add_argument("--max-connections", type=int, default=1000, help="refuse further miners beyond this many (default: 1000)")
    parser.add_argument("--idle-timeout", type=float, default=600, metavar="SECONDS", help="disconnect a miner that sends nothing for this long (default: 600)")
    parser.add_argument("--report", type=float, default=60, metavar="SECONDS", help="log a summary this often (default: 60)")
    parser.add_argument("--block-dir", default=".", help="where to write a block the node could not be given (default: the current directory)")
    parser.add_argument("--verbose", action="store_true", help="log every refused share")
    args = parser.parse_args()

    try:
        if not 0 < args.min_difficulty <= args.start_difficulty <= args.max_difficulty or not math.isfinite(args.max_difficulty):
            raise StratumError("The difficulties must be positive, with --min-difficulty <= --start-difficulty <= --max-difficulty.")
        if min(args.share_interval, args.refresh, args.poll, args.idle_timeout, args.report) <= 0 or args.max_connections < 1:
            raise StratumError("The intervals and --max-connections must be positive.")
        if not 0 <= args.port <= 65535:
            raise StratumError("--port must be between 0 and 65535.")
        if len(args.tag.encode()) > 40:
            raise StratumError("--tag must not be longer than 40 bytes.")
        asyncio.run(serve(args, Rpc(args.rpcurl, args.rpcuser, args.rpcpassword, args.rpccookiefile)))
        return 0
    except StratumError as e:
        print("Error: {}".format(e), file=sys.stderr)
        return 1
    except RpcError as e:
        print("Error: the node answered: {}".format(e), file=sys.stderr)
        return 1
    except OSError as e:
        print("Error: {}".format(e), file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
