---
mkskill:
  pos: 10
  in: readme
---

# kvpack

A tiny binary format that packs the data of a call — a request or its
reply — between programs written in **Go**, **C**, **Harbour** and
**Xbase++/ot4xb**: a command number plus a flat list of typed key/value items, with
a crc32 over the payload. No transport, and nothing beyond the standard
library of each language (ot4xb, in Xbase++): what the keys mean is the
application's contract, the format only carries them.

```sh
go get github.com/pablo-botella/kvpack
```

- **24-byte header, 8 bytes per item, everything aligned to 8.** `command`,
  `nitems`, `size`, `crc32`; then `key`, `type`, `size`, value.
  Little-endian everywhere.
- **Typed values plus nesting** — `int32`, `int64`, `ts` (Unix seconds),
  `text` (UTF-8), `bin`, `bool`, `float64`, `ds` (a day, `yyyymmdd`),
  `null` (present, no value) and `msg`: a whole message as a value, so a
  reply can carry records and lists of records.
- **Dynamic tuples** — for data whose shape is only known when the message
  is built (the rows of a query): a definition written on the fly (type,
  name and an opaque meta per field) followed by its tuples, each holding
  only values. Any field can be null.
- **Verified before use** — a decoder checks magic, version, item count, every
  size, every type and the crc32 (nested messages included) before handing
  anything back. A message that decodes is a well-formed message.
- **Error replies are messages** — key 0 carries a text; the transport status
  stays out of it.
- **One set of bytes in every language** — the Go package here, an ANSI C
  writer/reader and a Harbour wrapper in `capi/`, and the Xbase++ classes of
  ot4xb. All of them write and read, and the tests pin the bytes.
- **Xbase++/ot4xb** — Xbase++ is supported with
  [ot4xb](https://github.com/pablo-botella/ot4xb) 1.8.2 or later, which
  carries the classes that write and read the messages. `kvpack gen -xpp`
  generates the code the application needs: a class for each request, reply
  and record.
- **Any transport** — a message is bytes: an HTTP body, a socket, a file.
  `Read` takes exactly one from a stream, bounded.
- **Names when you want them** — declare commands, replies and records once
  in a `.kvp` file and the `kvpack` command generates Go structs, C structs,
  Harbour classes and Xbase++ classes (over ot4xb)
  that pack, unpack and check required fields. The classes of both are used in
  the same way; they do not cover tuples yet, nor every kind of list (see
  [Declarations and generated code](#declarations-and-generated-code)).
- **Both ends of a call, still with no transport** — from the same file it
  generates a multiplexer for the side that serves (it finds the command of
  a message and calls the application's handler) and a call per command for
  the side that asks. What carries the bytes in between is yours, and it
  can carry several services at once: each call says which one it is for.

---

