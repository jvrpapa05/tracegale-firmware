# Tracegale Device Protocol 1

| | |
|---|---|
| **Protocol version** | 1 |
| **Revision** | 1.0 |
| **Matches release** | Tracegale 1.1.0 |
| **Date** | 20 December 2026 |
| **Status** | In force since Tracegale 1.0.0, and kept compatible through every 1.x release |
| **Author** | John Papa |
| **Copyright** | © 2026 PHITES Embedded Research and Development on Engineering |
| **Licence** | Apache License 2.0 |

## Notice

Copyright © 2026 PHITES Embedded Research and Development on Engineering. This document is part of Tracegale and is licensed
under the Apache License, Version 2.0. You may use, copy, modify and distribute it under that licence's terms, available at
<https://www.apache.org/licenses/LICENSE-2.0>.

This document is provided "as is", without warranties or conditions of any kind, express or implied. In no event shall the
authors or copyright holders be liable for any claim, damages or other liability arising from or in connection with this
document or the use of the information in it.

The authors may change this specification without notice. The revision on the cover and the revision history in §14 say
which text you have. The latest revision is at <https://jvrpapa05.github.io/tracegale-firmware/reference/protocol/specification/>.

All company, brand and product names may be trademarks of their respective owners.

## 1 Introduction

### 1.1 Purpose and scope

This document specifies the Tracegale Device Protocol, version 1: the messages a device and a Tracegale server exchange to
check in, report crashes, metrics and logs, download firmware updates, and enroll.

It's written for anyone who implements either side without Tracegale's own code, and for anyone who reads or checks what
goes over the wire. A device that uses Tracegale's firmware module needs none of it.

The protocol defines messages, the procedures that use them, and how they're carried over HTTPS and over MQTT. It doesn't
define the link underneath, such as Ethernet, Wi-Fi or cellular, which belongs to the device's application, nor the
server's admin API, which is specified separately.

### 1.2 Conventions

The key words MUST, MUST NOT, REQUIRED, SHALL, SHALL NOT, SHOULD, SHOULD NOT, RECOMMENDED, MAY and OPTIONAL are to be
interpreted as described in BCP 14 (RFC 2119 and RFC 8174) when, and only when, they appear in capitals, as shown here.

In this document:

- Message types are written in capitals, as `HELLO`. Fields are written as `fw_version`, and constants and error codes as
  `server_busy`.
- **D** is the device and **S** is the server. "D to S" is a message the device sends.
- Numbers are decimal unless written with `0x`. Bytes on the wire are written in hexadecimal, two digits each, as `84 01`.
- Each example shows a message's bytes, coloured by field, then a table of its parts in the same colours. A field is its
  **key**, then for text, bytes, lists and maps a **length**, then its **value**; each has a column. The parts of a list or
  map are indented below it. Long values are cut, marked `…`.
- "Bytes" means octets. Multi-byte integers inside CBOR are big-endian, as CBOR defines.
- A section, table or figure marked *informative* explains or gives an example, and adds no requirement. Everything else
  is normative.
- Values a server or device chooses, such as timeouts, are given in §9.6 as Tracegale's own, for reference. They're
  informative unless a rule says otherwise.

### 1.3 Relation to other documents

The Tracegale protocol guide, at `docs/protocol/README.md` and on the docs site, explains the same protocol more
informally, with diagrams. Where it and this document disagree, this document is right, and the guide is a bug.

The test vectors in `docs/protocol/vectors.json` are part of this specification: §12 says what an implementation must do
with them. Every example in this document is generated from them.

## 2 Architecture

### 2.1 Roles

There are two roles:

- A **device** runs firmware, connects to the server on its own schedule, and always speaks first. A device is never
  reachable from the server: every exchange starts with a device's request.
- A **server** answers. It stores what devices report and decides which update, if any, each device should have.

An exchange is a request from one side and the other side's reply. Nearly every request is a device's; the server never
sends a request.

### 2.2 Layers

| Layer | Defines | In this document |
|---|---|---|
| Messages | What a device and the server say. The same on every binding | §3 to §9 |
| Binding | How messages travel over one kind of connection, including its security | §10 |
| Link | The device's network connection, which its application sets up | Not defined |

*Table 1: Layers*

A device's crash, update, metric and log code uses only the message layer, so it works unchanged on every binding.

### 2.3 Identity

A device is identified only by the credentials that secured its connection: its TLS client certificate. No message
carries a device identity that the server trusts, so a device can't claim to be another one.

- A device's identity is `dev-` followed by 32 lowercase hexadecimal digits. It's the subject common name of the device's
  certificate.
- An **enrollment key's** identity is `enroll-` followed by 32 lowercase hexadecimal digits. A device without
  credentials of its own connects with the enrollment key's **claim certificate**, and MAY send only `ENROLL` (§5.4).
- A server MUST take the identity from the authenticated certificate, and MUST NOT take it from anything the device
  sends: a message field, an MQTT client ID or a topic that the broker hasn't checked.

### 2.4 Exchanges and connections

A device opens a connection, makes one or more exchanges, and closes it. A check-in (§5.1) is one connection. A device
SHOULD NOT keep a connection open between check-ins, so that a server's resources go to devices that are talking.

Within a connection, a device sends a request and waits for its reply before it sends the next, except while downloading
an image, when it MAY have several `IMG_GET` requests outstanding (§5.3.4). A server MUST reply to every request it
receives, with the reply the request's section names or with `ERROR`, except that it MAY close a connection that breaks a
binding's rules.

## 3 Message format

### 3.1 The envelope

A message is one CBOR data item (RFC 8949): an array of exactly four items.

```text
[ version, type, id, body ]
```

*Figure 1: A message*

| Item | Type | Rule |
|---|---|---|
| `version` | uint | The protocol version. `1` for this document |
| `type` | uint | The message type, from Table 3 |
| `id` | uint | 0 to 4,294,967,295, chosen by the sender of a request. A reply carries the request's `id` |
| `body` | map | The message's fields. Keys are unsigned integers, defined for each message in §4 |

*Table 2: The envelope*

### 3.2 Encoding rules

There is exactly one valid encoding of each message, so that two decoders can't disagree about what one means. A
receiver MUST reject a message with error `malformed` if any of these is true:

1. It's longer than 65,535 bytes, or than a lower limit its binding or the receiver sets (§3.3).
2. An integer, length or count isn't in its shortest form: a value under 24 in the initial byte, under 256 in one more
   byte, under 65,536 in two, under 2^32 in four.
3. It uses an indefinite length, a tag, a floating-point number, or a simple value other than `false`, `true` and `null`.
4. A map's keys aren't unsigned integers in strictly ascending order. A repeated key breaks this rule.
5. A text string isn't valid UTF-8.
6. Items are nested more than 4 levels below the envelope, or an array or map has more than 256 items.
7. Any byte follows the end of the message.
8. The envelope isn't an array of four items, `version`, `type` or `id` isn't an unsigned integer, `id` is over
   4,294,967,295, or `body` isn't a map.

A sender MUST encode every message by these rules. Tracegale's encoders always do, and the invalid test vectors (§12)
cover each rule.

### 3.3 Limits

- **Message size:** 65,535 bytes at most. A device MAY set a lower limit for what it sends and receives, and states it in
  `HELLO`'s `max_chunk`. Tracegale's firmware defaults to 1,024 bytes when it downloads updates.
- **Text fields:** unless a field's definition says otherwise, a server MAY reject text longer than 64 bytes with
  `too_large`. A device MUST NOT send longer.
- **Build IDs:** at most 64 bytes.

### 3.4 Message IDs

The sender of a request chooses its `id`; the reply repeats it. A device SHOULD give each request in a connection a
different `id`, and MUST do so for requests outstanding at the same time, so that it can match replies to requests.
Tracegale's firmware starts from a random number at each boot and counts up.

The `id` of a device's `HELLO` names its check-in: the server records it, and it's shown in the device's status, the
server's log and its web view. It's for matching and debugging, and carries no security meaning.

### 3.5 Field notation

In each message's table of fields (§4):

- **Key** is the field's key in `body`. **Name** is how this document refers to it; names never travel.
- **Type** is one of `uint` (CBOR major type 0), `int` (0 or 1), `bytes` (2), `text` (3), `array` (4), `map` (5) or `bool`.
  A size such as "bytes, 32" means exactly that many.
- **Presence** is *Required* or *Optional*. A receiver MUST reject a message that lacks a required field with
  `missing_field`, and MUST treat a missing optional field as stated in its meaning.

### 3.6 Extensions and versions

The protocol grows without a new version wherever old implementations would still understand each other:

- **An unknown field:** a receiver MUST ignore it. New optional fields therefore need no new version.
- **An unknown message type:** a receiver MUST reply with `ERROR` `unsupported_type`, and the connection continues.
- **A different `version`:** a receiver MUST reply with `ERROR` `unsupported_version`. The version changes only for a
  change an existing receiver would misread.
- **A new message type sent by a server:** a server MAY use one only with a device that has said, in `HELLO`, that it
  supports it. Version 1 defines no such field yet.
- **New numbers** for message types, error codes, outcomes and other values are assigned only by a revision of this
  specification (§13).

## 4 Messages

### 4.1 Summary

<!-- registry: types -->

| Type | Name | Direction | Reply | Section |
|---|---|---|---|---|
| 1 | `HELLO` | D to S | `ACK` | §4.2 |
| 2 | `ACK` | S to D | None | §4.3 |
| 3 | `ERROR` | S to D | None | §4.4 |
| 4 | `METRICS` | D to S | `ACK` | §4.5 |
| 5 | `LOGS` | D to S | `ACK` | §4.6 |
| 10 | `XFER_START` | D to S | `XFER_STATUS` | §4.7 |
| 11 | `XFER_CHUNK` | D to S | `XFER_STATUS` | §4.8 |
| 12 | `XFER_STATUS` | S to D | None | §4.9 |
| 20 | `IMG_CHECK` | D to S | `IMG_OFFER` or `ACK` | §4.10 |
| 21 | `IMG_OFFER` | S to D | None | §4.11 |
| 22 | `IMG_GET` | D to S | `IMG_DATA` | §4.12 |
| 23 | `IMG_DATA` | S to D | None | §4.13 |
| 24 | `IMG_RESULT` | D to S | `ACK` | §4.14 |
| 30 | `ENROLL` | D to S | `ENROLLED` | §4.15 |
| 31 | `ENROLLED` | S to D | None | §4.16 |

*Table 3: Message types*

Any request MAY instead be answered with `ERROR` (§4.4). Types 6 to 9, 13 to 19, 25 to 29 and 32 and above are unassigned.

### 4.2 HELLO

D to S. Answered with `ACK`. The first message of every check-in (§5.1): it tells the server which firmware the device
runs, and is the server's record that the device was seen.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `fw_version` | text | Required | The running firmware's version, as its build states it, such as `1.4.2` |
| 1 | `build_id` | bytes | Optional | The running image's GNU build ID, up to 64 bytes. Empty or absent only if the image has none |
| 2 | `hardware` | text | Required | The board or product the firmware was built for, such as `nrf52840dk/nrf52840` |
| 3 | `reset_reason` | uint | Optional | Why the device last started, from Table 4. Absent means 0 |
| 4 | `max_chunk` | uint | Optional | The largest message, in bytes, the device can send or receive |

| Value | Reason |
|---|---|
| 0 | Unknown, or the board can't tell |
| 1 | Power on |
| 2 | Reset pin |
| 3 | Software |
| 4 | Watchdog |
| 5 | Brownout |
| 6 | Debugger |
| 7 | CPU lockup |
| 8 | Wake from low power |

