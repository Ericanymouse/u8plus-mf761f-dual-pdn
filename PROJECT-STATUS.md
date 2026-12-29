# Final project status

**As of 2026-12-29, the functional work on the tested U8+ is complete.**

The device keeps normal IPv4/IPv6 internet on `wan2` (CID 2, APN `ctlte`) while
an IMS session on `wan1` (CID 1, APN `ims`) receives SMS. Received SMS are
written to the stock `/mnt/userdata/etc_rw/sms.db` and, on the tested private
engine variant, forwarded to Bark over HTTPS. The boot hook survives reboots.

This public repository contains the sanitized documentation, boot-glue scripts,
config templates and the original SMS-to-database helper. It does **not**
contain the IMS engine source/binaries, a Bark key, SMS data, NV data or
firmware.

## Verified outcomes

- **Dual PDN:** internet on `wan2`; IMS registration and SMS on `wan1`.
- **Reboot recovery:** the stock `/etc/rc` hook starts `u10s_run.sh`;
  `wan1` IPv6 is configured with the stock helper; the engine re-registers.
- **SMS database:** messages appear in the stock Web SMS page. The helper keeps
  only the newest 100 rows (`SMSDB_KEEP_MAX`).
- **Bark forwarding (private engine variant):** each received SMS is inserted
  into the database and then sent with an HTTPS POST JSON request. A test push
  was confirmed received on the phone; two real inbound SMS produced matching
  `[BARK] push delivered` log records and grew the database from 8 to 10 rows.
- **Log cap:** the boot wrapper clears the active boot, engine and SMS logs when
  any exceeds 32 KiB (`U10S_LOG_MAX_BYTES`, default 32768). The cap was tested
  on the device; the engine remained registered while logs were trimmed.
- **Current final snapshot:** IMS `state=registered`; 10 SMS rows; about 596 KiB
  free on `/mnt/userdata`.

The full local private archive holds final userdata, SMS DB, the Bark endpoint,
engine source/binaries, build dependencies, rollback files and earlier full
backups. It is intentionally not published.

## SMS path

```text
SIP MESSAGE over IMS
  -> engine: decode 3GPP SMS (GSM-7/UCS-2, concatenated parts)
  -> helper via LD_PRELOAD: deduplicate, INSERT into sms.db,
                            keep newest SMSDB_KEEP_MAX rows
  -> optional bark_push(): HTTPS POST JSON to the configured Bark endpoint
  -> stock Web SMS page reads sms.db
```

The engine variant used in the experiment calls the Bark endpoint synchronously
after the database insert and before the SMS RP-ACK. See
[`docs/sms-forwarding.md`](docs/sms-forwarding.md) for the tested interface and
privacy/operational caveats.

## Storage controls in this repository

| Control | Implementation |
|---|---|
| SMS rows | `helpers/smsdb.c`: delete rows older than the newest `SMSDB_KEEP_MAX` (default 100) after each insert. |
| Logs | `scripts/u10s_run.sh`: every 20 s, truncate `u10s_boot.log`, the helper/engine log and the SMS log when they exceed `U10S_LOG_MAX_BYTES` (default 32768). |
| Whole userdata | Not managed automatically; the local archive includes a current userdata snapshot and MTD5 image. |

Log truncation does not keep a `.prev` copy; it deliberately frees space instead
of doubling storage use.

## Public vs private

Published here:

- sanitized architecture, research, backup/recovery and engine-interface notes;
- `scripts/u10s_run.sh`, config examples, and `helpers/smsdb.c`.

Kept private:

- IMS engine source/binaries (the upstream `atopos31/simctl` has no license);
- Bark endpoint/device key, SIM identifiers, phone numbers, SMS contents,
  IMEI/IMSI, NV configuration and full `userdata`;
- firmware/MTD backups and the complete local project archive.

## Known limitations and optional hardening

- The tested engine passes the Bark endpoint (including its key) as a
  `--bark-url` command-line argument, so a local process running with the same
  privileges can see it in `ps`. Reading the endpoint from a 0600 file via a
  new `--bark-url-file` option would be safer.
- Bark forwarding is a single synchronous attempt with a 4-second I/O timeout;
  there is no retry queue for offline periods. The local SMS database remains
  authoritative.
- Log handling is full truncation at the threshold, not a ring buffer that
  retains the newest bytes.
- Deleting old SMS rows frees pages inside SQLite but does not shrink the file;
  the freed pages are reused. No periodic `VACUUM` is implemented.
- The helper does not update stock NV counters such as `sms_unread_count`; the
  stock Web UI unread counter may be stale even though the SMS table is correct.
- The public wrapper does not pass the optional Bark flags. They are supported
  only by the separately supplied private engine variant.

No functional task remains open; the items above are optional hardening or
operational choices.
