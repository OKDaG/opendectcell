**Pre-release for testers. Nothing in this release has run on one of our boxes yet:** the fixes passed the unit tests, and some also a test with the real baresip or OpenWrt's real service manager in a container. Please report what you see. About 99 % of the code was written by AI agents and only smaller parts were reviewed by a human; there is no warranty whatsoever and use is purely experimental.

Packages and ready-made images for **OpenWrt {OPENWRT}** (kernel 6.12.122), built by GitHub Actions with the official SDK and ImageBuilder.

**The packages are signed with the project's key again.** Add `opendectcell-signing-key.pem` once (System > Administration > *Repo Public Keys*); then *Upload Package* in LuCI accepts them, without `--allow-untrusted`. The images need no key.

## Updating

The kernel module loads only on OpenWrt {OPENWRT}. A box on an older version has to move to {OPENWRT} first; the images below do that and update openDECTcell in one step. A sysupgrade that keeps the settings also keeps the chip firmware, the registered handsets and your own profiles. Make a backup first (System > Backup / Flash Firmware).

## Fixed since 0.3.7

- **SIP lines over TCP or TLS stay reachable.** An idle line lost its connection after 15 minutes and was still shown as registered; calls from outside did not arrive ([#34](https://github.com/openDECTcell/opendectcell/issues/34), thanks to @OKDaG).
- **A SIP account without a password** no longer keeps the accounts after it from registering ([#37](https://github.com/openDECTcell/opendectcell/issues/37)).
- **A changed SIP password or line works at once** after *Save & Apply*. Running SIP calls end when that happens ([#13](https://github.com/openDECTcell/opendectcell/issues/13)).
- **SIP over TLS uses the system's certificates** when no CA file is set.
- **A dialled call that no SIP line can carry is refused** instead of connecting to silence ([#14](https://github.com/openDECTcell/opendectcell/issues/14)).
- **Gigaset SL450:** the base now answers its question about software updates and names the "Emission mode" field. This should end the loop of "Keine Basis" messages ([#22](https://github.com/openDECTcell/opendectcell/issues/22)). Not confirmed on a handset yet.
- **The first call to a handset whose profile sets its capability** (the SL450 ax) carries the caller's information, so it should no longer ring silently after a restart.
- **Cell mode:** *Save & Apply* and *Leave cell mode* no longer load the chip while the DECT daemon is still running.
- **The verbose log** shows the messages of every handset, not only the first ([#17](https://github.com/openDECTcell/opendectcell/issues/17)).

## New

- A profile for the Gigaset SL450 ax.
- The install guide covers a first installation on a 7412 and the 7530s whose DECT data is at another place in flash. Four more handsets have entries in [status.md](https://github.com/openDECTcell/opendectcell/blob/main/docs/status.md).

## Known limits

- **FRITZ!Box 7412:** in rare cases the box's network dies when the service stops; it then needs a power cycle ([details](https://github.com/openDECTcell/opendectcell/blob/main/docs/7412-stop-hang.md)).
- **Gigaset C430H:** the red key does not reject a ringing call ([#15](https://github.com/openDECTcell/opendectcell/issues/15)).
- A cell announces three voice channels on every box. `dect-stubd` and `dect-cell` run as root.
- With a controller: this release has library API 160, and the controller's `main` matches it.

## Files

| Box | Packages | Image |
|---|---|---|
| FRITZ!Box 7520 / 7530 | `kmod-opendectcell-ipq40xx`, and `opendectcell`, `opendectcell-baresip`, `opendectcell-cell` for `arm_cortex-a7_neon-vfpv4` | `openwrt-{OPENWRT}-ipq40xx-generic-avm_fritzbox-7530-squashfs-sysupgrade.bin` (for the 7520 too) |
| FRITZ!Box 7412 | `kmod-opendectcell-lantiq`, `kmod-lantiq-ssc-pcm` (commit `829a378`), and the three for `mips_24kc` | `openwrt-{OPENWRT}-lantiq-xrx200-avm_fritz7412-squashfs-sysupgrade.bin` |
| FRITZ!Box 7362 SL | as for the 7412, plus `opendectcell-fritz7362sl`, `kmod-lantiq-tdm-pcm` (`4b3a55e`) and `kmod-lantiq-usif-uart` (`1789c38`) | `openwrt-{OPENWRT}-lantiq-xrx200-avm_fritz7362sl-squashfs-sysupgrade.bin` |
| All | `luci-app-opendectcell` (web pages), `opendectcell-carddav` (phonebook) | |

The DECT chip's firmware is not included and never will be: you take it from an official FRITZ!OS image ([how](https://github.com/openDECTcell/opendectcell/blob/main/docs/firmware-sourcing.md)). The way through a first installation is in the [install guide](https://github.com/openDECTcell/opendectcell/blob/main/docs/install.md). Check the files with `sha256sum -c SHA256SUMS --ignore-missing`.