*Table 4: Reset reasons*

- A device MUST send `HELLO` first on every connection it makes as itself, and MUST NOT send other messages until it has
  had the reply.
- A device SHOULD report the most specific reason when its hardware reports several. A server MUST treat a value it
  doesn't know as 0.
- A server SHOULD store the check-in before it replies, so that an `ACK` means the check-in was recorded.
- `build_id` is what a server matches crash dumps and symbol files with (§5.2).

<!-- example: hello -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">52 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#d9d9d9;color:#111">a5</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">65</span> <span style="background:#fce5cd;color:#111">31</span> <span style="background:#fce5cd;color:#111">2e</span> <span style="background:#fce5cd;color:#111">32</span> <span style="background:#fce5cd;color:#111">2e</span> <span style="background:#fce5cd;color:#111">30</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">54</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">01</span>
  16  <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">03</span> <span style="background:#d9ead3;color:#111">04</span> <span style="background:#d9ead3;color:#111">05</span> <span style="background:#d9ead3;color:#111">06</span> <span style="background:#d9ead3;color:#111">07</span> <span style="background:#d9ead3;color:#111">08</span> <span style="background:#d9ead3;color:#111">09</span> <span style="background:#d9ead3;color:#111">0a</span> <span style="background:#d9ead3;color:#111">0b</span> <span style="background:#d9ead3;color:#111">0c</span> <span style="background:#d9ead3;color:#111">0d</span> <span style="background:#d9ead3;color:#111">0e</span> <span style="background:#d9ead3;color:#111">0f</span> <span style="background:#d9ead3;color:#111">10</span> <span style="background:#d9ead3;color:#111">11</span>
  32  <span style="background:#d9ead3;color:#111">12</span> <span style="background:#d9ead3;color:#111">13</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">6a</span> <span style="background:#fff2cc;color:#111">6e</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">66</span> <span style="background:#fff2cc;color:#111">35</span> <span style="background:#fff2cc;color:#111">32</span> <span style="background:#fff2cc;color:#111">38</span> <span style="background:#fff2cc;color:#111">34</span> <span style="background:#fff2cc;color:#111">30</span> <span style="background:#fff2cc;color:#111">64</span> <span style="background:#fff2cc;color:#111">6b</span> <span style="background:#ead1dc;color:#111">03</span> <span style="background:#ead1dc;color:#111">01</span>
  48  <span style="background:#d0e0e3;color:#111">04</span> <span style="background:#d0e0e3;color:#111">19</span> <span style="background:#d0e0e3;color:#111">02</span> <span style="background:#d0e0e3;color:#111">00</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">1, HELLO</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a5</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 5 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">fw_version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">65</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">31 2e 32 2e 30</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 5 characters: &quot;1.2.0&quot;</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">build_id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">54</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00 01 02 03 … 13</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">20 bytes</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">hardware</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">6a</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">6e 72 66 35 … 6b</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 10 characters: &quot;nrf52840dk&quot;</td></tr>
<tr style="background:#ead1dc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">reset_reason</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">1, power on</td></tr>
<tr style="background:#d0e0e3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">max_chunk</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">04</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 02 00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 512</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 2: Example, HELLO (informative)*

### 4.3 ACK

S to D. The reply that a request was accepted.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `pending` | uint | Optional | Flags for the device. Absent means 0 |

`pending` bit 0 (value 1) means an update may be waiting for the device. A server SHOULD set it in its reply to `HELLO`
when a rollout includes the device and it hasn't finished. While it has more to do than it can, it MAY wait with that until
a later check-in. Other bits are reserved: a server MUST send them as 0, and a device MUST ignore them.

<!-- example: ack, an update is waiting -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">7 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">02</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#d9d9d9;color:#111">a1</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">01</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">2, ACK</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a1</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 1 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">pending</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 3: Example, ACK with an update waiting (informative)*

### 4.4 ERROR

S to D. The reply that a request failed. Any request MAY be answered with it.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `code` | uint | Required | What went wrong, from Table 10 |
| 1 | `retry_after_s` | uint | Optional | Seconds the device SHOULD wait before it tries again |
| 2 | `detail` | text | Optional | A short explanation for people, up to 64 bytes. A device MUST NOT act on it |

What a device does about each code is in §8.2.

<!-- example: error, rate limited -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">10 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">03</span> <span style="background:#c9daf8;color:#111">09</span> <span style="background:#d9d9d9;color:#111">a2</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">0a</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">18</span> <span style="background:#d9ead3;color:#111">3c</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">3, ERROR</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">09</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 9</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a2</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 2 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">code</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">0a</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">10, rate_limited</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">retry_after_s</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">18 3c</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 60</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 4: Example, ERROR rate_limited (informative)*

### 4.5 METRICS

D to S. Answered with `ACK`. One report of what the device measured over a period. Its content is specified in §6.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `period_s` | uint | Required | The seconds the report covers, ending when it's sent |
| 1 | `system` | map | Optional | What the firmware measures by itself, keyed by Table 7 |
| 2 | `gauges` | array | Optional | The application's gauges: name, value, name, value… |
| 3 | `counters` | array | Optional | The application's counters, as `gauges` |

<!-- example: metrics, the application's own, with a negative value -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">55 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">04</span> <span style="background:#c9daf8;color:#111">0a</span> <span style="background:#d9d9d9;color:#111">a3</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">19</span> <span style="background:#fce5cd;color:#111">0e</span> <span style="background:#fce5cd;color:#111">10</span> <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">84</span> <span style="background:#d9ead3;color:#111">6a</span> <span style="background:#d9ead3;color:#111">62</span> <span style="background:#d9ead3;color:#111">61</span> <span style="background:#d9ead3;color:#111">74</span> <span style="background:#d9ead3;color:#111">74</span>
  16  <span style="background:#d9ead3;color:#111">65</span> <span style="background:#d9ead3;color:#111">72</span> <span style="background:#d9ead3;color:#111">79</span> <span style="background:#d9ead3;color:#111">5f</span> <span style="background:#d9ead3;color:#111">6d</span> <span style="background:#d9ead3;color:#111">76</span> <span style="background:#d9ead3;color:#111">19</span> <span style="background:#d9ead3;color:#111">0e</span> <span style="background:#d9ead3;color:#111">80</span> <span style="background:#d9ead3;color:#111">6d</span> <span style="background:#d9ead3;color:#111">74</span> <span style="background:#d9ead3;color:#111">65</span> <span style="background:#d9ead3;color:#111">6d</span> <span style="background:#d9ead3;color:#111">70</span> <span style="background:#d9ead3;color:#111">65</span> <span style="background:#d9ead3;color:#111">72</span>
  32  <span style="background:#d9ead3;color:#111">61</span> <span style="background:#d9ead3;color:#111">74</span> <span style="background:#d9ead3;color:#111">75</span> <span style="background:#d9ead3;color:#111">72</span> <span style="background:#d9ead3;color:#111">65</span> <span style="background:#d9ead3;color:#111">5f</span> <span style="background:#d9ead3;color:#111">63</span> <span style="background:#d9ead3;color:#111">23</span> <span style="background:#fff2cc;color:#111">03</span> <span style="background:#fff2cc;color:#111">82</span> <span style="background:#fff2cc;color:#111">6b</span> <span style="background:#fff2cc;color:#111">64</span> <span style="background:#fff2cc;color:#111">6f</span> <span style="background:#fff2cc;color:#111">6f</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">5f</span>
  48  <span style="background:#fff2cc;color:#111">6f</span> <span style="background:#fff2cc;color:#111">70</span> <span style="background:#fff2cc;color:#111">65</span> <span style="background:#fff2cc;color:#111">6e</span> <span style="background:#fff2cc;color:#111">65</span> <span style="background:#fff2cc;color:#111">64</span> <span style="background:#fff2cc;color:#111">0c</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">04</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">4, METRICS</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">0a</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 10</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a3</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 3 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">period_s</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 0e 10</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3600</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">gauges</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 items, below</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">name</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">6a</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">62 61 74 74 … 76</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 10 characters: &quot;battery_mv&quot;</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">value</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 0e 80</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3712</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">name</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">6d</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">74 65 6d 70 … 63</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 13 characters: &quot;temperature_c&quot;</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">value</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">23</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number -4</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">counters</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">82</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 2 items, below</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">name</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">6b</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">64 6f 6f 72 … 64</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 11 characters: &quot;door_opened&quot;</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">value</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">0c</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 12</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 5: Example, METRICS with the application's own metrics (informative)*

### 4.6 LOGS

D to S. Answered with `ACK`. Log records, in the order the device logged them. Their content is specified in §7.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `boot` | uint | Required | A random number the device picks each time it starts. All records of one start share it |
| 1 | `uptime_ms` | uint | Optional | The device's uptime when it sends the message. Absent when the records are from an earlier start |
| 2 | `records` | array | Required | The records, each an array of five items (Table 8) |
| 3 | `dropped` | uint | Optional | Records lost since the device's last `LOGS`, because its buffer was full. Absent means 0 |

