Bitcoin Efficient documentation
===============================

Start here
----------
- [Running a node and mining](btce-node.md): getting Bitcoin's history, running
  a node, mining both lanes, amounts in BTCE and post-quantum addresses.
- [Proof of Computation specification](pocp-specification.md): the consensus
  rules above the fork block, the launch share, replay protection,
  post-quantum outputs, and the known weaknesses of the design.
- [Release notes](release-notes.md): what version 1.0 contains.
- The [README](/README.md) in the repository root gives an overview and the
  build and test commands.

Running
-------
Bitcoin Efficient is built from source; there are no downloads yet. After
building, run one of:

- `src/qt/bitcoin-efficient-qt` for the node with a graphical interface, or
- `src/bitcoin-efficientd` for the node without one.

On Windows, the programs are `bitcoin-efficient-qt.exe` and
`bitcoin-efficientd.exe`.

A node needs Bitcoin's whole history up to the fork block, which is about a
terabyte of disk space and takes a day or more to download and verify. See
[btce-node.md](btce-node.md).

For help, or to report a problem, open an issue in the project's repository on
GitHub.

Building
--------
These notes describe how to build on each platform. They are not complete
guides, but they list the libraries and options that are needed. Most of them
come from Bitcoin Core and still describe its tooling in places.

- [Dependencies](dependencies.md)
- [Unix Build Notes](build-unix.md)
- [Windows Build Notes](build-windows.md)
- [macOS Build Notes](build-osx.md)
- [FreeBSD Build Notes](build-freebsd.md)
- [OpenBSD Build Notes](build-openbsd.md)
- [NetBSD Build Notes](build-netbsd.md)

Development
-----------
The [README](/README.md) in the repository root describes how to contribute
and how to run the tests. The documents below are inherited from Bitcoin Core.
Where they mention IRC channels, mailing lists, websites or continuous
integration, they are describing Bitcoin Core's infrastructure, not this
project's.

- [Developer Notes](developer-notes.md)
- [Productivity Notes](productivity.md)
- [Release Process](release-process.md)
- [Translation Process](translation_process.md)
- [Translation Strings Policy](translation_strings_policy.md)
- [JSON-RPC Interface](JSON-RPC-interface.md)
- [Unauthenticated REST Interface](REST-interface.md)
- [Shared Libraries](shared-libraries.md)
- [BIPs](bips.md)
- [DNS Seed Policy](dnsseed-policy.md)
- [Benchmarking](benchmarking.md)

Miscellaneous
-------------
- [Assets Attribution](assets-attribution.md)
- [Files](files.md)
- [Fuzz-testing](fuzzing.md)
- [Reduce Memory](reduce-memory.md)
- [Reduce Traffic](reduce-traffic.md)
- [Tor Support](tor.md)
- [Init Scripts (systemd/upstart/openrc)](init.md)
- [ZMQ](zmq.md)
- [PSBT support](psbt.md)

License
-------
Distributed under the [MIT software license](/COPYING).
