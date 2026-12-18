# Install the driver

Packages are attached to each [release](https://github.com/grodansparadis/vscpl2drv-automation/releases), with SHA256SUMS files to check them:

| System | Package |
|--------|---------|
| Raspberry Pi OS 64-bit | `vscpl2drv-automation_x.y.z_arm64.deb` |
| Raspberry Pi OS 32-bit | `vscpl2drv-automation_x.y.z_armhf.deb` |
| Debian, Ubuntu (PC) | `vscpl2drv-automation_x.y.z_amd64.deb`, or the `.tar.gz` for other Linux systems |
| Windows (64-bit) | `vscpl2drv-automation_x.y.z-windows-x64.zip` |
| macOS 11 or later (Apple silicon and Intel) | `vscpl2drv-automation_x.y.z-macos.tar.gz` |

## Install with apt

Released packages (`vscpl2drv-automation`) are served by the signed VSCP apt repository
[apt.vscp.org](https://apt.vscp.org), for Debian and Raspberry Pi OS (bullseye, bookworm and trixie) and Ubuntu (jammy and noble).
Add the repository once:

```bash
curl -fsSL https://apt.vscp.org/vscp-archive-keyring.gpg \
  | sudo tee /usr/share/keyrings/vscp-archive-keyring.gpg >/dev/null
. /etc/os-release
echo "deb [signed-by=/usr/share/keyrings/vscp-archive-keyring.gpg] https://apt.vscp.org/ $VERSION_CODENAME main" \
  | sudo tee /etc/apt/sources.list.d/vscp.list
sudo apt update
```

then install with

```bash
sudo apt install vscpl2drv-automation
```

and `sudo apt upgrade` brings new releases. Not every release is built for
every distribution and architecture: if apt does not find the package or the
newest version, take it from the
[releases page](https://github.com/grodansparadis/vscpl2drv-automation/releases). See the
[VSCP apt repository](https://github.com/grodansparadis/vscp/wiki/VSCP-apt-repository) wiki page for more.

## Linux and the Raspberry Pi

```bash
sudo apt install ./vscpl2drv-automation_x.y.z_arm64.deb
```

The driver is installed as */var/lib/vscp/drivers/level2/libvscpl2drv-automation.so*, the man page as *vscpl2drv-automation(1)* and a sample configuration as */usr/share/vscpl2drv-automation/automation.json*.

Copy the sample configuration to */etc/vscp/* and set your place in it:

```bash
sudo cp /usr/share/vscpl2drv-automation/automation.json /etc/vscp/automation.json
sudo nano /etc/vscp/automation.json
```

The driver logs to */var/log/vscp/vscpl2drv-automation.log* with the sample configuration: the folder must exist and be writable by the user the daemon runs as.

The driver uses the computer's time zone for "local midnight" and the times in the log. Check it with `timedatectl` (set it with `sudo timedatectl set-timezone Europe/Stockholm`). The events themselves carry UTC time.

## Windows

Unpack the ZIP file. *bin/vscpl2drv-automation.dll* is the driver and *share/vscpl2drv-automation/automation.json* a sample configuration. Put them where your VSCP software expects drivers and configurations, and give the paths in its driver configuration. The driver needs no other DLL.

## macOS

Unpack the tar.gz file. *lib/libvscpl2drv-automation.dylib* is the driver (one library for Apple silicon and Intel) and *share/vscpl2drv-automation/automation.json* a sample configuration. The library is not signed: if macOS refuses to load it, remove the quarantine mark with `xattr -d com.apple.quarantine libvscpl2drv-automation.dylib`.

## Use with the VSCP daemon

Add the driver to the daemon's configuration file (*/etc/vscp/vscpd.json*), see [Configure the driver](./configure.md), and restart the daemon:

```bash
sudo systemctl restart vscpd
```

## Build from source

See [Build the driver from source](./build.md).

[filename](./bottom-copyright.md ':include')
