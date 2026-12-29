# Notices and upstream attribution

This repository contains original documentation and scripts for an experiment on
a personal U8+ (MF761F) MiFi. No firmware, partition images, NV data, SMS
databases, personal identifiers, or upstream engine source/binaries are included.

## Referenced projects

- [`atopos31/simctl`](https://github.com/atopos31/simctl) — U10S (ZX297520V3)
  VoLTE/VoWiFi console and user-space IMS engine. At the time of writing
  (2026-12-29) the repository has **no declared license** (`license: null` in the
  GitHub API). No source, patches, or binaries from this project are
  redistributed here. The IMS engine used by this experiment is a modified
  derivative of that work and is intentionally omitted. Obtain the engine from
  its author or add a proper license/grant before redistributing it.
- [`Cloud370/zx297520v3-notes`](https://github.com/Cloud370/zx297520v3-notes) —
  MIT-licensed AMT/root and backup notes for ZX297520V3. No code from it is
  included here.
- [`zx297520v3-mainline`](https://github.com/zx297520v3-mainline) — platform/U-Boot
  and USB-loader research; linked for reference only.
- [`WifiChan/zx_usb_download`](https://github.com/WifiChan/zx_usb_download) —
  second USB download implementation; linked for reference only.

## Vendor firmware

Stock ZTE/飞猫 binaries, scripts and configuration keys referenced in the docs are
the property of their respective owners. They are described for interoperability
and research; they are not redistributed.

## External services

- [Bark](https://github.com/Finb/Bark) is a third-party iOS push notification
  service/app. No Bark client/server code, endpoint or device key is included in
  this repository. The tested forwarding extension is described only in
  [`docs/sms-forwarding.md`](docs/sms-forwarding.md).

## Original helper

`helpers/smsdb.c` in this repository is the SMS-to-stock-database helper original
to this project. It is licensed under the repository's MIT license. It uses
SQLite via the system/library headers; SQLite is in the public domain.
