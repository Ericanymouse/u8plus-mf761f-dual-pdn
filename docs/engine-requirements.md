# IMS engine requirements (not included)

The working setup needs a user-space IMS/VoLTE engine. The engine used in the
experiment was a modified build derived from
[`atopos31/simctl`](https://github.com/atopos31/simctl). That upstream project
had **no declared license** at the time of writing, so its source and binaries
are not redistributed in this repository. Obtain the engine from the upstream
author, or build an equivalent implementation yourself.

The boot wrapper in this repository expects a binary at
`/mnt/userdata/ims/u10s-ims.safe` (configurable via `U10S_ENGINE`) with the
following interface and behavior.

## Command line used by `scripts/u10s_run.sh`

```text
u10s-ims.safe \
  --mode volte \
  --cid 1 --iface wan1 --apn <IMS_APN> \
  --imsi <IMSI> --mcc <MCC> --mnc <MNC> \
  --at webat \
  --pcscf <comma-separated P-CSCF IPv6 addresses> \
  --skip-pani \
  --log <sms-log> --status <status-json> --outbox <outbox>
```

The engine must be an ARMv7-compatible executable for the ZX297520V3 userland
(on the tested device a static ARMv7 musl build).

The private variant used on the tested device also accepted `--bark-url` and
`--bark-test` for optional SMS forwarding; these flags are not required for the
base SMS/IMS functionality and the public wrapper does not pass them. See
[`sms-forwarding.md`](sms-forwarding.md).

## Required behavior

1. **Never write PDP contexts.** The engine must not issue `AT+CGDCONT`,
   `AT+CGACT`, or equivalents for setup/recovery in this U8+ configuration.
   Attempts to define/activate CID 2 on the tested U8+ drove the CP into
   `ZTE Trap`.
2. **No raw AT for this setup.** The tested variant uses `--at webat` and Web AT
   (`goahead`) for USIM AKA. It must not open raw `/dev/rpm1` or `/dev/rpm2`.
3. **Use the existing IMS PDN.** CID 1 / `wan1` must already be active with APN
   `ims`; the engine must only use it and wait for the global IPv6 address on
   `wan1`.
4. **P-CSCF override.** With `--pcscf`, the engine must use the supplied
   comma-separated IPv6 P-CSCF list for SIP REGISTER/IMS traffic. It must not
   depend on `AT+CGCONTRDP` over a raw port for P-CSCF discovery.
5. **Register and keep the IMS session alive** over the IMS PDN:
   - first REGISTER → USIM AKA (EAP-AKA over IMS AKA) via Web AT;
   - second REGISTER with the Gm/ESP security context (or equivalent
     implementation for the platform);
   - status JSON updated with state `registered` and the current IMS IPv6;
   - keepalive/refresh behavior, and re-registration after loss of the local
     IPv6 address or when the registration lifetime expires.
6. **Receive SMS** via SIP MESSAGE and decode 3GPP SMS (GSM-7 and UCS-2,
   concatenated short messages). Send RP-ACK / successful SIP responses so the
   network does not keep retrying the same message.
7. **Optional SMS-to-stock-DB bridge.** The tested engine inserts a helper via
   `LD_PRELOAD=/mnt/userdata/ims/smsdb.so` (fork/exec `/bin/true`), passing
   `sender\0timestamp\0text` on stdin. `helpers/smsdb.c` implements the stock
   `/mnt/userdata/etc_rw/sms.db` schema. The engine must at least write the SMS
   log (`--log`); the helper is optional but makes messages visible in the stock
   Web SMS page.
8. **Log/status paths** are supplied on the command line; the engine must create
   or update them. The boot wrapper captures stdout/stderr in
   `/mnt/userdata/ims/u10s_safe_run.log` by default.

## Optional Bark forwarding (testing variant)

The private engine variant tested in this project additionally had:

```text
--bark-url <https://api.day.app/<device-key>>   # optional, secret
--bark-test                                     # send one test and exit
```

When implemented, forwarding should run after the SMS is safely inserted into
`sms.db` and should use HTTPS with certificate and hostname verification. The
tested variant used mbedTLS 2.28.8, TLS 1.2, an embedded UserTrust RSA root and
a 4-second I/O timeout. The full URL/key must never be logged or committed.
See [`sms-forwarding.md`](sms-forwarding.md) for the tested JSON shape,
failure behavior and privacy caveats.

## Notes

- The command line above is the tested configuration. The engine's upstream may
  have evolved; make sure the flags you use match the binary's actual `--help`.
- USIM AKA via the stock Web AT endpoint requires the Web UI admin login. The
  tested engine uses the device-local Web UI; use your own admin password and do
  not leave a default password on an exposed network.
- The current wrapper uses static P-CSCF addresses from the local env file. If
  the carrier pool changes, update the env file or adapt the engine to discover
  P-CSCF without raw AT writes.
- The source of the tested engine is intentionally not included. Do not use an
  engine that writes PDP contexts just because it works on another ZX297520V3
  device (e.g. U10S): the U8+ firmware behaved differently in these experiments.