<!-- example: logs, two records and two dropped -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">98 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">05</span> <span style="background:#c9daf8;color:#111">0c</span> <span style="background:#d9d9d9;color:#111">a4</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">1a</span> <span style="background:#fce5cd;color:#111">5e</span> <span style="background:#fce5cd;color:#111">ed</span> <span style="background:#fce5cd;color:#111">12</span> <span style="background:#fce5cd;color:#111">34</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">1a</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">36</span> <span style="background:#d9ead3;color:#111">f0</span>
  16  <span style="background:#d9ead3;color:#111">74</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">82</span> <span style="background:#fff2cc;color:#111">85</span> <span style="background:#fff2cc;color:#111">00</span> <span style="background:#fff2cc;color:#111">19</span> <span style="background:#fff2cc;color:#111">04</span> <span style="background:#fff2cc;color:#111">b0</span> <span style="background:#fff2cc;color:#111">03</span> <span style="background:#fff2cc;color:#111">64</span> <span style="background:#fff2cc;color:#111">6d</span> <span style="background:#fff2cc;color:#111">61</span> <span style="background:#fff2cc;color:#111">69</span> <span style="background:#fff2cc;color:#111">6e</span> <span style="background:#fff2cc;color:#111">6c</span> <span style="background:#fff2cc;color:#111">50</span>
  32  <span style="background:#fff2cc;color:#111">75</span> <span style="background:#fff2cc;color:#111">6d</span> <span style="background:#fff2cc;color:#111">70</span> <span style="background:#fff2cc;color:#111">20</span> <span style="background:#fff2cc;color:#111">73</span> <span style="background:#fff2cc;color:#111">74</span> <span style="background:#fff2cc;color:#111">61</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">74</span> <span style="background:#fff2cc;color:#111">65</span> <span style="background:#fff2cc;color:#111">64</span> <span style="background:#fff2cc;color:#111">85</span> <span style="background:#fff2cc;color:#111">01</span> <span style="background:#fff2cc;color:#111">1a</span> <span style="background:#fff2cc;color:#111">00</span> <span style="background:#fff2cc;color:#111">36</span>
  48  <span style="background:#fff2cc;color:#111">ee</span> <span style="background:#fff2cc;color:#111">e4</span> <span style="background:#fff2cc;color:#111">01</span> <span style="background:#fff2cc;color:#111">66</span> <span style="background:#fff2cc;color:#111">73</span> <span style="background:#fff2cc;color:#111">65</span> <span style="background:#fff2cc;color:#111">6e</span> <span style="background:#fff2cc;color:#111">73</span> <span style="background:#fff2cc;color:#111">6f</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">78</span> <span style="background:#fff2cc;color:#111">24</span> <span style="background:#fff2cc;color:#111">4e</span> <span style="background:#fff2cc;color:#111">6f</span> <span style="background:#fff2cc;color:#111">20</span> <span style="background:#fff2cc;color:#111">72</span>
  64  <span style="background:#fff2cc;color:#111">65</span> <span style="background:#fff2cc;color:#111">70</span> <span style="background:#fff2cc;color:#111">6c</span> <span style="background:#fff2cc;color:#111">79</span> <span style="background:#fff2cc;color:#111">20</span> <span style="background:#fff2cc;color:#111">66</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">6f</span> <span style="background:#fff2cc;color:#111">6d</span> <span style="background:#fff2cc;color:#111">20</span> <span style="background:#fff2cc;color:#111">74</span> <span style="background:#fff2cc;color:#111">68</span> <span style="background:#fff2cc;color:#111">65</span> <span style="background:#fff2cc;color:#111">20</span> <span style="background:#fff2cc;color:#111">73</span> <span style="background:#fff2cc;color:#111">65</span>
  80  <span style="background:#fff2cc;color:#111">6e</span> <span style="background:#fff2cc;color:#111">73</span> <span style="background:#fff2cc;color:#111">6f</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">2c</span> <span style="background:#fff2cc;color:#111">20</span> <span style="background:#fff2cc;color:#111">65</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">6f</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">20</span> <span style="background:#fff2cc;color:#111">2d</span> <span style="background:#fff2cc;color:#111">31</span> <span style="background:#fff2cc;color:#111">31</span> <span style="background:#fff2cc;color:#111">36</span>
  96  <span style="background:#ead1dc;color:#111">03</span> <span style="background:#ead1dc;color:#111">02</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">05</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">5, LOGS</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">0c</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 12</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a4</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 4 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">boot</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">1a 5e ed 12 34</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1592594996</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">uptime_ms</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">1a 00 36 f0 74</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3600500</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">records</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">82</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 2 items, below</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">record 0</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">85</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 5 items, below</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">seq</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 0</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">uptime_ms</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 04 b0</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1200</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">level</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">3, info</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">module</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">64</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">6d 61 69 6e</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 4 characters: &quot;main&quot;</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">text</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">6c</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">50 75 6d 70 … 64</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 12 characters: &quot;Pump started&quot;</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">record 1</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">85</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 5 items, below</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">seq</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">uptime_ms</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">1a 00 36 ee e4</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3600100</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">level</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">1, error</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">module</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">66</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">73 65 6e 73 6f 72</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 6 characters: &quot;sensor&quot;</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:71px;font-family:monospace;white-space:nowrap">text</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">78 24</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">4e 6f 20 72 … 36</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 36 characters: &quot;No reply from the sensor, e…&quot;</td></tr>
<tr style="background:#ead1dc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">dropped</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 2</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 6: Example, LOGS (informative)*

### 4.7 XFER_START

D to S. Answered with `XFER_STATUS`. Starts an upload, or finds one already started (§5.2).

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `kind` | uint | Required | What's uploaded: 1, a coredump. 2 is reserved. Other values are unassigned |
| 1 | `total_len` | uint | Required | The upload's size in bytes |
| 2 | `sha256` | bytes, 32 | Required | The SHA-256 of the whole upload |
| 3 | `build_id` | bytes | Optional | For a coredump, the GNU build ID of the image that crashed, up to 64 bytes |
| 4 | `flags` | uint | Optional | For a coredump, bit 0: the dump didn't fit the device's store, so some memory is missing. Other bits MUST be 0. Absent means 0 |

- A coredump (`kind` 1) is in Zephyr's coredump format, as Zephyr writes it to a coredump backend
  (`include/zephyr/debug/coredump.h`).
- A device MUST send `build_id` for a coredump when the crashed image has one. The image that crashed may no longer be the
  one running, after an update, and only its build ID finds the right symbols.
- A server MUST reject a `kind` it doesn't support with `unsupported_kind`, and a `total_len` over its limit with `too_large`.

<!-- example: xfer_start, a coredump with the build ID it crashed in, cut to fit -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">70 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">0a</span> <span style="background:#c9daf8;color:#111">03</span> <span style="background:#d9d9d9;color:#111">a5</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">01</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">19</span> <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">73</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">58</span> <span style="background:#fff2cc;color:#111">20</span> <span style="background:#fff2cc;color:#111">da</span> <span style="background:#fff2cc;color:#111">29</span>
  16  <span style="background:#fff2cc;color:#111">69</span> <span style="background:#fff2cc;color:#111">b0</span> <span style="background:#fff2cc;color:#111">98</span> <span style="background:#fff2cc;color:#111">a8</span> <span style="background:#fff2cc;color:#111">b8</span> <span style="background:#fff2cc;color:#111">9b</span> <span style="background:#fff2cc;color:#111">82</span> <span style="background:#fff2cc;color:#111">e4</span> <span style="background:#fff2cc;color:#111">b1</span> <span style="background:#fff2cc;color:#111">59</span> <span style="background:#fff2cc;color:#111">44</span> <span style="background:#fff2cc;color:#111">9f</span> <span style="background:#fff2cc;color:#111">9d</span> <span style="background:#fff2cc;color:#111">c5</span> <span style="background:#fff2cc;color:#111">97</span> <span style="background:#fff2cc;color:#111">d3</span>
  32  <span style="background:#fff2cc;color:#111">8f</span> <span style="background:#fff2cc;color:#111">78</span> <span style="background:#fff2cc;color:#111">cf</span> <span style="background:#fff2cc;color:#111">e8</span> <span style="background:#fff2cc;color:#111">cb</span> <span style="background:#fff2cc;color:#111">ad</span> <span style="background:#fff2cc;color:#111">13</span> <span style="background:#fff2cc;color:#111">94</span> <span style="background:#fff2cc;color:#111">4c</span> <span style="background:#fff2cc;color:#111">4a</span> <span style="background:#fff2cc;color:#111">0e</span> <span style="background:#fff2cc;color:#111">49</span> <span style="background:#fff2cc;color:#111">f7</span> <span style="background:#fff2cc;color:#111">95</span> <span style="background:#ead1dc;color:#111">03</span> <span style="background:#ead1dc;color:#111">54</span>
  48  <span style="background:#ead1dc;color:#111">00</span> <span style="background:#ead1dc;color:#111">01</span> <span style="background:#ead1dc;color:#111">02</span> <span style="background:#ead1dc;color:#111">03</span> <span style="background:#ead1dc;color:#111">04</span> <span style="background:#ead1dc;color:#111">05</span> <span style="background:#ead1dc;color:#111">06</span> <span style="background:#ead1dc;color:#111">07</span> <span style="background:#ead1dc;color:#111">08</span> <span style="background:#ead1dc;color:#111">09</span> <span style="background:#ead1dc;color:#111">0a</span> <span style="background:#ead1dc;color:#111">0b</span> <span style="background:#ead1dc;color:#111">0c</span> <span style="background:#ead1dc;color:#111">0d</span> <span style="background:#ead1dc;color:#111">0e</span> <span style="background:#ead1dc;color:#111">0f</span>
  64  <span style="background:#ead1dc;color:#111">10</span> <span style="background:#ead1dc;color:#111">11</span> <span style="background:#ead1dc;color:#111">12</span> <span style="background:#ead1dc;color:#111">13</span> <span style="background:#d0e0e3;color:#111">04</span> <span style="background:#d0e0e3;color:#111">01</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">0a</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">10, XFER_START</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a5</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 5 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">kind</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">total_len</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 02 73</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 627</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">sha256</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">58 20</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">da 29 69 b0 … 95</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">32 bytes</td></tr>
<tr style="background:#ead1dc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">build_id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">54</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00 01 02 03 … 13</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">20 bytes</td></tr>
<tr style="background:#d0e0e3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">flags</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">04</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 7: Example, XFER_START for a coredump (informative)*

### 4.8 XFER_CHUNK

D to S. Answered with `XFER_STATUS`. One piece of an upload.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `xfer_id` | uint | Required | The upload, as `XFER_STATUS` named it |
| 1 | `offset` | uint | Required | Where in the upload `data` starts |
| 2 | `data` | bytes | Required | The piece, at most the `chunk_max` the server gave |

<!-- example: first chunk -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">15 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">0b</span> <span style="background:#c9daf8;color:#111">03</span> <span style="background:#d9d9d9;color:#111">a3</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">07</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">44</span> <span style="background:#fff2cc;color:#111">01</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">03</span> <span style="background:#fff2cc;color:#111">04</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">0b</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">11, XFER_CHUNK</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a3</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 3 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">xfer_id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">07</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 7</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">offset</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 0</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">data</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">44</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01 02 03 04</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">4 bytes</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 8: Example, XFER_CHUNK (informative)*

### 4.9 XFER_STATUS

S to D. The reply to `XFER_START` and `XFER_CHUNK`: where an upload stands.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `xfer_id` | uint | Required | The upload's number, for this device |
| 1 | `next_offset` | uint | Required | The first byte the server doesn't have yet |
| 2 | `chunk_max` | uint | Required | The largest `data` the server accepts in one `XFER_CHUNK` |
| 3 | `complete` | bool | Required | True once the whole upload is there and its SHA-256 matched |

<!-- example: status, resume from 512 -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">17 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">0c</span> <span style="background:#c9daf8;color:#111">03</span> <span style="background:#d9d9d9;color:#111">a4</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">07</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">19</span> <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">19</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">00</span> <span style="background:#ead1dc;color:#111">03</span>
  16  <span style="background:#ead1dc;color:#111">f4</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">0c</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">12, XFER_STATUS</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a4</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 4 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">xfer_id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">07</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 7</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">next_offset</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 02 00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 512</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">chunk_max</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 02 00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 512</td></tr>
<tr style="background:#ead1dc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">complete</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">f4</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">false</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 9: Example, XFER_STATUS resuming at byte 512 (informative)*

### 4.10 IMG_CHECK

D to S. Answered with `IMG_OFFER`, or with `ACK` when no update is for the device. Asks whether there's an update (§5.3).

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `fw_version` | text | Required | As in `HELLO` |
| 1 | `build_id` | bytes | Optional | As in `HELLO` |
| 2 | `hardware` | text | Required | As in `HELLO` |

A device SHOULD send `IMG_CHECK` only after a reply in the same connection had `pending` bit 0 set, so that a fleet with
no update waiting costs the server nothing.

