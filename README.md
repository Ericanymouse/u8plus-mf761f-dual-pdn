# U8+ (MF761F / ZX297520V3) Dual-PDN: Internet + IMS SMS

Research notes and boot-glue scripts for a **飞猫 U8+ / SZXF Mobile Boardband** MiFi
(`MF761F V1.1`, ZX297520V3 platform) that keep normal `ctlte` internet access while
receiving China Telecom IMS SMS on a dedicated `ims` PDN.

> **Status:** validated on one U8+ device, including multiple reboots (2026-12-29).
> This is **not** a flashable firmware, a turnkey distribution, or a guarantee that
> other firmware revisions behave the same. Read [Safety](#safety) first.
>
> The scripts here are a parameterized copy of the tested glue. The test run used
> a local env file with the real SIM IMSI and a separately supplied engine; those
> private values/artifacts are not included.

See [`PROJECT-STATUS.md`](PROJECT-STATUS.md) for the final verified state,
storage controls, Bark-forwarding scope and known limitations.

**English TL;DR:** A U8+ can run the ordinary `ctlte` data PDN on CID 2 / `wan2`
and an `ims` PDN on CID 1 / `wan1` at the same time. The stock firmware does not
bring up the secondary interface's IPv6 automatically; this repo shows how to use
the stock `wan_ipv6.sh` + `zte_ipv6_slaac` helper and a dedicated boot wrapper. The
IMS engine itself is **not included** here — see [What is not included](#what-is-not-included).

## What works

- IPv4 and IPv6 internet on `wan2` (CID 2, `ctlte`).
- Dedicated IMS IPv6 PDN on `wan1` (CID 1, `ims`).
- User-space IMS registration and SMS reception; received messages are written to
  the stock `/mnt/userdata/etc_rw/sms.db`, so they appear in the stock Web SMS page.
- The optional SMS DB helper keeps only the newest 100 rows, preventing unbounded
  growth of the SMS table (the limit is adjustable at build time).
- The boot wrapper truncates the active boot, engine and SMS logs when any grows
  past 32 KiB (`U10S_LOG_MAX_BYTES`), so logs cannot fill `/mnt/userdata`.
- On the tested device, a private engine extension also forwarded each SMS to
  Bark over HTTPS (POST JSON, TLS certificate validation). The engine/key are
  not included; see [`docs/sms-forwarding.md`](docs/sms-forwarding.md) and
  [`PROJECT-STATUS.md`](PROJECT-STATUS.md).
- Automatic recovery after a reboot: the boot wrapper waits for the network, brings
  `wan1` up, configures IPv6 with the stock helper, and starts the IMS engine.
- A small IPv6 watchdog that reconfigures `wan1` if its global address disappears.

## What is not included

| Excluded | Why |
|---|---|
| IMS engine binary/source (e.g. `u10s-ims.safe`) | The research engine is a derivative of [`atopos31/simctl`](https://github.com/atopos31/simctl). As of 2026-12-29 that repository has **no declared license**; no code or binaries from it are redistributed here. |
| Full firmware, MTD/NOR images, NV configs | They contain device-specific identifiers and proprietary firmware. They would also expose personal data. |
| `userdata`, `sms.db`, SMS logs, logs/status JSON | Contains IMEI/IMSI, phone numbers, SMS contents, network addresses and other personal data. |
| Bark endpoint/key and final local archive | The endpoint includes a push credential; the complete archive contains the SMS DB, keys, engine source and firmware. |
| Stock ZTE binaries/scripts | Not ours to redistribute. The boot wrapper calls the stock `/sbin/wan_ipv6.sh`; it is not copied here. |
| Real device config (`u10s.env`) | Contains the SIM IMSI and possibly other personal data. Use `config/u10s.env.example`. |

## Repository layout

```text
README.md
PROJECT-STATUS.md          final status, validation, storage and limitations
LICENSE                    MIT for this repository's original work
NOTICE.md                  upstream attribution and license notes
.gitignore
scripts/u10s_run.sh        boot supervisor (parameterized; no personal data)
config/u10s.env.example    generic config template
config/u10s.env.china-telecom.example
docs/architecture.md       boot/network/IMS data flow
docs/engine-requirements.md what the separately supplied IMS engine must do
docs/sms-forwarding.md     optional Bark HTTPS forwarding notes (private engine)
docs/research-notes.md     sanitized research findings and failed approaches
docs/backup-and-recovery.md MTD backup / Trap recovery notes
helpers/smsdb.c            optional SMS DB insert helper (stock sms.db schema)
helpers/README.md
```

## Requirements

- The device is your own U8+ / MF761F (or a device with a compatible stock
  `wan_ipv6.sh` / `zte_ipv6_slaac` implementation).
- Root/ADB access and the stock Web AT interface (`goahead`) running.
- A **separately obtained or built** IMS engine that satisfies
  [`docs/engine-requirements.md`](docs/engine-requirements.md). Place it at
  `/mnt/userdata/ims/u10s-ims.safe` (or point `U10S_ENGINE` at it).
- The reversed dual-PDN state already exists: CID 1 active with APN `ims` and
  CID 2 active with APN `ctlte`. This repository's boot wrapper **does not create
  PDN contexts** and does not send `CGDCONT`/`CGACT`; see the safety notes.

## How it works

| Purpose | CID / interface | Transport |
|---|---|---|
| IMS / SMS | CID 1 / `wan1` | dedicated IPv6 PDN, stock `wan_ipv6.sh` + `zte_ipv6_slaac` |
| Internet | CID 2 / `wan2` | IPv4 + IPv6 default route, `default_cid=2` |

Boot chain:

```text
/etc/rc
  └─ /mnt/userdata/ims/dstart /bin/sh /mnt/userdata/ims/u10s_run.sh &
       ├─ waits for a default IPv4 route (wan2)
       ├─ ifconfig wan1 up
       ├─ derives wan1's interface-id from its current link-local address
       ├─ /sbin/wan_ipv6.sh linkup pswan 1  (fresh RA prefix + policy route table 11)
       ├─ monitors wan1 global IPv6 and re-runs the stock helper if it disappears
       └─ runs u10s-ims.safe with the local config; restarts it every 10 s on exit
```

The IMS engine must be the **Web-AT / no-raw-AT** variant. The tested variant
uses `/mnt/userdata/ims/u10s-ims.safe` with:

```text
--mode volte --cid 1 --iface wan1 --apn ims
--at webat
--pcscf <comma-separated P-CSCF IPv6 list>
--imsi <SIM IMSI> --mcc <MCC> --mnc <MNC>
--skip-pani
--log /mnt/userdata/ims/u10s_sms.log
--status /mnt/userdata/ims/u10s_status.json
--outbox /mnt/userdata/ims/u10s.outbox
```

See [`docs/architecture.md`](docs/architecture.md) for the full flow and
[`docs/engine-requirements.md`](docs/engine-requirements.md) for the engine contract.

## Setup outline

1. Obtain/build a safe IMS engine and copy it to `/mnt/userdata/ims/u10s-ims.safe`
   (`chmod 755`). Do not use a variant that opens raw `/dev/rpm*` or writes
   `CGDCONT`/`CGACT` as part of this setup.
2. Copy `scripts/u10s_run.sh` to `/mnt/userdata/ims/u10s_run.sh` and make it
   executable.
3. Create `/mnt/userdata/ims/u10s.env` from
   [`config/u10s.env.example`](config/u10s.env.example), replacing the IMSI and
   P-CSCF list. Set mode `0600`; this file contains a SIM identifier.
4. Ensure the stock `/etc/rc` has the boot hook (exact path as installed on the
   tested device):

   ```sh
   if [ -x /mnt/userdata/ims/dstart ] && [ -x /mnt/userdata/ims/u10s_run.sh ]; then
       /mnt/userdata/ims/dstart /bin/sh /mnt/userdata/ims/u10s_run.sh &
   fi
   ```

   The `/etc/rc` file lives on the read-only rootfs. Modifying it requires the
   same method used by your existing root setup; no rootfs write script is
   included here.
5. Reboot and verify (see below).

A sanitized China Telecom example is in
[`config/u10s.env.china-telecom.example`](config/u10s.env.china-telecom.example).
The P-CSCF addresses there are carrier infrastructure addresses observed during
testing, not personal data; they may change. Obtain current values with
`AT+CGCONTRDP=1` and verify reachability from `wan1`.

## Verification

```sh
# IMS engine state (expected: "state":"registered" after startup)
adb shell cat /mnt/userdata/ims/u10s_status.json

# Internet
adb shell 'ping -c 2 223.5.5.5; ping -c 2 www.baidu.com'
adb shell 'ping6 -c 2 2400:3200::1'

# IMS interface and policy route
adb shell 'ip -6 addr show wan1; ip -6 route show table 11'
```

A received SMS should appear in `/mnt/userdata/etc_rw/sms.db` (and in the stock
Web SMS page). The engine log normally shows `REGISTERED 200 OK`,
`[SMS RECEIVED!!]` and the helper's `smsdb: inserted`.

## Safety

- **Do not blindly send `AT+CGDCONT` / `AT+CGACT` to this device.** In experiments
  on the U8+ MF761F, writing PDP contexts—especially for CID 2—drove the baseband
  into the `ZTE Trap` USB state. The working wrapper only reads/configures IPv6
  and starts an engine that uses Web AT for AKA and supplied P-CSCF addresses.
- A `ZTE Trap` needs a **true physical power-off** (battery-powered device; hold
  power or disconnect the battery), not just USB replug.
- Do not use raw `/dev/rpm1`/`/dev/rpm2` from an engine in this setup. The tested
  safe variant avoids them.
- Never publish `u10s.env`, `sms.db`, NV dumps, boot logs, or MTD images—they may
  contain personal identifiers and proprietary firmware.
- The tested wrapper was validated with an existing triple state (CID 1 = `ims`,
  CID 2 = `ctlte`, `default_cid=2`). This repository does not automate creating
  that state from a stock/clean device, and does not claim it is guaranteed on
  other firmware revisions.

## Credits and license

Original scripts, documentation and `helpers/smsdb.c` in this repository are
provided under the MIT license (see [`LICENSE`](LICENSE)). Upstream projects and
license caveats are listed in [`NOTICE.md`](NOTICE.md).
