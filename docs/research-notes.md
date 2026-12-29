# Research notes (sanitized)

These are selected findings from experimenting with a personal U8+ (MF761F) on
2026-12-28/29. Personal identifiers, message contents, message sender numbers,
subscriber numbers, Wi-Fi credentials, public/private addresses and raw logs are
intentionally omitted.

## Starting state

- The stock U8+ firmware is a data-only MiFi configuration: the default APN is
  `ctlte`, and the original NV had no IMS APN configured.
- The stock firmware **does** contain native SMS AT handling and a stock
  `sms.db` schema/Web SMS page, but without an IMS PDN this SIM's SMS service did
  not work in the tested setup.
- The platform is ZX297520V3, also used by ZTE U10S. Related public work:
  - [`atopos31/simctl`](https://github.com/atopos31/simctl) — user-space VoLTE/
    VoWiFi engine. It uses a dedicated CID 2 / `wan2` IMS PDN on U10S.
  - [`Cloud370/zx297520v3-notes`](https://github.com/Cloud370/zx297520v3-notes) —
    AMT root / backup / recovery research for the platform (no IMS support).
  - [`zx297520v3-mainline`](https://github.com/zx297520v3-mainline) — mainline
    loader/U-Boot research.
- The same-chip U10S method (writing `CGDCONT`/`CGACT` for CID 2) was **not**
  compatible with this U8+ firmware. Do not assume same SoC means same modem
  behavior.

## Approaches that did not work on this U8+

1. **Setting the main APN to `ims`.**
   - IMS registration and SMS reception could be made to work, but ordinary
     internet traffic stopped. Changing the main APN is not a solution for
     simultaneous internet + SMS.
2. **Stock MZ396 `zte_volte_main`.**
   - This older vendor IMS daemon was tried early on; it could drive the baseband
     into the `ZTE Trap` USB state and was abandoned.
3. **Writing CID 2 PDP contexts (`CGDCONT`/`CGACT`).**
   - Web AT `AT+CGDCONT` returned a modem error; raw AT attempts could activate
     CID 2 briefly, then put the U8+ into `ZTE Trap`. This happened even when
     using the secondary raw channel. The exact point of failure was not fully
     isolated; treat any PDP-context write as unsafe on this device.
4. **VoWiFi.**
   - The ePDG required a specific IKE proposal: AES-CBC-128 + PRF-HMAC-SHA1 +
     HMAC-SHA1-96 + DH group 2. Other proposals were rejected with
     `NO_PROPOSAL_CHOSEN`.
   - IKE_SA_INIT then succeeded, but IKE_AUTH was answered with EAP-Failure.
     The ePDG requested a private Notify 41101 (3GPP `DEVICE_IDENTITY`, IMEI in
     TBCD) before EAP; supplying it did not change the EAP-Failure.
   - The APN had to be `ims`; using `ctlte`/`internet` produced
     `AUTHENTICATION_FAILED`. With `ims` the ePDG never sent an AKA challenge.
     This was treated as a subscription/ePDG policy limitation for this SIM/device.
5. **Raw-AT-based IMS engine on the working dual-PDN.**
   - Even with CID 1/`wan1` global IPv6 and reachable P-CSCF addresses, starting
     the older engine that opened raw AT ports led to `ZTE Trap`. Switching to
     the Web-AT/no-raw-write engine fixed this.

## The state that worked

- CID 1 was active with APN `ims`; the stock stack then used CID 2 for `ctlte`
  internet (`default_cid=2`).
- The kernel's `wan1` interface was down after reboot by default; stock only
  configured `wan2`. The missing IPv6 setup was supplied by the vendor helper:

  ```sh
  /sbin/wan_ipv6.sh linkup pswan 1
  ```

  This helper calls `/sbin/zte_ipv6_slaac` to receive an RA, then adds a `/126`
  address and a source-based policy route in table 11. The `wan1` interface-id
  must be derived from its current link-local address each boot.
- The safe engine ran with `--cid 1 --iface wan1 --at webat` plus an explicit
  `--pcscf` list. It did not open raw AT and did not write PDP contexts.
- A boot supervisor (`u10s_run.sh`) + stock `/etc/rc` hook made the whole setup
  survive multiple reboots. After reboot, the engine re-registered and two test
  OTP SMS messages were received and written to the stock SMS DB. (Message
  contents and OTPs are not included here.)
- IPv4 and IPv6 internet continued to work on `wan2` while IMS was registered on
  `wan1`.

## SMS forwarding research

The goal was to carry the U8+ independently and still receive every SMS on an
iPhone. The options evaluated were:

- **ZeroTier on the U8+ itself:** not viable. The kernel has no `/dev/net/tun`
  and no TUN module; the userland is uClibc 0.9.33 with no libstdc++; the device
  has about 24 MB RAM and only a few hundred KiB free on `userdata`.
- **Mac relay or local webhook to iMessage:** useful when the U8+ and Mac are on
  the same LAN, but not for carrying the U8+ alone. Making the Mac reachable
  would require a public relay or an additional carried gateway.
- **Carrier-side SMS forwarding:** not a reliable general solution; the relevant
  China Telecom services were retired.
- **Direct HTTPS push:** the chosen approach. The U8+ is an outbound client and
  posts to a third-party push service; it needs no public listener, no port
  mapping and no Mac to be online.

The test used Bark. A private engine variant added an HTTPS POST JSON path
(mbedTLS TLS 1.2, certificate/hostname verification, embedded UserTrust root
certificate, 4-second timeout). Test pushes and real inbound SMS were
delivered on the device side. The implementation, endpoint and key are not
published; see [`sms-forwarding.md`](sms-forwarding.md).

Two storage controls followed the forwarding work: the SMS helper keeps only the
newest 100 rows, and the boot wrapper truncates active logs above 32 KiB. These
are implemented/documented in the public repository.

## Practical gotchas

- `wan1` can be present but `DOWN` with no link-local address. Bring it up before
  deriving the interface-id.
- The link-local/interface-id can change across boots; never hardcode it in NV.
- `wan1_ipv6_prefix_info` is read by the stock script. Clear stale `wan1_ipv6_*`
  values before calling it so a new RA prefix is acquired.
- Do not bounce `wan1` when the main IPv4 internet interface is the same one;
  that can remove the IPv4 default route. In the final layout the main internet
  is on `wan2`, so `wan1` can be managed independently.
- P-CSCF addresses can change between sessions. The public config example shows
  values observed on one carrier/SIM; always confirm from your own current
  `AT+CGCONTRDP=1` result.
- A USB replug is not a power cycle on a battery-powered U8+. `ZTE Trap` recovery
  requires a true power-off (hold the power button or disconnect the battery).
- For MTD backups use direct `adb pull /dev/mtdXro`. Reading MTD into device
  `/tmp` via `dd` was tried once and stalled the device's MTD access; it required
  a physical reboot. See [`backup-and-recovery.md`](backup-and-recovery.md).

## What was not solved

- Automating creation of the CID 1 `ims` / CID 2 `ctlte` state from a clean
  stock device without risking `ZTE Trap` was not completed. The boot wrapper
  only preserves/uses the existing state.
- The safe engine is not redistributed here because its upstream has no license.
- No custom firmware/kernel is required for the working layout; only the stock
  rootfs scripts and the external engine + helper.
- The tested Bark forwarding code is private for the same engine-license reason;
  the public repository documents its interface and behavior but does not ship
  the implementation.
