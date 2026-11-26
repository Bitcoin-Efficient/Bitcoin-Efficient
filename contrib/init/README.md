Sample configuration files for:
```
systemd: bitcoin-efficientd.service
Upstart: bitcoin-efficientd.conf
OpenRC:  bitcoin-efficientd.openrc
         bitcoin-efficientd.openrcconf
CentOS:  bitcoin-efficientd.init
macOS:   org.bitcoin-efficient.bitcoin-efficientd.plist
```
have been made available to assist packagers in creating node packages here.

The files are inherited from Bitcoin Core, with the names and paths changed to
Bitcoin Efficient's. They have not been tested.

See [doc/init.md](../../doc/init.md) for more information.
