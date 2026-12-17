---
mkskill:
  pos: 85
  in: readme
---

## C, Harbour and Xbase++/ot4xb

`capi/` holds the same format for programs that are not Go, and unlike a
reader-only companion both sides **write and read**: a Harbour program or a
C client builds its requests and parses the replies with the same bytes
the Go package produces.

- `kvpack.h` / `kvpack.c` — ANSI C (C89 plus 64-bit integers), nothing
  beyond the C standard library, **no allocation**: the writer fills a
  buffer the caller provides, the reader points into the bytes the caller
  received. MSVC, MinGW, gcc, clang; 32 or 64 bit.
- `dyn_buffer.h` / `kvp_arena.h` (and their `.c`) — optional, for when
  the size of a message is not known in advance: a buffer that grows
  through the `malloc` and `free` the application hands in, and over it
  messages as fixed structs whose variable data lives in that one block.
  The C code generated from a `.kvp` is built on them.
- `kvpclass.prg` — Harbour classes over the wrapper: `TKvpWriter` and
  `TKvpReader`, and `TKvpRequest` and `TKvpResponse`, the parents of the classes
  generated from a `.kvp`. They are used as those of the same names in ot4xb.
- `hbkvpack.c` / `kvpack.ch` — the Harbour wrapper over the C code:
  handles released by the garbage collector, `KvpGet` returning the value
  typed by the item (numeric, string or a nested handle).
- Xbase++ uses nothing of `capi/`: it writes and reads through the classes of
  [ot4xb](https://github.com/pablo-botella/ot4xb) 1.8.2 or later, which carries
  its own writer and reader in its DLL, and `kvpack gen -xpp` generates over them
  the classes of a `.kvp`.
- A test for Go, C and Harbour, all three pinning the **same canonical message**:
  `test_kvpack.c`, `test_hbkvpack.prg` and the Go test. The generated code has
  a canonical message of its own, pinned in the four languages.

```c
kvp_begin(&w, buf, sizeof buf, CMD_LOGIN);
kvp_add_text(&w, K_USER, "bob");
kvp_add_ts(&w, K_WHEN, (int64_t)time(NULL));
kvp_end(&w, &len);                                   /* buf[0..len) is the message */

if (kvp_parse(reply, n, &m) == KVP_OK)              /* everything verified */
    kvp_get_text(&m, K_NAME, name, sizeof name);
```

```xbase
hMsg := KvpNew( CMD_LOGIN )
KvpAddText( hMsg, K_USER, "bob" )
cBytes := KvpEncode( hMsg )

hIn := KvpParse( cReply, @nError )
? KvpGet( hIn, K_NAME )
FOR EACH hRow IN KvpGetAll( hIn, K_EVENTS )
   ? KvpGet( hRow, K_ID )
NEXT
```

Build and the full function list are in [`capi/README.md`](capi/README.md).

---