<!-- example: ask whether there's an update -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">55 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">14</span> <span style="background:#c9daf8;color:#111">03</span> <span style="background:#d9d9d9;color:#111">a3</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">65</span> <span style="background:#fce5cd;color:#111">31</span> <span style="background:#fce5cd;color:#111">2e</span> <span style="background:#fce5cd;color:#111">32</span> <span style="background:#fce5cd;color:#111">2e</span> <span style="background:#fce5cd;color:#111">30</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">54</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">01</span>
  16  <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">03</span> <span style="background:#d9ead3;color:#111">04</span> <span style="background:#d9ead3;color:#111">05</span> <span style="background:#d9ead3;color:#111">06</span> <span style="background:#d9ead3;color:#111">07</span> <span style="background:#d9ead3;color:#111">08</span> <span style="background:#d9ead3;color:#111">09</span> <span style="background:#d9ead3;color:#111">0a</span> <span style="background:#d9ead3;color:#111">0b</span> <span style="background:#d9ead3;color:#111">0c</span> <span style="background:#d9ead3;color:#111">0d</span> <span style="background:#d9ead3;color:#111">0e</span> <span style="background:#d9ead3;color:#111">0f</span> <span style="background:#d9ead3;color:#111">10</span> <span style="background:#d9ead3;color:#111">11</span>
  32  <span style="background:#d9ead3;color:#111">12</span> <span style="background:#d9ead3;color:#111">13</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">73</span> <span style="background:#fff2cc;color:#111">6e</span> <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">66</span> <span style="background:#fff2cc;color:#111">35</span> <span style="background:#fff2cc;color:#111">32</span> <span style="background:#fff2cc;color:#111">38</span> <span style="background:#fff2cc;color:#111">34</span> <span style="background:#fff2cc;color:#111">30</span> <span style="background:#fff2cc;color:#111">64</span> <span style="background:#fff2cc;color:#111">6b</span> <span style="background:#fff2cc;color:#111">2f</span> <span style="background:#fff2cc;color:#111">6e</span>
  48  <span style="background:#fff2cc;color:#111">72</span> <span style="background:#fff2cc;color:#111">66</span> <span style="background:#fff2cc;color:#111">35</span> <span style="background:#fff2cc;color:#111">32</span> <span style="background:#fff2cc;color:#111">38</span> <span style="background:#fff2cc;color:#111">34</span> <span style="background:#fff2cc;color:#111">30</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">14</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">20, IMG_CHECK</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a3</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 3 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">fw_version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">65</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">31 2e 32 2e 30</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 5 characters: &quot;1.2.0&quot;</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">build_id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">54</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00 01 02 03 … 13</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">20 bytes</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">hardware</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">73</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">6e 72 66 35 … 30</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 19 characters: &quot;nrf52840dk/nrf52840&quot;</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 10: Example, IMG_CHECK (informative)*

### 4.11 IMG_OFFER

S to D. The reply to `IMG_CHECK` when an update is for the device.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `image_ref` | uint | Required | The image, as `IMG_GET` and `IMG_RESULT` name it |
| 1 | `total_len` | uint | Required | The image's size in bytes |
| 2 | `kind` | uint | Required | 0, a full image. 1 is reserved for a delta. Other values are unassigned |
| 3 | `base_sha256` | bytes, 32 | Optional | For a delta only: the SHA-256 of the image it applies to |
| 4 | `fw_version` | text | Required | The image's firmware version |
| 5 | `sha256` | bytes, 32 | Required | The SHA-256 of the whole image, as it's downloaded |

- A full image (`kind` 0) is one signed MCUboot image, exactly the bytes a device writes to its second slot. `sha256` and
  `total_len` describe those bytes.
- A version 1 server MUST offer only `kind` 0. A device that gets a `kind` it can't use MUST decline it with `IMG_RESULT`
  `unsupported_kind` (§5.3.6).
- `sha256` detects a damaged or wrong download, and nothing more. A device MUST NOT run an image because its hash matched:
  only its bootloader's signature check decides that (§11).

<!-- example: offer a full image -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">57 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">15</span> <span style="background:#c9daf8;color:#111">04</span> <span style="background:#d9d9d9;color:#111">a5</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">03</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">1a</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">00</span> <span style="background:#ead1dc;color:#111">04</span>
  16  <span style="background:#ead1dc;color:#111">65</span> <span style="background:#ead1dc;color:#111">31</span> <span style="background:#ead1dc;color:#111">2e</span> <span style="background:#ead1dc;color:#111">33</span> <span style="background:#ead1dc;color:#111">2e</span> <span style="background:#ead1dc;color:#111">30</span> <span style="background:#d0e0e3;color:#111">05</span> <span style="background:#d0e0e3;color:#111">58</span> <span style="background:#d0e0e3;color:#111">20</span> <span style="background:#d0e0e3;color:#111">00</span> <span style="background:#d0e0e3;color:#111">01</span> <span style="background:#d0e0e3;color:#111">02</span> <span style="background:#d0e0e3;color:#111">03</span> <span style="background:#d0e0e3;color:#111">04</span> <span style="background:#d0e0e3;color:#111">05</span> <span style="background:#d0e0e3;color:#111">06</span>
  32  <span style="background:#d0e0e3;color:#111">07</span> <span style="background:#d0e0e3;color:#111">08</span> <span style="background:#d0e0e3;color:#111">09</span> <span style="background:#d0e0e3;color:#111">0a</span> <span style="background:#d0e0e3;color:#111">0b</span> <span style="background:#d0e0e3;color:#111">0c</span> <span style="background:#d0e0e3;color:#111">0d</span> <span style="background:#d0e0e3;color:#111">0e</span> <span style="background:#d0e0e3;color:#111">0f</span> <span style="background:#d0e0e3;color:#111">10</span> <span style="background:#d0e0e3;color:#111">11</span> <span style="background:#d0e0e3;color:#111">12</span> <span style="background:#d0e0e3;color:#111">13</span> <span style="background:#d0e0e3;color:#111">14</span> <span style="background:#d0e0e3;color:#111">15</span> <span style="background:#d0e0e3;color:#111">16</span>
  48  <span style="background:#d0e0e3;color:#111">17</span> <span style="background:#d0e0e3;color:#111">18</span> <span style="background:#d0e0e3;color:#111">19</span> <span style="background:#d0e0e3;color:#111">1a</span> <span style="background:#d0e0e3;color:#111">1b</span> <span style="background:#d0e0e3;color:#111">1c</span> <span style="background:#d0e0e3;color:#111">1d</span> <span style="background:#d0e0e3;color:#111">1e</span> <span style="background:#d0e0e3;color:#111">1f</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">15</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">21, IMG_OFFER</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">04</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 4</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a5</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 5 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">image_ref</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">total_len</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">1a 00 01 00 00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 65536</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">kind</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 0</td></tr>
<tr style="background:#ead1dc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">fw_version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">04</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">65</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">31 2e 33 2e 30</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 5 characters: &quot;1.3.0&quot;</td></tr>
<tr style="background:#d0e0e3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">sha256</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">05</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">58 20</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00 01 02 03 … 1f</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">32 bytes</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 11: Example, IMG_OFFER for a full image (informative)*

### 4.12 IMG_GET

D to S. Answered with `IMG_DATA`. Asks for part of an offered image.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `image_ref` | uint | Required | From `IMG_OFFER` |
| 1 | `offset` | uint | Required | The first byte wanted |
| 2 | `len` | uint | Required | The most bytes wanted |

- A device MUST ask for at least 1 byte. A server MUST answer a `len` of 0, or an `offset` at or beyond `total_len`, with
  `bad_offset`, and an `image_ref` it doesn't know, or no longer offers this device, with `unknown_image`.
- A server MAY send fewer bytes than `len`. A device MUST go by the bytes that arrived.

<!-- example: get image bytes -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">15 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">16</span> <span style="background:#c9daf8;color:#111">06</span> <span style="background:#d9d9d9;color:#111">a3</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">03</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">19</span> <span style="background:#d9ead3;color:#111">80</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">19</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">00</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">16</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">22, IMG_GET</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">06</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 6</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a3</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 3 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">image_ref</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">offset</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 80 00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 32768</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">len</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 02 00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 512</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 12: Example, IMG_GET (informative)*

### 4.13 IMG_DATA

S to D. The reply to `IMG_GET`.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `image_ref` | uint | Required | As asked |
| 1 | `offset` | uint | Required | As asked |
| 2 | `data` | bytes | Required | From `offset`: at least 1 byte, and at most `len` |

<!-- example: image data -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">15 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">17</span> <span style="background:#c9daf8;color:#111">06</span> <span style="background:#d9d9d9;color:#111">a3</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">03</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">19</span> <span style="background:#d9ead3;color:#111">80</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">42</span> <span style="background:#fff2cc;color:#111">aa</span> <span style="background:#fff2cc;color:#111">bb</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">17</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">23, IMG_DATA</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">06</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 6</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a3</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 3 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">image_ref</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">offset</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 80 00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 32768</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">data</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">42</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">aa bb</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">2 bytes</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 13: Example, IMG_DATA (informative)*

### 4.14 IMG_RESULT

D to S. Answered with `ACK`. Says how an update ended on the device, or declines an offer.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `image_ref` | uint | Required | From `IMG_OFFER` |
| 1 | `outcome` | uint | Required | From Table 5 |

<!-- registry: outcomes -->

| Value | Name | Meaning | Can another try end differently? |
|---|---|---|---|
| 1 | `installed` | The image runs and is confirmed. Also sent, without a download, by a device that already runs it | Not needed |
| 2 | `not_started` | The bootloader didn't start it, for example because its signature is wrong | Rarely |
| 3 | `reverted` | It started and wasn't confirmed, so the bootloader brought the previous image back | Yes |
| 4 | `damaged` | What was downloaded doesn't have the offered `sha256` | Yes |
| 5 | `too_large` | It doesn't fit the device's second slot | No |
| 6 | `not_an_image` | It doesn't start with an MCUboot image header | No |
| 7 | `downgrade` | It's older than the running image, and the device refuses older images | No |
| 8 | `storage` | The device's flash or settings storage failed | Yes |
| 9 | `unsupported_kind` | The device can't use this `kind` | No |
| 10 | `wrong_signing_key` | It's signed with a key that the device's bootloader doesn't have | No |
| 11 | `cannot_decrypt` | It's encrypted, and the device's bootloader can't decrypt it | No |

*Table 5: Update outcomes*

A server MUST treat an outcome it doesn't know as a failure that another try won't change.

<!-- example: result, the new image was reverted -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">10 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">18</span> <span style="background:#c9daf8;color:#111">18</span> <span style="background:#c9daf8;color:#111">07</span> <span style="background:#d9d9d9;color:#111">a2</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">03</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">03</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">18 18</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">24, IMG_RESULT</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">07</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 7</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a2</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 2 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">image_ref</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">outcome</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">3, reverted</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 14: Example, IMG_RESULT reverted (informative)*

### 4.15 ENROLL

D to S, on a connection made with an enrollment key's claim certificate. Answered with `ENROLLED`, or with `ERROR`
`pending_approval`. Asks for the device's own certificate (§5.4).

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `serial` | text | Required | The device's serial number: 1 to 64 printable ASCII characters, without spaces |
| 1 | `hardware` | text | Required | As in `HELLO` |
| 2 | `public_key` | bytes, 65 | Required | The device's P-256 public key, uncompressed: `04`, then X and Y |

