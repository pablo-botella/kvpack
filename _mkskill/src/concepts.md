---
mkskill:
  pos: 30
  in: readme
---

## Concepts

| Term | What it is |
|------|------------|
| **Message** | One unit on the wire: a 24-byte header (command, item count, data size, crc32) and the items. The same shape serves as request and as reply. |
| **Command** | A `uint32` the application assigns: *what* is asked (`login`, `clock-in`) or, in a nested message, *what kind of record* this is. The format gives it no meaning. The generated code splits the one of a call in two: the id of the service in the high 16 bits, the number of the command in the low 16. |
| **Item** | A key (`uint16`), a type (`uint16`) and a value. Keys are the application's; a key may repeat, which is how a list travels. |
| **Type** | `int32` (4 bytes), `int64` (8), `ts` (8: Unix seconds, UTC), `text` (UTF-8, no terminator), `bin` (raw), `msg` (a whole message nested as the value), `bool` (1), `float64` (8, IEEE 754), `ds` (8: a day as `yyyymmdd`, Harbour's `DToS`) `null` (0: the key is present and has no value), or the pair `tupledef` / `tuple`. |
| **Tuples** | A structure declared on the fly and then repeated: under one key a `tupledef` (per field its type, its name and a meta that is the application's) and right after it zero or more `tuple` items, each with one value per field, or null. |
| **Error reply** | A reply whose key 0 holds a text. `NewError` builds one, `ErrorText` reads it; a transport status (HTTP, say) stays at success because the message is the protocol. |
| **Service** | The commands of one `.kvp` declaration, grouped under a name and, when it says one, an id of 16 bits. The name is not on the wire: it groups, and it is what the generated names start from. The id is: it travels in the command of each call and tells the calls of one service from those of another over the same channel. |
| **Multiplexer** | Generated from a `.kvp` for the side that serves: given a message, it finds its command, unpacks the request and calls the handler. It has no transport in it. |
| **Handler** | The application's part of the server side: a function per command, `On` and its name, that gets the message of the call and its context. |
| **Context** | Whatever the caller of the multiplexer gives for one call (who asks, how to reply). The generated code passes it on and never looks at it. |
| **Canonical message** | A fixed message whose bytes are pinned in the Go, C and Harbour tests, so the three implementations are proven to agree byte for byte. |

The package **encodes and decodes** — it does not own a server, a socket or
a schema. Keys and commands are constants the application declares on each
side (a `const` block in Go, a `.h` in C, a `.ch` in Harbour and Xbase++), or
once in a `.kvp` declaration that the `kvpack` command turns into code for the
four.
The declaration is not part of the format: the bytes are the same either way.

---

