WINDOWS BUILD NOTES
====================

Below are some notes on how to build Bitcoin Efficient for Windows.

Bitcoin Efficient for Windows is built on Linux with the
[Mingw-w64](https://www.mingw-w64.org/) cross compiler tool chain. The build
was tested on Ubuntu 22.04 in the
[Windows Subsystem for Linux (WSL)](https://docs.microsoft.com/windows/wsl/about)
on Windows 11. These notes describe that build. It produces 64-bit programs.
The same steps apply on a machine that runs Ubuntu itself, without the steps
marked "WSL only".

Other ways are inherited from Bitcoin Core and have not been tested with
Bitcoin Efficient:

* A native tool chain such as Visual Studio. See
  [build_msvc/README.md](/build_msvc/README.md).
* A POSIX compatibility layer such as [cygwin](https://www.cygwin.com/) or
  [msys2](https://www.msys2.org/).
* A 32-bit build (`HOST=i686-w64-mingw32`).

Installing Windows Subsystem for Linux
---------------------------------------

Skip this section when building on a Linux machine.

In a PowerShell or cmd window opened as administrator, run:

    wsl --install -d Ubuntu-22.04

Restart if asked, then open "Ubuntu 22.04" from the Start menu and create a
UNIX user account. This account is separate from your Windows account.
[Microsoft's instructions](https://docs.microsoft.com/windows/wsl/install)
cover other versions of Windows.

Cross-compilation
-----------------

First, install the general dependencies:

    sudo apt update
    sudo apt upgrade
    sudo apt install build-essential libtool autotools-dev automake pkg-config bsdmainutils curl git cmake bison patch zip unzip

A host toolchain (`build-essential`) is necessary because some dependency
packages need to build host utilities that are used in the build process.

See [dependencies.md](dependencies.md) for a complete overview.

To build the Windows installer with `make deploy` you need
[NSIS](https://nsis.sourceforge.io/Main_Page):

    sudo apt install nsis

Acquire the source in the usual way:

    git clone https://github.com/Bitcoin-Efficient/Bitcoin-Efficient.git
    cd Bitcoin-Efficient

In WSL the source MUST be in the Linux file system, for example under your
home directory, and not under `/mnt/c/`. The build fails in a directory on
the Windows file system.

## Building for 64-bit Windows

Install the mingw-w64 cross-compilation tool chain and select its POSIX
threads variant <sup>[1](#footnote1)</sup>:

    sudo apt install g++-mingw-w64-x86-64 mingw-w64
    sudo update-alternatives --set x86_64-w64-mingw32-g++ /usr/bin/x86_64-w64-mingw32-g++-posix
    sudo update-alternatives --set x86_64-w64-mingw32-gcc /usr/bin/x86_64-w64-mingw32-gcc-posix

In WSL, two things have to be switched off for the duration of the build:

* The Windows directories that WSL adds to `PATH`. Their names contain
  spaces, which break the build.
* WSL's ability to
  [start Windows programs](https://docs.microsoft.com/windows/wsl/interop).
  With it, the `configure` scripts can run the programs they have just
  compiled and conclude that they are not cross-compiling.

Build using:

    PATH=$(echo "$PATH" | tr ':' '\n' | grep -v '^/mnt/' | paste -sd:) # WSL only: leave out the Windows directories
    sudo bash -c "echo 0 > /proc/sys/fs/binfmt_misc/WSLInterop" # WSL only: do not start Windows programs
    cd depends
    make HOST=x86_64-w64-mingw32
    cd ..
    ./autogen.sh
    CONFIG_SITE=$PWD/depends/x86_64-w64-mingw32/share/config.site ./configure --prefix=/
    make
    sudo bash -c "echo 1 > /proc/sys/fs/binfmt_misc/WSLInterop" # WSL only: start Windows programs again

Building the dependencies takes the longest. `make -j<n>` uses `n` processor
cores for it.

## Depends system

For further documentation on the depends system see [README.md](../depends/README.md) in the depends directory.

Installation
-------------

To create the installer and the stripped programs, run the following while
Windows programs are still switched off:

    make deploy

The installer is written to the top directory as
`bitcoin-efficient-<version>-win64-setup.exe` and the programs to `release/`.

After building in WSL, you can also copy the programs to a directory on the
Windows drive. This installs to `c:\workspace\bitcoin-efficient`, for example:

    make install DESTDIR=/mnt/c/workspace/bitcoin-efficient

The programs are not code-signed, so Windows may warn about them when they are
started for the first time.

Footnotes
---------

<a name="footnote1">1</a>: The Mingw-w64 packages install two compilers, one
for POSIX threads and one for Win32 threads, and select the Win32 one by
default. The headers for Win32 threads conflict with parts of the C++ standard
library that Bitcoin Efficient uses, in particular `std::mutex`, so the code
can only be built with the POSIX variant.
