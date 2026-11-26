# `bitcoin-efficient.conf` Configuration File

The configuration file is used by `bitcoin-efficientd`, `bitcoin-efficient-qt` and `bitcoin-efficient-cli`.

All command-line options (except for `-?`, `-help`, `-version` and `-conf`) may be specified in a configuration file, and all configuration file options (except for `includeconf`) may also be specified on the command line. Command-line options override values set in the configuration file and configuration file options override values set in the GUI.

## Configuration File Format

The configuration file is a plain text file and consists of `option=value` entries, one per line. Leading and trailing whitespaces are removed.

In contrast to the command-line usage:
- an option must be specified without leading `-`;
- a value of the given option is mandatory; e.g., `regtest=1` (for chain selection options), `noconnect=1` (for negated options).

### Blank lines

Blank lines are allowed and ignored by the parser.

### Comments

A comment starts with a number sign (`#`) and extends to the end of the line. All comments are ignored by the parser.

Comments may appear in two ways:
- on their own on an otherwise empty line (_preferable_);
- after an `option=value` entry.

### Network specific options

Network specific options can be:
- placed into sections with headers `[main]` (not `[mainnet]`) or `[regtest]`. Bitcoin Efficient has no test network or signet;
- prefixed with a chain name; e.g., `regtest.maxmempool=100`.

Network specific options take precedence over non-network specific options.
If multiple values for the same option are found with the same precedence, the
first one is generally chosen.

This means that given the following configuration, `regtest.rpcport` is set to `3000`:

```
regtest=1
rpcport=2000
regtest.rpcport=3000

[regtest]
rpcport=4000
```

## Configuration File Path

The configuration file is not automatically created; you can create it using your favorite text editor. By default, the configuration file name is `bitcoin-efficient.conf` and it is located in the Bitcoin Efficient data directory, but both the data directory and the configuration file path may be changed using the `-datadir` and `-conf` command-line options.

The `includeconf=<file>` option in the `bitcoin-efficient.conf` file can be used to include additional configuration files.

### Default configuration file locations

Operating System | Data Directory | Example Path
-- | -- | --
Windows | `%APPDATA%\BitcoinEfficient\` | `C:\Users\username\AppData\Roaming\BitcoinEfficient\bitcoin-efficient.conf`
Linux | `$HOME/.bitcoin-efficient/` | `/home/username/.bitcoin-efficient/bitcoin-efficient.conf`
macOS | `$HOME/Library/Application Support/BitcoinEfficient/` | `/Users/username/Library/Application Support/BitcoinEfficient/bitcoin-efficient.conf`

You can find an example bitcoin-efficient.conf file in [share/examples/bitcoin-efficient.conf](../share/examples/bitcoin-efficient.conf).
