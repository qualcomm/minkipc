# fsp_client

CLI client for Factory Safe Provisioning (FSP). It loads the `fspapp` Trusted
Application into QTEE and uses its `IFSPApp` interface to read a device's
public key or to provision a key from a clear or encrypted keybox.

## Factory Safe Provisioning

FSP is used only to provision UIE keys (`UIE_KEY_0_FEATURE_ID` and
`UIE_KEY_1_FEATURE_ID`) on a device in the factory. The private key is
generated and kept inside QTEE and never leaves it. The matching public key can
be read back with `get_public_key`, for example to encrypt a keybox for that
device. The keybox is then supplied to `provision_key` as a file, either clear
or encrypted.

## Usage

```
fsp_client -a <app_name> -c <cmd_id> -d <feature_id> [-f <file>] [-e <0|1>]
```

| Option | Description |
|---|---|
| `-a, --app_name <name>` | Name of the secure app; its image is `<name>.mbn` |
| `-c, --cmd_id <id>` | Command: `1` get_public_key, `2` provision_key |
| `-d, --feature_id <id>` | Feature ID of the key (see `idl/IFSPApp.idl`); `provision_key` accepts only the UIE key IDs |
| `-f, --file <path>` | Keybox file, required for `provision_key` |
| `-e, --encrypted <0\|1>` | Keybox encryption status: `0` clear, `1` encrypted (default) |
| `-h, --help` | Show usage |

The TA image is read from `<TA_DIR>/<device name>/<app_name>.mbn`. Device names
come from the device tree `compatible` property, most specific first, with the
vendor prefix removed.

## Build

Gated by the top-level `BUILD_FSP_CLIENT` CMake option (default `ON`). The TA
directory defaults to `/usr/lib/qtee-tas` and can be changed with
`-DTA_DIR=<path>`.

```
cmake .. -DBUILD_FSP_CLIENT=ON
cmake --build . --target fsp_client
```
