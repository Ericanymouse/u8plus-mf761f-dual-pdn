# smsdb.c

`helpers/smsdb.c` is an optional shared-library helper that inserts a received
SMS into the stock U8+ SMS database and then trims the table to the newest
`SMSDB_KEEP_MAX` rows:

```text
/mnt/userdata/etc_rw/sms.db
```

It was written for the stock SQLite schema used by the tested U8+ firmware. The
schema has columns such as `Number`, `Content`, `Year`, `Month`, `Day`, `Hour`,
`Minute`, `Second`, `Mktime`, `Mem_Store`, `Tp_Dcs` and `DisplayMode`. The helper
deduplicates by sender/content/time before inserting, keeps the newest
`SMSDB_KEEP_MAX` messages (default 100), and writes `smsdb: inserted` or
`smsdb: duplicate skipped` on stderr. Deleting old rows does not shrink the
SQLite file immediately, but the freed pages are reused by later inserts.

## Interface

The IMS engine used by this project is not included (see
[`NOTICE.md`](../NOTICE.md)). In the tested variant it forks a child that
executes `/bin/true` with `LD_PRELOAD=/mnt/userdata/ims/smsdb.so` and feeds it on
stdin:

```text
<sender>\0<YYYY-MM-DD HH:MM:SS>\0<text>
```

The constructor reads stdin, parses the timestamp, opens the stock database with
SQLite and inserts the message. The timestamp is converted to a `Mktime` value
using UTC+8 in the original helper; adapt that for your carrier/timezone.

## Build notes

- Compile as a shared library for the target ARMv7 userland (the tested device
  uses a soft-float ARMv7 musl toolchain and the stock SQLite library).
- Needs SQLite 3 headers; SQLite itself is public domain.
- On the tested device the helper lived at `/mnt/userdata/ims/smsdb.so`.
- Build-time overrides: `-DSMSDB_KEEP_MAX=100` (retained messages) and
  `-DSMSDB_PATH='"/path/to/sms.db"'` (mostly useful for testing).
- This repository does not ship a prebuilt `.so` or an engine that calls it. The
  helper is provided for reference/reuse under the repository's MIT license.