<!-- example: enroll, with the public key that the certificate below is for -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">113 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">18</span> <span style="background:#c9daf8;color:#111">1e</span> <span style="background:#c9daf8;color:#111">0a</span> <span style="background:#d9d9d9;color:#111">a3</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">70</span> <span style="background:#fce5cd;color:#111">30</span> <span style="background:#fce5cd;color:#111">30</span> <span style="background:#fce5cd;color:#111">31</span> <span style="background:#fce5cd;color:#111">31</span> <span style="background:#fce5cd;color:#111">32</span> <span style="background:#fce5cd;color:#111">32</span> <span style="background:#fce5cd;color:#111">33</span> <span style="background:#fce5cd;color:#111">33</span>
  16  <span style="background:#fce5cd;color:#111">34</span> <span style="background:#fce5cd;color:#111">34</span> <span style="background:#fce5cd;color:#111">35</span> <span style="background:#fce5cd;color:#111">35</span> <span style="background:#fce5cd;color:#111">36</span> <span style="background:#fce5cd;color:#111">36</span> <span style="background:#fce5cd;color:#111">37</span> <span style="background:#fce5cd;color:#111">37</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">73</span> <span style="background:#d9ead3;color:#111">6e</span> <span style="background:#d9ead3;color:#111">72</span> <span style="background:#d9ead3;color:#111">66</span> <span style="background:#d9ead3;color:#111">35</span> <span style="background:#d9ead3;color:#111">32</span> <span style="background:#d9ead3;color:#111">38</span>
  32  <span style="background:#d9ead3;color:#111">34</span> <span style="background:#d9ead3;color:#111">30</span> <span style="background:#d9ead3;color:#111">64</span> <span style="background:#d9ead3;color:#111">6b</span> <span style="background:#d9ead3;color:#111">2f</span> <span style="background:#d9ead3;color:#111">6e</span> <span style="background:#d9ead3;color:#111">72</span> <span style="background:#d9ead3;color:#111">66</span> <span style="background:#d9ead3;color:#111">35</span> <span style="background:#d9ead3;color:#111">32</span> <span style="background:#d9ead3;color:#111">38</span> <span style="background:#d9ead3;color:#111">34</span> <span style="background:#d9ead3;color:#111">30</span> <span style="background:#fff2cc;color:#111">02</span> <span style="background:#fff2cc;color:#111">58</span> <span style="background:#fff2cc;color:#111">41</span>
  48  <span style="background:#fff2cc;color:#111">04</span> <span style="background:#fff2cc;color:#111">dd</span> <span style="background:#fff2cc;color:#111">00</span> <span style="background:#fff2cc;color:#111">0f</span> <span style="background:#fff2cc;color:#111">1a</span> <span style="background:#fff2cc;color:#111">36</span> <span style="background:#fff2cc;color:#111">b1</span> <span style="background:#fff2cc;color:#111">ca</span> <span style="background:#fff2cc;color:#111">d7</span> <span style="background:#fff2cc;color:#111">03</span> <span style="background:#fff2cc;color:#111">03</span> <span style="background:#fff2cc;color:#111">f6</span> <span style="background:#fff2cc;color:#111">95</span> <span style="background:#fff2cc;color:#111">75</span> <span style="background:#fff2cc;color:#111">38</span> <span style="background:#fff2cc;color:#111">83</span>
  64  <span style="background:#fff2cc;color:#111">7c</span> <span style="background:#fff2cc;color:#111">ad</span> <span style="background:#fff2cc;color:#111">c0</span> <span style="background:#fff2cc;color:#111">ae</span> <span style="background:#fff2cc;color:#111">61</span> <span style="background:#fff2cc;color:#111">69</span> <span style="background:#fff2cc;color:#111">64</span> <span style="background:#fff2cc;color:#111">cc</span> <span style="background:#fff2cc;color:#111">0b</span> <span style="background:#fff2cc;color:#111">31</span> <span style="background:#fff2cc;color:#111">22</span> <span style="background:#fff2cc;color:#111">c1</span> <span style="background:#fff2cc;color:#111">1f</span> <span style="background:#fff2cc;color:#111">ef</span> <span style="background:#fff2cc;color:#111">3c</span> <span style="background:#fff2cc;color:#111">95</span>
  80  <span style="background:#fff2cc;color:#111">b9</span> <span style="background:#fff2cc;color:#111">81</span> <span style="background:#fff2cc;color:#111">9f</span> <span style="background:#fff2cc;color:#111">56</span> <span style="background:#fff2cc;color:#111">7f</span> <span style="background:#fff2cc;color:#111">ca</span> <span style="background:#fff2cc;color:#111">05</span> <span style="background:#fff2cc;color:#111">34</span> <span style="background:#fff2cc;color:#111">33</span> <span style="background:#fff2cc;color:#111">75</span> <span style="background:#fff2cc;color:#111">23</span> <span style="background:#fff2cc;color:#111">b9</span> <span style="background:#fff2cc;color:#111">30</span> <span style="background:#fff2cc;color:#111">f5</span> <span style="background:#fff2cc;color:#111">d4</span> <span style="background:#fff2cc;color:#111">9d</span>
  96  <span style="background:#fff2cc;color:#111">2d</span> <span style="background:#fff2cc;color:#111">52</span> <span style="background:#fff2cc;color:#111">d8</span> <span style="background:#fff2cc;color:#111">c4</span> <span style="background:#fff2cc;color:#111">b3</span> <span style="background:#fff2cc;color:#111">44</span> <span style="background:#fff2cc;color:#111">ca</span> <span style="background:#fff2cc;color:#111">1f</span> <span style="background:#fff2cc;color:#111">8f</span> <span style="background:#fff2cc;color:#111">6d</span> <span style="background:#fff2cc;color:#111">8b</span> <span style="background:#fff2cc;color:#111">dc</span> <span style="background:#fff2cc;color:#111">29</span> <span style="background:#fff2cc;color:#111">39</span> <span style="background:#fff2cc;color:#111">40</span> <span style="background:#fff2cc;color:#111">a3</span>
 112  <span style="background:#fff2cc;color:#111">9d</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">18 1e</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">30, ENROLL</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">0a</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 10</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a3</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 3 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">serial</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">70</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">30 30 31 31 … 37</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 16 characters: &quot;0011223344556677&quot;</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">hardware</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">73</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">6e 72 66 35 … 30</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 19 characters: &quot;nrf52840dk/nrf52840&quot;</td></tr>
<tr style="background:#fff2cc;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">public_key</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">58 41</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">04 dd 00 0f … 9d</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">65 bytes</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 15: Example, ENROLL (informative)*

### 4.16 ENROLLED

S to D. The reply to `ENROLL` when the device is enrolled.

| Key | Name | Type | Presence | Meaning |
|---|---|---|---|---|
| 0 | `device_id` | text | Required | The device's identity, `dev-` and 32 hexadecimal digits |
| 1 | `cert` | bytes | Required | The device's certificate, DER-encoded, for `public_key`, with `device_id` as its subject common name |

<!-- example: enrolled, with the device's ID and certificate -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">460 bytes, coloured by field, offsets in decimal. The first 128 are shown; the rest are in vectors.json.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">18</span> <span style="background:#c9daf8;color:#111">1f</span> <span style="background:#c9daf8;color:#111">0a</span> <span style="background:#d9d9d9;color:#111">a2</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">78</span> <span style="background:#fce5cd;color:#111">24</span> <span style="background:#fce5cd;color:#111">64</span> <span style="background:#fce5cd;color:#111">65</span> <span style="background:#fce5cd;color:#111">76</span> <span style="background:#fce5cd;color:#111">2d</span> <span style="background:#fce5cd;color:#111">30</span> <span style="background:#fce5cd;color:#111">31</span> <span style="background:#fce5cd;color:#111">32</span>
  16  <span style="background:#fce5cd;color:#111">33</span> <span style="background:#fce5cd;color:#111">34</span> <span style="background:#fce5cd;color:#111">35</span> <span style="background:#fce5cd;color:#111">36</span> <span style="background:#fce5cd;color:#111">37</span> <span style="background:#fce5cd;color:#111">38</span> <span style="background:#fce5cd;color:#111">39</span> <span style="background:#fce5cd;color:#111">61</span> <span style="background:#fce5cd;color:#111">62</span> <span style="background:#fce5cd;color:#111">63</span> <span style="background:#fce5cd;color:#111">64</span> <span style="background:#fce5cd;color:#111">65</span> <span style="background:#fce5cd;color:#111">66</span> <span style="background:#fce5cd;color:#111">30</span> <span style="background:#fce5cd;color:#111">31</span> <span style="background:#fce5cd;color:#111">32</span>
  32  <span style="background:#fce5cd;color:#111">33</span> <span style="background:#fce5cd;color:#111">34</span> <span style="background:#fce5cd;color:#111">35</span> <span style="background:#fce5cd;color:#111">36</span> <span style="background:#fce5cd;color:#111">37</span> <span style="background:#fce5cd;color:#111">38</span> <span style="background:#fce5cd;color:#111">39</span> <span style="background:#fce5cd;color:#111">61</span> <span style="background:#fce5cd;color:#111">62</span> <span style="background:#fce5cd;color:#111">63</span> <span style="background:#fce5cd;color:#111">64</span> <span style="background:#fce5cd;color:#111">65</span> <span style="background:#fce5cd;color:#111">66</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">59</span> <span style="background:#d9ead3;color:#111">01</span>
  48  <span style="background:#d9ead3;color:#111">9b</span> <span style="background:#d9ead3;color:#111">30</span> <span style="background:#d9ead3;color:#111">82</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">97</span> <span style="background:#d9ead3;color:#111">30</span> <span style="background:#d9ead3;color:#111">82</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">3c</span> <span style="background:#d9ead3;color:#111">a0</span> <span style="background:#d9ead3;color:#111">03</span> <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">10</span>
  64  <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">a1</span> <span style="background:#d9ead3;color:#111">65</span> <span style="background:#d9ead3;color:#111">8b</span> <span style="background:#d9ead3;color:#111">d9</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">b9</span> <span style="background:#d9ead3;color:#111">cc</span> <span style="background:#d9ead3;color:#111">8b</span> <span style="background:#d9ead3;color:#111">30</span> <span style="background:#d9ead3;color:#111">af</span> <span style="background:#d9ead3;color:#111">80</span> <span style="background:#d9ead3;color:#111">b4</span> <span style="background:#d9ead3;color:#111">50</span> <span style="background:#d9ead3;color:#111">b1</span> <span style="background:#d9ead3;color:#111">b2</span>
  80  <span style="background:#d9ead3;color:#111">30</span> <span style="background:#d9ead3;color:#111">0a</span> <span style="background:#d9ead3;color:#111">06</span> <span style="background:#d9ead3;color:#111">08</span> <span style="background:#d9ead3;color:#111">2a</span> <span style="background:#d9ead3;color:#111">86</span> <span style="background:#d9ead3;color:#111">48</span> <span style="background:#d9ead3;color:#111">ce</span> <span style="background:#d9ead3;color:#111">3d</span> <span style="background:#d9ead3;color:#111">04</span> <span style="background:#d9ead3;color:#111">03</span> <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">30</span> <span style="background:#d9ead3;color:#111">1c</span> <span style="background:#d9ead3;color:#111">31</span> <span style="background:#d9ead3;color:#111">1a</span>
  96  <span style="background:#d9ead3;color:#111">30</span> <span style="background:#d9ead3;color:#111">18</span> <span style="background:#d9ead3;color:#111">06</span> <span style="background:#d9ead3;color:#111">03</span> <span style="background:#d9ead3;color:#111">55</span> <span style="background:#d9ead3;color:#111">04</span> <span style="background:#d9ead3;color:#111">03</span> <span style="background:#d9ead3;color:#111">0c</span> <span style="background:#d9ead3;color:#111">11</span> <span style="background:#d9ead3;color:#111">54</span> <span style="background:#d9ead3;color:#111">72</span> <span style="background:#d9ead3;color:#111">61</span> <span style="background:#d9ead3;color:#111">63</span> <span style="background:#d9ead3;color:#111">65</span> <span style="background:#d9ead3;color:#111">67</span> <span style="background:#d9ead3;color:#111">61</span>
 112  <span style="background:#d9ead3;color:#111">6c</span> <span style="background:#d9ead3;color:#111">65</span> <span style="background:#d9ead3;color:#111">20</span> <span style="background:#d9ead3;color:#111">74</span> <span style="background:#d9ead3;color:#111">65</span> <span style="background:#d9ead3;color:#111">73</span> <span style="background:#d9ead3;color:#111">74</span> <span style="background:#d9ead3;color:#111">20</span> <span style="background:#d9ead3;color:#111">43</span> <span style="background:#d9ead3;color:#111">41</span> <span style="background:#d9ead3;color:#111">30</span> <span style="background:#d9ead3;color:#111">1e</span> <span style="background:#d9ead3;color:#111">17</span> <span style="background:#d9ead3;color:#111">0d</span> <span style="background:#d9ead3;color:#111">32</span> <span style="background:#d9ead3;color:#111">36</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">18 1f</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">31, ENROLLED</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">0a</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 10</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a2</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 2 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">device_id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">78 24</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">64 65 76 2d … 66</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">text, 36 characters: &quot;dev-0123456789abcdef0123456…&quot;</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">cert</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">59 01 9b</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">30 82 01 97 … 88</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">411 bytes</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 16: Example, ENROLLED (informative)*

