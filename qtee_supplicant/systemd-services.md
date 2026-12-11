# NAME

minkipc-systemd-services - systemd services for MinkIPC

# DESCRIPTION

MinkIPC provides systemd services to run the QTEE supplicant and prepare its
secure file system storage.

## Qteesupplicant Service

`qteesupplicant.service` runs `qtee_supplicant`, which loads listener libraries to
handle requests from QTEE. It requires a QCOM-TEE device at `/dev/tee0` and the
listener libraries enabled at build time.

Start `sfsconfig.service` before the supplicant to prepare the storage directories.
The supplicant's `After=sfsconfig.service` setting orders the services when both
are started; it does not start the storage configuration service automatically.

## Sfsconfig Service

`sfsconfig.service` runs `sfs_config` to create the following directories and set
their ownership to the configured user and group, with permissions `0755`:

- `/var/lib/tee/qtee_supplicant`
- `/var/lib/qtee_supplicant/vendor/tzstorage`

This service runs once and remains `active (exited)` after successful completion.

# BUILD CONFIGURATION

Follow the [MinkIPC build instructions](https://github.com/qualcomm/minkipc/blob/main/README.md#build-instructions).
Set `-DSYSTEMD_UNIT_DIR=/usr/lib/systemd/system` to generate and install the service
files, adjusting the path for your distribution.

Manual page generation is disabled by default. When systemd services are enabled,
set `-DBUILD_MANPAGES=ON` to generate this manual from `systemd-services.md` and
install it under `CMAKE_INSTALL_MANDIR/man7`. This requires `lowdown` on the build
machine; CMake reports an error if it cannot find it.

Yocto builds disable the `manpages` PACKAGECONFIG by default. Set
`PACKAGECONFIG:append:pn-minkipc = " manpages"` to enable it, which adds
`lowdown-native` as a build dependency and installs the manual. Lowdown is not
needed on the target system; reading the local manual requires a manual page
viewer.

Use `-DDISTRO_USER=<user>` and `-DDISTRO_GROUP=<group>` to configure the supplicant
account and storage directory ownership. Both default to `root`; custom accounts
and groups must exist on the target system.

# USAGE

After installation, enable and start the services on the target system:

```sh
sudo systemctl daemon-reload
sudo systemctl enable --now sfsconfig.service
sudo systemctl enable --now qteesupplicant.service
```

Check service status and logs:

```sh
systemctl status sfsconfig.service qteesupplicant.service
journalctl -b -u sfsconfig.service -u qteesupplicant.service
```

Open the locally installed service documentation with a manual page viewer:

```sh
man 7 minkipc-systemd-services
systemctl help qteesupplicant.service
systemctl help sfsconfig.service
```

# SEE ALSO

systemctl(1), journalctl(1), systemd.unit(5)
