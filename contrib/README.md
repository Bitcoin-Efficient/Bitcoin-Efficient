Repository Tools
---------------------

Most of this directory is inherited from Bitcoin Core. Each entry says whether
the tool has been adapted to Bitcoin Efficient.

Bitcoin Efficient
---------------------

### [BTCE](/contrib/btce) ###
The GPU miner for both lanes and its tests. Written for Bitcoin Efficient.

Developer and node tools
---------------------

### [Developer tools](/contrib/devtools) ###
Specific tools for developers working on this repository. They work on the
source code and need no adaptation.

### [Init](/contrib/init) ###
Sample service files for systemd, Upstart, OpenRC, CentOS and macOS. Names and
paths are Bitcoin Efficient's; the files have not been tested.

### [Qos](/contrib/qos) ###
A Linux bash script that sets up traffic control (tc) to limit the outgoing
bandwidth for connections to the Bitcoin Efficient network (port 8633). The
port has been changed; the script has not been tested.

### [ZMQ](/contrib/zmq) ###
An example client for the node's ZeroMQ notifications.

### [Message capture](/contrib/message-capture) ###
A parser for the files written by `-capturemessages`.

### [TestGen](/contrib/testgen) ###
Utilities to generate test vectors for the data-driven address tests.

Inherited from Bitcoin Core and not adapted
---------------------

These tools still assume Bitcoin's network, Bitcoin Core's release process or
Bitcoin Core's infrastructure. They are kept for reference and do not work
for Bitcoin Efficient as they are.

### [Linearize](/contrib/linearize) ###
Construct a linear, no-fork, best version of the blockchain.

### [Seeds](/contrib/seeds) ###
Utility to generate the fixed seed list that is compiled into the client.
Bitcoin Efficient's main network has no fixed seeds.

### [Signet](/contrib/signet) ###
Tools for Bitcoin's signet. Bitcoin Efficient has no signet.

### [Verify-Commits](/contrib/verify-commits) ###
Tool to verify that every merge commit was signed by a developer.

### [Verify Binaries](/contrib/verifybinaries) ###
Script to download and verify a signed release. Bitcoin Efficient's releases
are not signed; see [doc/release-process.md](/doc/release-process.md).

### [Gitian-descriptors](/contrib/gitian-descriptors), [Gitian-keys](/contrib/gitian-keys), [Gitian-build](/contrib/gitian-build.py) and [Guix](/contrib/guix) ###
Files for Bitcoin Core's reproducible builds. Bitcoin Efficient is not built
with Gitian or Guix.

### [MacDeploy](/contrib/macdeploy) and [WinDeploy](/contrib/windeploy) ###
Scripts and notes for packaging. The Windows installer is built with
`make deploy` ([doc/build-windows.md](/doc/build-windows.md)). The macOS
application of a release is packaged by the release workflow instead
([doc/release-process.md](/doc/release-process.md)); the scripts in MacDeploy
are not used and do not work as they are.

### Packaging ###
The [Debian](/contrib/debian) subfolder contains the copyright file.
