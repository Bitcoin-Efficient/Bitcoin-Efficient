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
Releases come with programs for Linux, Windows and macOS; there is no release
yet. After building from source, run one of:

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
These notes describe how to build on each platform. The build is tested on
Ubuntu 22.04, and the Windows programs are cross-compiled there. The notes for
macOS and the BSDs are inherited from Bitcoin Core and have not been tested.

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
and how to run the tests. Most of the documents below are inherited from
Bitcoin Core and adjusted for Bitcoin Efficient. Links to pull requests and
issues of `bitcoin/bitcoin` in them refer to the history of the code.

- [Developer Notes](developer-notes.md)
- [Productivity Notes](productivity.md)
- [Release Process](release-process.md), including the workflow that builds
  the Linux, Windows and macOS programs
- [Translation Process](translation_process.md)
- [Translation Strings Policy](translation_strings_policy.md)
- [JSON-RPC Interface](JSON-RPC-interface.md)
- [Unauthenticated REST Interface](REST-interface.md)
- [Shared Libraries](shared-libraries.md)
- [BIPs](bips.md)
- [DNS Seed Policy](dnsseed-policy.md)
- [Benchmarking](benchmarking.md)
- [Output Descriptors](descriptors.md)
- [External Signer Interface](external-signer.md)
- [Multiprocess Bitcoin Efficient](multiprocess.md)

Miscellaneous
-------------
- [Assets Attribution](assets-attribution.md)
- [bitcoin-efficient.conf Configuration File](bitcoin-conf.md)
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
