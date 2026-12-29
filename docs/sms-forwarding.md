# SMS forwarding to Bark (tested private engine variant)

This note documents the SMS forwarding extension used in the experiment. The
engine source and binary are **not included** in this repository (see
[`NOTICE.md`](../NOTICE.md)). The descriptions below are not a redistributed
implementation.

## Why direct HTTPS push

The goal was for the battery-powered U8+ to be carried independently and still
report every SMS to an iPhone. Alternatives considered:

- **ZeroTier on the U8+ itself** was not viable: the kernel has no TUN device,
  the userland is uClibc without libstdc++, and the device has roughly 24 MB
  RAM with little free storage.
- **Mac relay / iMessage** requires the U8+ to reach the Mac, which needs a
  public relay or a separate carried gateway.
- **Carrier SMS forwarding** is not a dependable general solution and the
  relevant China Telecom services were retired.

The chosen model is therefore: the U8+ is an outbound HTTPS client. It needs no
public listener, no port mapping and no Mac to be online. It posts to a
third-party push endpoint (Bark in this test).

## Engine interface used in the test

In addition to the base engine options, the tested private variant accepted:

```text
u10s-ims \
  ...base options... \
  --bark-url <https://api.day.app/<device-key>> \
  ... \
  [--bark-test]
```

`--bark-test` sends one notification with sender `TEST` and exits without
starting IMS. The device-side check returned:

```text
[BARK] push delivered
U8_BARK_TEST_RC=0
```

The public `scripts/u10s_run.sh` in this repository does not pass these flags;
they are only meaningful with an engine that implements them.

## HTTPS/TLS behavior

The tested implementation used mbedTLS 2.28.8 with a minimal TLS 1.2 client
configuration:

- `MBEDTLS_SSL_VERIFY_REQUIRED` certificate validation and hostname/SNI check;
- RSA chain validation, ECDHE_RSA key exchange, AES-GCM suites and SHA-256/384;
- entropy from `/dev/urandom`;
- embedded `USERTrust RSA Certification Authority` root certificate (the
  observed `api.day.app` chain was ZeroSSL → Sectigo cross-signed root →
  USERTrust);
- connect, send and receive timeouts of about 4 seconds.

The HTTP request is a POST to the configured base URL with
`Content-Type: application/json`. The JSON shape used was:

```json
{
  "title": "U8+ SMS",
  "body": "From: <sender>\nTime: <timestamp>\n\n<message>",
  "group": "u8-sms"
}
```

The endpoint and SMS text are not written to the engine log by this code. The
device-side engine did not print the base URL or the body.

## Send point and failure behavior

The engine calls the forwarding function after the SMS has been inserted into
`sms.db` and before sending the SMS RP-ACK. Consequences:

- the local SMS database is written even if the push fails;
- a slow or unreachable push endpoint can delay the RP-ACK by up to the I/O
  timeout;
- there is no retry queue; a failed push is only logged as failed.

## Storage and privacy caveats

- The full Bark endpoint contains a device key. It must be treated as a secret;
  it is not in this repository and should never be committed.
- In the tested variant the endpoint is passed as `--bark-url`, so it is visible
  in `ps` to processes with the same privileges. A future implementation should
  read it from a mode-0600 file instead.
- A public Bark server sees the SMS text. Use a self-hosted server or encrypted
  push if that is not acceptable.
- SMS rows are kept only up to `SMSDB_KEEP_MAX` (default 100) by the helper, and
  logs are truncated by the boot wrapper at `U10S_LOG_MAX_BYTES` (default
  32768). Bark's own app history is separate from the U8+ database.

## Reproducing safely

If you add this to your own engine:

1. Do the HTTPS work in a small isolated module with its own timeout and CA
   validation; never disable certificate verification.
2. Call it only after the SMS is safely stored.
3. Keep the URL/key out of logs, command lines and public config files.
4. Test with `--bark-test` before switching the live engine, and confirm the
   notification on the phone.
5. Add retry/backoff or an offline queue if you need guaranteed notifications;
   the tested variant does not have one.

The upstream Bark app is [Finb/Bark](https://github.com/Finb/Bark). This project
does not redistribute Bark code or credentials.
