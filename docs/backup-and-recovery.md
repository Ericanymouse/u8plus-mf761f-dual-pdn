# Backup and recovery notes

## Back up the flash safely (read-only)

The U8+ exposes six MTD partitions (64 KiB–9.4 MiB). A backup can be read with
`adb pull` directly from `/dev/mtdXro`; this worked reliably and gives byte-exact
images. Do **not** write the partition through `/tmp` on the device (`dd ... of=/tmp/...`)
before pulling; in this experiment that stalled MTD access and forced a physical
power cycle. The initial attempt with `adb exec-out dd` also failed on this
older adbd, while direct `adb pull` worked.

```sh
SERIAL=<your-adb-serial>          # never let adb pick another attached device
OUT="u8-backup-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$OUT"
adb -s "$SERIAL" shell 'cat /proc/mtd' > "$OUT/partitions.txt"
for i in 0 1 2 3 4 5; do
  adb -s "$SERIAL" pull "/dev/mtd${i}ro" "$OUT/mtd${i}.bin"
done
```

Verify each image against `md5sum /dev/mtdXro` from the device; record sizes and
hashes in the backup. The original backup included partitions named `zloader`,
`nvrofs`, `uboot`, `imagefs`, `rootfs`, and `userdata`; use the names from your
own `/proc/mtd`.

**Privacy:** MTD images include NV/IMEI/IMSI/Wi-Fi credentials, the SMS DB and
other personal data. Keep them private and never publish them. The tested
backup was kept separately from this repository.

## Recovering from `ZTE Trap`

The U8+ can enumerate as USB product `ZTE Trap` (example USB ID `6610:0407`)
during certain modem failures. Ordinary ADB, LAN/Web and SMS stop working.

1. Stop issuing AT/ADB/Web commands.
2. Power the device fully off. Because it is battery-powered, unplugging USB is
   not enough: hold the power button long enough to force off, or disconnect the
   battery if possible. Confirm the `ZTE Trap` USB device disappears from the
   host.
3. Wait briefly and power it on. On the tested device the saved CID 1 `ims` /
   CID 2 `ctlte` state then came back, and the boot wrapper restored IPv6 and the
   engine automatically.
4. If a truly cold boot still lands in `ZTE Trap`, stop repeating power cycles;
   recovery then requires the platform's USB BootROM loader / AMT / hardware
   boot-entry path. The related projects linked in [`NOTICE.md`](../NOTICE.md)
   document research in that area (including USB boot via the Boot pin), but
   none of it was validated on the U8+ for this project. Do not blindly write
   flash images or use another device's bootloader.

## What to verify after recovery

```sh
adb shell 'cat /proc/uptime; ps | grep -E "u10s-ims|u10s_run.sh"'
adb shell 'cat /mnt/userdata/ims/u10s_status.json'   # state: registered
adb shell 'ping -c 2 223.5.5.5; ping -c 2 www.baidu.com; ping6 -c 2 2400:3200::1'
adb shell 'ip -6 addr show wan1; ip -6 route show table 11'
```

A received SMS should create a row in `/mnt/userdata/etc_rw/sms.db` and show up
in the stock Web SMS page. Keep backups and raw logs private.