## 5 Procedures

### 5.1 Check-in

A check-in is one connection on which the device reports in and, when told to, looks for an update.

```mermaid
sequenceDiagram
    participant D as Device
    participant S as Server
    D->>S: Connect: TLS, both sides show certificates
    D->>S: HELLO
    Note over S: Stores the check-in
    S-->>D: ACK, pending bit 0 if an update may wait
    opt A crash is waiting (§5.2)
        D->>S: XFER_START, XFER_CHUNK ...
        S-->>D: XFER_STATUS
    end
    opt A report of metrics is due (§6)
        D->>S: METRICS
        S-->>D: ACK
    end
    opt Log records are waiting (§7)
        D->>S: LOGS
        S-->>D: ACK
    end
    opt pending bit 0 was set (§5.3)
        D->>S: IMG_CHECK
        S-->>D: IMG_OFFER, or ACK
    end
    D->>S: Close
```

*Figure 17: A check-in*

1. The device MUST send `HELLO` first (§4.2).
2. It then sends, in any order, whatever it has: a waiting crash (§5.2), a report of metrics (§6) and log records (§7).
   A device SHOULD send a crash first, because it matters most and is small.
3. If any reply in the connection had `pending` bit 0 set, it SHOULD send `IMG_CHECK`, and continues as §5.3 says.
   A device whose last run ended in a crash SHOULD do this before it sends metrics and log records. The update may be what
   mends it, and this run may not last long enough for both.
4. It closes the connection.

A failure to send metrics or logs MUST NOT stop a device from asking for an update in the same check-in. Their data is
kept for the next check-in (§6.4, §7.2).

A check-in has **succeeded** once `HELLO` had its `ACK`. A device whose `HELLO` gets no reply, or an `ERROR`, has failed
to check in and waits as §9 says.

### 5.2 Crash upload

A device uploads a coredump in pieces, and can resume after a lost connection or a restart.

```mermaid
sequenceDiagram
    participant D as Device
    participant S as Server
    D->>S: XFER_START: kind 1, total_len, sha256
    Note over S: Finds or starts the upload
    S-->>D: XFER_STATUS: xfer_id, next_offset 0, chunk_max
    loop Until next_offset reaches total_len
        D->>S: XFER_CHUNK: xfer_id, offset, data
        S-->>D: XFER_STATUS: next_offset
    end
    Note over S: Checks the SHA-256, stores the upload
    S-->>D: XFER_STATUS: complete
    Note over D: Forgets the crash only now
```

*Figure 18: A crash upload*

1. The device sends `XFER_START`. The server replies with `XFER_STATUS`.
2. The device sends `XFER_CHUNK` from `next_offset`, each `data` no larger than `chunk_max`. Each reply gives the new
   `next_offset`.
3. When `next_offset` reaches `total_len` and the SHA-256 matches, the server stores the upload and replies with
   `complete` true. A device MUST keep the crash until it has seen `complete`.

**Resuming.** A server MUST identify an upload by the device and its `sha256`, so that `XFER_START` again, after a lost
connection or a restart, returns the same `xfer_id` and its progress. The device needs no state of its own about the
upload. Because of this, each upload's content MUST differ: a server takes an identical one as the same upload, already
complete. Tracegale's firmware puts a crash counter in every coredump for this reason.

**Repeats and gaps.** A server MUST NOT change an upload for a chunk it already has, or one that starts beyond
`next_offset`, and MUST still reply with the correct `next_offset`. A lost reply therefore costs one repeated chunk.

**Progress.** `chunk_max` MUST be at least 64, and a server MUST take every chunk it accepts whole. A device MAY give an upload up
after more chunks than that needs, so that a server can't keep it sending without end.

**Uploads that were given up.** A server MAY discard an unfinished upload, those without a chunk for longest first. A device that
still wants it hears `unknown_transfer`, and starts it again.

**A bad hash.** If the whole upload's SHA-256 doesn't match, the server replies `hash_mismatch` and discards the upload.

### 5.3 Firmware update

#### 5.3.1 Overview

The server only offers an image. The device decides whether to take it, downloads it, and its bootloader decides whether
to run it.

```mermaid
sequenceDiagram
    participant D as Device
    participant S as Server
    participant B as Bootloader
    D->>S: IMG_CHECK
    S-->>D: IMG_OFFER: image_ref, total_len, sha256
    loop Until the image is downloaded
        D->>S: IMG_GET: image_ref, offset, len
        S-->>D: IMG_DATA: bytes
        Note over D: Writes them to the second slot
    end
    Note over D: Checks the SHA-256, restarts when allowed
    D->>B: Try the new image
    Note over B: Checks the signature
    alt The new image reaches the server
        D->>S: Check-in from the new image
        Note over D: Confirms the image
        D->>S: IMG_RESULT: installed
    else It isn't confirmed in time
        Note over B: Brings the previous image back
        D->>S: IMG_RESULT: reverted, from the old image
    end
    S-->>D: ACK
```

*Figure 19: A firmware update*

#### 5.3.2 Offer

A device sends `IMG_CHECK` (§4.10). The server replies with `IMG_OFFER` if it has an update for the device, or `ACK`
otherwise. Before downloading, a device SHOULD decline, with `IMG_RESULT` and no download (§5.3.6), an offer it already
knows it can't take: an image that already failed on it, a kind it can't use, or one too large for its slot.

#### 5.3.3 Download

The device asks for bytes with `IMG_GET`, as often and in whatever sizes suit it, and writes each `IMG_DATA` to flash.

- **Resuming.** The device finds its position from what it has written, and asks from there. A server MUST NOT keep any
  per-download state that a resumed download depends on.
