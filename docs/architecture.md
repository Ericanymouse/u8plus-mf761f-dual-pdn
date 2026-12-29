# Architecture

## Platform

- Device: 飞猫 U8+ / SZXF Mobile Boardband, model **MF761F V1.1**
- SoC: ZX297520V3 (same platform family as ZTE U10S)
- Stock kernel: Linux 3.4.110-rt140, ARMv7, JFFS2 rootfs/userdata
- Stock Web UI: `goahead` on `192.168.0.1`, including a Web AT endpoint

The stock firmware supports the normal data APN (`ctlte`) and exposes the
standard LTE modem interfaces (`wan1`, `wan2`, ...). On the tested firmware the
stock network manager only brings up the **default** data PDN. The IMS PDN was
present in the modem but its interface was not configured for IPv6 automatically.

## The working layout

| Role | CID | Interface | APN | Address family |
|---|---:|---|---|---|
| IMS + SMS | 1 | `wan1` | `ims` | IPv6 (global address + link-local) |
| Internet | 2 | `wan2` | `ctlte` | IPv4v6 |

Relevant runtime values observed in this state:

```text
AT+CGDCONT?
  +CGDCONT: 1,"IPV4V6","ims",...
  +CGDCONT: 2,"IPV4V6","ctlte",...

AT+CGACT?
  +CGACT: 1,1
  +CGACT: 2,1

default_cid=2
wan_apn=ctlte
apn_mode=manual
apn_index=1
pdp_type=IPv4v6
default_apn=ctlte
IMS_APN=ims
NET_IMS_CAP=1
SMS_OVER_IP=1
```

`default_cid=2` is what the stock stack used after the IMS context was moved to
CID 1. The test device kept this state across normal reboots. **The boot wrapper
in this repository does not create or modify PDP contexts**; it assumes this
state already exists. See the safety notes before attempting to recreate it.

## Boot flow

```text
/etc/rc
  │  (after goahead; part of the normal services)
  └─ if [ -x .../dstart ] && [ -x .../u10s_run.sh ]; then
         .../dstart /bin/sh .../u10s_run.sh &
     fi
```

`u10s_run.sh` performs:

1. Wait for a default IPv4 route (the ordinary `wan2` / CID 2 data call).
2. `ifconfig wan1 up`.
   - Stock firmware does not automatically bring up the secondary PDN interface.
   - Before it is up, `wan1` has no link-local address and `/proc/net/if_inet6`
     has no `wan1` entry.
3. Derive the interface-id from the current link-local address.
   - The low 64 bits of `fe80::<iid>` are stored in NV as
     `wan1_ipv6_interface_id`. The value can change after a reboot (the interface
     MAC/link-local is not stable), so it must be computed each boot.
4. Clear stale `wan1_ipv6_*` NV state and run the stock helper:

   ```sh
   /sbin/wan_ipv6.sh linkup pswan 1
   ```

   The stock script runs `/sbin/zte_ipv6_slaac -i wan1`, receives a Router
   Advertisement from the IMS PDN, sets `wan1_ipv6_prefix_info`, then adds the
   global address and policy route. Because `cid=1 != default_cid=2`, it also
   installs `from <wan1-global> lookup 11` and a default route in table 11.
5. Start a 20-second watchdog that re-runs step 3–4 if the global address on
   `wan1` disappears. The same loop truncates the active boot/engine/SMS logs
   when any exceeds `U10S_LOG_MAX_BYTES` (default 32768 bytes).
6. Start the safe IMS engine with `--cid 1 --iface wan1` and restart it every
   10 seconds if it exits.

The engine binds its IPv6 UDP socket to `wan1` and uses the address sourced from
that interface. The source-based policy route sends only this IMS traffic through
the IMS PDN; ordinary internet traffic continues to use `wan2`'s main routing
table.

## SMS path

```text
SIP MESSAGE over the IMS PDN
  → engine decodes 3GPP SMS (GSM 7-bit / UCS-2, concatenated parts)
  → engine logs [SMS RECEIVED!!]
  → helper (smsdb.so, built from helpers/smsdb.c) inserts a row into
      /mnt/userdata/etc_rw/sms.db and keeps the newest 100 rows
  → optional private engine extension: HTTPS POST JSON to Bark
  → stock Web SMS page reads that DB
```

The helper deliberately mirrors the stock schema and checks for duplicate
messages before inserting. It also deletes rows older than the newest
`SMSDB_KEEP_MAX` (default 100), so the SMS table cannot grow without bound.
The engine that forks `/bin/true` with
`LD_PRELOAD=/mnt/userdata/ims/smsdb.so` is part of the separately supplied engine;
the helper's interface is described in [`helpers/README.md`](../helpers/README.md).
The optional Bark forwarding path is described in
[`sms-forwarding.md`](sms-forwarding.md); its implementation and key are not
included.

## What the AKA path uses

The safe engine variant used for this experiment takes `--at webat`:

- USIM AKA is sent via the stock Web AT HTTP endpoint (`goahead`) instead of
  opening raw `/dev/rpm1` or `/dev/rpm2`.
- P-CSCF addresses are passed explicitly with `--pcscf`; the engine does not try
  to write or recreate the IMS PDN.
- This avoids the raw AT writes which repeatedly crashed/trapped the U8+ baseband
  during research.

The exact engine implementation is not included; see
[`engine-requirements.md`](engine-requirements.md).