- **Piece size.** The device chooses, with `len`. Larger pieces cost less overhead (§9.6 has Tracegale's figures) but need
  more RAM. If a large piece never arrives, ask for smaller ones (§5.3.5). A server MAY cap what it sends; Tracegale's server sends at
  most 4,096 bytes of image in one `IMG_DATA`.
- **The first piece.** A device examines the image's 32-byte MCUboot header before it writes anything, so it asks for at
  least 32 bytes at offset 0, and a server MUST send at least 32 bytes in reply to such a request.
- **A changed rollout.** If the server answers `IMG_GET` with `unknown_image`, the device sends `IMG_CHECK` again. If the new
  offer has the same `sha256` and `total_len`, the device MAY continue its download under the new `image_ref`.

#### 5.3.4 Several requests in flight

During a download only, a device MAY send further `IMG_GET` requests before the replies to earlier ones arrive. It SHOULD
NOT have more than 8 outstanding. Over HTTPS a server MUST answer them in order (§10.2); over MQTT replies MAY arrive in
any order, and a device matches them by `id` (§10.3).

#### 5.3.5 When large replies never arrive (informative)

Some networks deliver the first part of a large reply and then nothing, so a download never gets past its first piece.
Tracegale's firmware deals with this itself: if a piece times out before any full-size piece has arrived since the device
started, it asks for pieces of at most 999 bytes (a 1,024-byte message, less 25 bytes of `IMG_DATA` overhead), reconnects
once and continues in the same check-in. It returns to full-size pieces at its next restart. Any device MAY do the same;
the protocol allows any `len`.

#### 5.3.6 Result

`IMG_RESULT` ends an update on a device. A device:

- MUST check the downloaded image's SHA-256 against the offer's `sha256` before it asks its bootloader to try the image, and
  sends `damaged` if they differ.
- sends `installed` once the image has run and been confirmed, from the new image. A device that already runs the offered
  image sends `installed` without downloading.
- sends `reverted` or `not_started`, from the old image, if the new one was brought back or never started. A device that
  can tell why its bootloader wouldn't start the image sends `wrong_signing_key` or `cannot_decrypt` instead, which it MAY do
  before it asks the bootloader to try.
- MAY send any outcome without downloading, to decline an offer.

A server MUST NOT offer an image again without limit to a device that keeps failing it. A device MUST NOT rely on the
server for this: it MAY decline an image that already failed on it, and SHOULD wait before it takes another update after a
failure (§9.5).

#### 5.3.7 Delta updates

`kind` 1 and `base_sha256` are reserved for delta images, after version 1. A version 1 device never says it can use
deltas, so a version 1 server offers only `kind` 0. `IMG_GET` and `IMG_DATA` would work unchanged for a delta.

### 5.4 Enrollment

A device with no certificate of its own gets one from an enrollment key.

1. The device's firmware is built with the server's host and CA certificate, and the enrollment key's claim certificate.
   The device is given the claim's private key, the **token**: `tge_` and the raw 32-byte P-256 private scalar in unpadded
   base64url.
2. The device makes its own P-256 key pair, once, and keeps it until it has a certificate. Its private key MUST NOT leave
   the device.
3. It connects with the claim certificate, over either binding, and sends `ENROLL` with its serial number, hardware and
   public key. It MUST NOT send `HELLO` or any other message on this connection.
4. The server answers `ENROLLED`. The device MUST check that the certificate is for its own public key and names
   `device_id`, then keeps both and connects as itself from then on.
5. Or the server answers `ERROR` `pending_approval` with a `retry_after_s`, and the device asks again after that time, with
   the same key pair.

| The request | The answer |
|---|---|
| A serial the key's project hasn't seen | A new device: `ENROLLED`, or `pending_approval` if the key holds new devices for approval |
| A known serial, with the key it was certified for | The same certificate again, so a lost reply does no harm |
| A known serial, with a different key | `pending_approval`, whatever the key's settings, until a person approves it |
| A revoked device, or a revoked or unknown enrollment key | `not_authorized` |

*Table 6: What a server answers to ENROLL*

`ENROLLED` holds only a certificate, which is public. That matters over MQTT, where every device enrolling with one key
shares that key's identity and topics.

## 6 Metrics

### 6.1 Reports

A `METRICS` message is one report: what a device measured over the `period_s` seconds that end when it's sent. A server
records when a report arrived, so a device needs no clock.

There are two kinds of metric. Every value is an integer from −2^63 to 2^63 − 1.

- A **gauge** is a reading at one moment, such as free memory. A report carries the latest reading.
- A **counter** adds up, such as bytes sent. A report carries the total for the period, and the device starts again from
  zero once the report is acknowledged.

### 6.2 System metrics

`system` holds what Tracegale's firmware measures by itself, as a map from these keys to values. A device sends the ones its
build can measure. A server MUST keep a key it doesn't know under its number, or ignore it.

<!-- registry: system-metrics -->

| Key | Name | Kind | Meaning |
|---|---|---|---|
| 1 | `uptime_s` | Gauge | Seconds since the device started |
| 2 | `heap_free` | Gauge | Bytes free in the system heap |
| 3 | `heap_low` | Gauge | The fewest bytes the system heap has had free since the device started |
| 4 | `stack_low` | Gauge | The fewest bytes any thread's stack has had free since the device started |
| 5 | `cpu_load` | Gauge | Thousandths of the period's CPU time that weren't spent idle |
| 6 | `net_sent` | Counter | Bytes sent on all network interfaces |
| 7 | `net_received` | Counter | Bytes received on all network interfaces |
| 8 | `checkin_failures` | Counter | Attempts to reach the server that failed |
| 9 | `checkin_ms` | Gauge | Milliseconds the latest check-in took, from opening the connection to the reply to `HELLO` |

*Table 7: System metrics*

<!-- example: metrics, what the firmware measured by itself -->
<div class="example" style="break-inside:avoid;margin-top:12px">
<p style="margin:0 0 6px">35 bytes, coloured by field, offsets in decimal.</p>
<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">   0  <span style="background:#d9d9d9;color:#111">84</span> <span style="background:#c9daf8;color:#111">01</span> <span style="background:#c9daf8;color:#111">04</span> <span style="background:#c9daf8;color:#111">09</span> <span style="background:#d9d9d9;color:#111">a2</span> <span style="background:#fce5cd;color:#111">00</span> <span style="background:#fce5cd;color:#111">19</span> <span style="background:#fce5cd;color:#111">0e</span> <span style="background:#fce5cd;color:#111">10</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">a6</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">1a</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">51</span>
  16  <span style="background:#d9ead3;color:#111">80</span> <span style="background:#d9ead3;color:#111">02</span> <span style="background:#d9ead3;color:#111">19</span> <span style="background:#d9ead3;color:#111">14</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">03</span> <span style="background:#d9ead3;color:#111">19</span> <span style="background:#d9ead3;color:#111">10</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">04</span> <span style="background:#d9ead3;color:#111">19</span> <span style="background:#d9ead3;color:#111">01</span> <span style="background:#d9ead3;color:#111">38</span> <span style="background:#d9ead3;color:#111">08</span> <span style="background:#d9ead3;color:#111">00</span> <span style="background:#d9ead3;color:#111">09</span>
  32  <span style="background:#d9ead3;color:#111">19</span> <span style="background:#d9ead3;color:#111">03</span> <span style="background:#d9ead3;color:#111">48</span></pre>
<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">
<thead><tr><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Field</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Key</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Length</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Value bytes</th><th style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;background:#e6ebe8;color:#111">Means</th></tr></thead><tbody>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:7px;font-family:monospace;white-space:nowrap">message</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">84</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">list of 4 parts, below</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">version</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 1</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">type</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">04</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">4, METRICS</td></tr>
<tr style="background:#c9daf8;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">id</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">09</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 9</td></tr>
<tr style="background:#d9d9d9;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:23px;font-family:monospace;white-space:nowrap">body</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a2</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 2 fields, below</td></tr>
<tr style="background:#fce5cd;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">period_s</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 0e 10</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 3600</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:39px;font-family:monospace;white-space:nowrap">system</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">a6</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">map of 6 entries, below</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">uptime_s</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">01</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">1a 00 01 51 80</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 86400</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">heap_free</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">02</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 14 00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 5120</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">heap_low</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">03</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 10 00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 4096</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">stack_low</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">04</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 01 38</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 312</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">checkin_failures</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">08</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">00</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 0</td></tr>
<tr style="background:#d9ead3;color:#111"><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;padding-left:55px;font-family:monospace;white-space:nowrap">checkin_ms</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">09</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap"></td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top;font-family:monospace;white-space:nowrap">19 03 48</td><td style="border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top">number 840</td></tr>
</tbody></table>
</div>
<!-- /example -->

*Figure 20: Example, METRICS with system metrics (informative)*

### 6.3 Application metrics

`gauges` and `counters` hold the application's own metrics. Each is an array of pairs: a name, then its value.

- A name is 1 to 32 bytes of ASCII letters, digits and `_`.
- The limit of 256 items in an array (§3.2) makes that 128 metrics of each kind in one message.
- A name that breaks these rules, or an array with an odd number of items, is `malformed`.

### 6.4 Rules

- **Nothing to report.** A device leaves out a gauge that wasn't set during the period, and MAY leave out a counter that
  didn't change. A report without a counter means it didn't change.
- **More than fits.** A device sends several `METRICS` messages with the same `period_s`, each metric in only one of them.
- **No reply.** A device keeps its values, and reports them later with a longer `period_s`. If only the reply was lost, the
  server has that period twice, so counters are estimates, not accounts.
- **Errors.** After `rate_limited` or `server_busy`, a device keeps its values and tries again later. After any other error
  it MUST discard the report, so that a report the server will never take isn't sent for ever.
- **Limits.** A server MAY limit how many different names it keeps, and how often a device reports. It drops the values of
  names beyond its limit without an error, so that the rest of the report is kept.

## 7 Logs

### 7.1 Records

Each item of `LOGS`' `records` is an array of five items:

| Item | Name | Type | Meaning |
|---|---|---|---|
| 0 | `seq` | uint | 0 for the first record kept after a start, and one more for each record after it |
| 1 | `uptime_ms` | uint | The device's uptime when it logged the record |
| 2 | `level` | uint | From Table 9 |
| 3 | `module` | text | The part of the firmware that logged it, 0 to 32 bytes |
| 4 | `text` | text | The message, 0 to 255 bytes |

*Table 8: A log record*

<!-- registry: levels -->

| Value | Name |
|---|---|
| 1 | `error` |
| 2 | `warning` |
| 3 | `info` |
| 4 | `debug` |

*Table 9: Log levels*

### 7.2 Rules

- **Order.** A device MUST send records in the order of their `seq`.
- **No duplicates.** A server remembers the highest `seq` it has stored for each device and `boot`, and MUST ignore records
  at or below it. A device that gets no reply therefore sends the same records again, and they're stored once.
- **Time.** A server stores a record at the time the message arrived, less the message's `uptime_ms`, plus the record's.
  A record from an earlier start can't be placed that way: a device sends those with that start's `boot` and without
  `uptime_ms`, and the server stores the arrival time and marks the time as unknown.
- **Text.** A device MUST replace bytes that aren't valid UTF-8, and cut a message that's too long.
- **Errors.** As for metrics: after `rate_limited` or `server_busy` a device keeps its records and tries again later. After
  any other error it MUST drop the records it sent. A record outside these rules, or a level outside 1 to 4, is
  `malformed`.
- **Limits.** A server MAY limit how many records it keeps for each device, and drops the rest without an error.

## 8 Errors

### 8.1 Error codes

<!-- registry: errors -->

| Code | Name | Meaning |
|---|---|---|
| 1 | `malformed` | The message breaks a rule of this specification |
| 2 | `unsupported_version` | The message's `version` isn't one the receiver speaks |
| 3 | `unsupported_type` | The message's `type` isn't one the receiver knows |
| 4 | `missing_field` | A required field is absent |
| 5 | `too_large` | A message, field or upload is larger than a limit |
| 6 | `bad_offset` | `IMG_GET`'s `offset` is outside the image |
| 7 | `hash_mismatch` | An upload's SHA-256 doesn't match its data |
| 8 | `unknown_transfer` | No such `xfer_id` for this device |
| 9 | `unknown_image` | No such `image_ref` for this device, for example after a rollout ended |
| 10 | `rate_limited` | The device is over a limit on how often it may send |
| 11 | `not_authorized` | The device may not do this, for example because it was revoked |
| 12 | `server_busy` | The server is overloaded, for now |
| 13 | `unsupported_kind` | An upload's or image's `kind` isn't supported |
| 14 | `pending_approval` | An enrolling device, or its new key, waits for a person to approve it |

*Table 10: Error codes*

### 8.2 What a device does

| Code | A device SHOULD |
|---|---|
| `malformed`, `missing_field` | Treat it as a bug in itself, and not repeat the message |
| `unsupported_version` | Stop, until a firmware or server upgrade |
| `unsupported_type` | Stop using that message for the rest of the connection |
| `too_large` | Send less: smaller pieces or fewer items |
| `bad_offset`, `unknown_image` | Send `IMG_CHECK` again, and restart the download from its offer |
| `hash_mismatch` | Start the upload again |
| `unknown_transfer` | Send `XFER_START` again |
| `rate_limited`, `server_busy` | Wait `retry_after_s` if given, otherwise back off (§9.2), and try again |
| `not_authorized` | Keep its credentials, and try again as after any failed check-in, waiting longer each time |
| `unsupported_kind` | Ignore that offer, declining it with `IMG_RESULT` (§5.3.6), or drop that upload |
| `pending_approval` | Send `ENROLL` again after `retry_after_s`, with the same key pair |

*Table 11: Handling errors*

A device MUST treat an error code it doesn't know as a failure of that request, and MUST NOT retry it without waiting.

## 9 Timing, retries and back-off

### 9.1 Reply timeout

A device waits a bounded time for each reply, and treats no reply in that time as a failed exchange and closes the
connection. Tracegale's firmware waits 30 seconds by default.

### 9.2 Back-off after a failed check-in

After a check-in fails, a device MUST wait before it tries again, and MUST wait longer after each further failure in a row,
up to a limit. It MUST add random jitter to each wait, so that a fleet that lost the server at the same moment doesn't
return in step.

Tracegale's firmware waits, after the n-th failure in a row:

```text
wait  = min(BACKOFF_MIN * 2^(n-1), BACKOFF_MAX)
delay = 3/4 * wait + random(0 .. wait/2)          (at least 1 second)
```

*Figure 21: Tracegale's back-off*

with `BACKOFF_MIN` 5 seconds and `BACKOFF_MAX` 3,600 seconds by default. A successful check-in resets n.

### 9.3 Waiting after an error

When an `ERROR` has `retry_after_s`, a device SHOULD wait at least that long, with jitter of up to a quarter either side,
before it sends that request again. A server SHOULD give `retry_after_s` with `rate_limited`, `server_busy` and
`pending_approval`.

### 9.4 Check-in schedule

A device checks in on its own schedule; the protocol doesn't set one. A device SHOULD check in soon after its network
comes up, and then at a regular interval. Tracegale's firmware checks in every hour by default. A server judges whether a
device is online from its check-ins.

### 9.5 Updates after a failure

After an update fails, a device SHOULD NOT take another update for a while, and SHOULD wait longer after each failure in a
row. Tracegale's firmware waits an hour by default, doubling with each further failure up to a day.

After a device runs a new image on trial, it MUST confirm it, or let its bootloader bring the previous image back, within a
bounded time, so that an image that can't reach the server doesn't stay. Tracegale's firmware allows 15 minutes by default.

### 9.6 Reference values (informative)

| What | Value | Where it's set |
|---|---|---|
| Reply timeout | 30 s | Device, `CONFIG_TRACEGALE_TIMEOUT_MS` |
| Check-in interval | 3,600 s | Device, `CONFIG_TRACEGALE_CHECKIN_INTERVAL_S` |
| First and longest back-off | 5 s, 3,600 s | Device, `CONFIG_TRACEGALE_BACKOFF_MIN_S` and `_MAX_S` |
| Wait after a failed update | 3,600 s, doubling to 86,400 s | Device, `CONFIG_TRACEGALE_OTA_HOLD_S` |
| Time to confirm a new image | 900 s | Device, `CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S` |
| `IMG_GET` requests in flight | 4, at most 8 | Device, `CONFIG_TRACEGALE_OTA_WINDOW` |
| Largest message | 1,024 bytes with updates on | Device, `CONFIG_TRACEGALE_MAX_MESSAGE` |
| Largest `IMG_DATA` piece | 4,096 bytes | Server |
| `chunk_max` for uploads | 4,096 bytes | Server |
| Most `XFER_CHUNK`s in one upload | `total_len` / 64, plus 8 | Device |
| `retry_after_s` with `server_busy` | 30 s | Server |
| Bytes around the data in `IMG_DATA` or `XFER_CHUNK` | 17 to 25 | Measured; about 3% of a 512-byte piece |

*Table 12: Tracegale's values*

## 10 Bindings

### 10.1 Every binding

There are two bindings, HTTPS and MQTT, carrying the same messages. A device uses one, with the same credentials either way.
Every binding MUST:

1. Use TLS 1.2 or later, and have no unencrypted mode in a production build.
2. Verify the server's certificate on every connection: its chain to the CA the device was given, its signatures, and its
   host name. Expiry is checked too when the device knows the time; a device without a clock can't before it first
   connects, which is acceptable because the CA is private to one server.
3. Authenticate the device with its own certificate, or an enrollment key's claim certificate, in the TLS handshake.
4. Carry each message as binary, every byte value unchanged. A link with a text-only mode, such as a modem's MQTT stack
   that checks payloads are UTF-8, MUST have it turned off.

Every binding SHOULD turn off TCP send batching (`TCP_NODELAY`), and SHOULD let a device use small TLS buffers: a server
SHOULD accept the Maximum Fragment Length extension or send small TLS records, or devices need a 16 KB receive buffer.

### 10.2 HTTPS

1. A device sends each message as the body of `POST /v1/m`, with content type `application/vnd.tracegale+cbor`.
2. The response's body is the reply message, with status 200. An `ERROR` reply also has status 200.
3. Any other status comes from the HTTP layer, such as a proxy or an overloaded server, and a device retries it as a failed
   exchange (§9.2).
4. A device keeps the connection open for its current check-in, then closes it.
5. During a download, a device MAY send several requests before it reads their replies (HTTP/1.1 pipelining, §5.3.4).
   A server, and any proxy in between, MUST answer them in order, as HTTP/1.1 requires. A response MUST have a
   `Content-Length` or use chunked transfer coding.

### 10.3 MQTT

1. MQTT 3.1.1.
2. A device publishes requests to `tg/v1/<identity>/up` and subscribes to `tg/v1/<identity>/down`, both at QoS 1.
   `<identity>` is the device's identity (§2.3).
3. A device connects with its identity as its client ID and a clean session. It MAY send `SUBSCRIBE` and its first request
   straight after `CONNECT`, without waiting for the broker's answers, which MQTT 3.1.1 allows. That saves two round trips. It
   MUST close the connection if either answer refuses it.
4. The broker MUST take the identity from the device's certificate, and its access rules MUST refuse any topic but the
   device's own. A server trusts the identity in a topic only because of these rules.
5. The reply to a message published on `up` is published on `down`, with the request's `id`. A device has one request
   outstanding at a time, except during a download (§5.3.4), whose replies MAY arrive in any order.
6. A broker keeps one connection for each identity: a new one ends the one before it. Devices that enroll share their
   enrollment key's identity (§5.4), so such a device SHOULD send `CONNECT`, `SUBSCRIBE` and `ENROLL` at once. The broker then
   has all it needs from the start, and a device that's pushed off has most likely been answered already. A device that waits
   for each answer first can be pushed off for three round trips, so on slow links many devices keep each other from enrolling.

## 11 Security considerations

- **Who a device is** comes only from its TLS certificate (§2.3). A device can't claim another's identity in a message,
  topic or client ID.
- **What runs on a device** is decided only by its bootloader's signature check. The server, and anything that controls it,
  can at most offer an image; `sha256` only detects damage (§4.11). A breached server therefore can't get its own image
  booted on a device that checks signatures with a key the server doesn't hold.
- **Downgrades.** A device SHOULD refuse an image older than the one it runs, and declines it with `downgrade`.
- **Untrusted input.** Each side MUST treat everything the other sends as untrusted: the strict encoding (§3.2) and limits
  (§3.3) exist so that a parser can reject a malicious message cheaply and the same way everywhere. Text from devices, such
  as log records, MUST be escaped wherever a server shows it.
- **Overload.** A server protects itself with `rate_limited` and `server_busy`, and devices spread their retries with
  jitter (§9). A device can't make the server keep state per download (§5.3.3).
- **Enrollment.** A token lets any device holding it enroll in its key's project, so it SHOULD be kept like a password and
  limited to the devices that need it. A device's private key never leaves it (§5.4), and a new key for a known serial
  always waits for a person to approve it (Table 6).
- **Revocation.** A server refuses a revoked device with `not_authorized` and, over MQTT, the broker refuses its certificate.
- **Privacy.** Messages carry no location or personal data unless an application puts it in its own metrics or logs.

## 12 Conformance

An implementation of either side conforms to this specification if it follows its MUST and SHALL rules. To check:

1. **Encoding.** Decode every message in `docs/protocol/vectors.json`. Each of its `valid` vectors MUST decode to what it
   states, and each `invalid` vector MUST be rejected, as `malformed` where a reply is possible. An encoder MUST produce
   exactly the bytes of each valid vector from its stated contents.
2. **Conversation.** `tools/wire/spec_server.py` plays a server, from enrollment to a finished update, and can misbehave on
   request: a dropped connection, a damaged piece, a rollout that ends mid-download, a busy server, and an enrollment that
   waits for approval. The protocol guide's "Check your own device code" says how to run it.
3. **Reading the wire.** `tools/wire/tracegale_wire.py` decodes any message from its hexadecimal bytes, offline.

The firmware's and the server's own test suites hold both to the same vectors.

## 13 Number assignments

This document is the registry of every number in the protocol. A new number is assigned only by a revision of this document,
which adds a row to the relevant table:

| Numbers | Table | Unassigned values |
|---|---|---|
| Message types | Table 3 | Receivers reply `unsupported_type` |
| `pending` bits | §4.3 | Senders send 0, receivers ignore |
| Reset reasons | Table 4 | Treated as 0 |
| Upload kinds (`XFER_START` `kind`) | §4.7 | Receivers reply `unsupported_kind` |
| Coredump flags | §4.7 | Senders send 0 |
| Image kinds (`IMG_OFFER` `kind`) | §4.11 | Devices decline with `unsupported_kind` |
| Update outcomes | Table 5 | Treated as a failure another try won't change |
| System metrics | Table 7 | Kept under their number, or ignored |
| Log levels | Table 9 | `malformed` |
| Error codes | Table 10 | A failure of that request |

*Table 13: Where numbers are assigned*

## 14 Revisions

Version 1 of the protocol has grown only in ways existing implementations understand (§3.6). This chapter lists what each
Tracegale release changed in the protocol, and each revision of this document.

### 14.1 Protocol changes

- **Tracegale 1.0.0-rc.1, 16 November 2026.** Version 1: `HELLO`, `ACK`, `ERROR`, `METRICS`, `LOGS`, the `XFER_` uploads and
  the `IMG_` updates, over HTTPS and MQTT.
- **Tracegale 1.0.0-rc.2, 17 November 2026.** Enrollment: `ENROLL`, `ENROLLED` and the error `pending_approval`.
- **Tracegale 1.0.0-rc.18, 20 December 2026.** Over HTTPS, a device may have several `IMG_GET` requests in flight
  (§5.3.4, §10.2). Before, only one.
- **Tracegale 1.0.0-rc.19, 20 December 2026.** No change to messages. Tracegale's firmware shrinks its `IMG_GET` pieces when
  large replies never arrive (§5.3.5).
- **Tracegale 1.0.0-rc.31, 25 December 2026.** No change to messages. Over MQTT, a device may send its first request without
  waiting for the broker's answers (§10.3). Tracegale's firmware does, and it now waits as long as an `ERROR` asks (§9.3).
- **Tracegale 1.0.0-rc.32, 26 December 2026.** No change to messages. §5.1 now advises a device that keeps crashing to ask for its
  update before it sends metrics and log records.
- **Tracegale 1.0.0-rc.33, 26 December 2026.** No change to messages. A server that has more to do than it can may announce an update at a later
  check-in (§4.3), and may discard uploads that were given up (§5.2). Tracegale's server does both.
- **Tracegale 1.0.0-rc.34, 26 December 2026.** No change to messages.
- **Tracegale 1.0.0-rc.35, 26 December 2026.** No change to messages.
- **Tracegale 1.0.0-rc.36, 27 December 2026.** Two update outcomes, `wrong_signing_key` and `cannot_decrypt` (Table 5), for devices that can tell why
  their bootloader wouldn't start an image. An older server treats them as it treats any outcome it doesn't know. A server may answer `ENROLL` with
  `rate_limited` when there's no room for another device, with an hour or so to wait.
- **Tracegale 1.0.0-rc.37, 27 December 2026.** No change to messages.
- **Tracegale 1.0.0-rc.38, 27 December 2026.** No change to messages.
- **Tracegale 1.0.0-rc.39, 27 December 2026.** No change to messages.
- **Tracegale 1.0.0-rc.40, 27 December 2026.** No change to messages.
- **Tracegale 1.0.0-rc.41, 27 December 2026.** No change to messages.
- **Tracegale 1.0.0-rc.42, 28 December 2026.** No change to messages.
- **Tracegale 1.0.0-rc.43, 28 December 2026.** No change to messages.
- **Tracegale 1.0.0, 30 December 2026.** No change to messages.
- **Tracegale 1.0.1, 30 December 2026.** No change to messages.
- **Tracegale 1.0.2, 2 January 2027.** No change to messages.
- **Tracegale 1.1.0, 2 January 2027.** No change to messages.

### 14.2 Revisions of this document

- **Revision 1.0, 20 December 2026, with Tracegale 1.0.0-rc.21.** First edition. It specifies, with the same rules, what the
  protocol guide described, and adds: normative key words, a section for each message with its fields and an example
  generated from the test vectors, timing and retries in one chapter, security considerations, conformance, and number
  assignments.

## 15 Glossary

| Term | Meaning |
|---|---|
| Binding | How messages travel over one kind of connection: HTTPS or MQTT |
| Build ID | The GNU build ID linkers put in an image: a hash that names exactly one build |
| CBOR | Concise Binary Object Representation, RFC 8949 |
| Check-in | One connection on which a device reports in (§5.1) |
| Claim certificate | An enrollment key's certificate, built into firmware, with which a device enrolls |
| Coredump | Zephyr's record of a crash: registers and memory, for decoding later |
| Enrollment key | What lets devices get their own certificates without anything pasted per device |
| Gauge, counter | Kinds of metric: a reading at one moment, and a total for a period |
| MCUboot | The bootloader Tracegale's firmware updates with. It checks each image's signature |
| Rollout | A server's decision that some devices should update to an image |
| Second slot | The flash area a device downloads an update into, beside the running image |
| Token | An enrollment key's private key, given to devices |

*Table 14: Terms*

## 16 References

| Reference | Title |
|---|---|
| BCP 14, RFC 2119 | Key words for use in RFCs to indicate requirement levels |
| RFC 8174 | Ambiguity of uppercase vs lowercase in RFC 2119 key words |
| RFC 8949 | Concise Binary Object Representation (CBOR) |
| RFC 5246, RFC 8446 | The Transport Layer Security (TLS) protocol, versions 1.2 and 1.3 |
| RFC 6066 | TLS extensions, including Maximum Fragment Length |
| RFC 9112 | HTTP/1.1 |
| MQTT 3.1.1 | OASIS standard, 29 October 2014 |
| FIPS 180-4 | Secure Hash Standard: SHA-256 |
| SEC 2 | Recommended elliptic curve domain parameters: P-256 (secp256r1) |
| MCUboot | MCUboot's image format and design: <https://docs.mcuboot.com/> |
| Zephyr coredump | `include/zephyr/debug/coredump.h` in the Zephyr Project |

*Table 15: References*
