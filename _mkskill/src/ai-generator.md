---
mkskill:
  pos: 220
  in: ai*
---

## Declarations and the kvpack command

A `.kvp` file names commands, replies, records and their keys; `kvpack gen`
turns it into Go, C, Harbour and Xbase++ code. Prefer it over hand-written key
constants when a project has more than a couple of commands.

```
command login = 1              # header: command name = number
    user      text   = 1       # field: name type = key [list | optional] [nullable]
    when      ts     = 3   optional
reply login                    # takes command login's number
    events    event  = 3   list
record event = 100             # a nested message; its number is the record kind
    id        int32  = 1
```

```sh
kvpack check api.kvp
kvpack gen -go api_kvp.go -pkg api -c api_kvp.h -hb hb -xpp xpp [-genansimethods] [-prefix api] api.kvp
```

`-hb` (Harbour) and `-xpp` (Xbase++) take a folder that exists and write a `.prg`
per command and `<prefix>_records.prg`.

Outside the blocks: `service name [id N]` names the service the file
declares (one or more commands; the name is not on the wire, it replaces the
file name as the default of `-pkg` and `-prefix`). Its id (16 bits, decimal
or `0x` hexadecimal, 0 when not written) IS on the wire: the command of a
call is `id<<16 | number`, so a command number is 0..65535 (a record number
any `uint32`) and the calls of several services can share a connection. The
generated constant is `ServiceID` (Go) or `<PREFIX>_SERVICE_ID` (C),
and in Harbour and Xbase++ `n_service` of the class of each command, there
only when the id is not 0. `include "other.kvp"` reads
another file, path relative to the including one, into the same
declaration: one namespace, names and numbers unique across the files,
types resolved after everything is read. A file with `service` cannot be
included.

`names [lang [side]]` sections (lang `go`/`c`/`harbour`/`xbase`/`*`, side
`server`/`client`/`*`; omitted = any; most specific wins) name what is
generated: `command X = name`, `reply X = name`, `record X = name` (the type
of a block; `*` for all, with `*` in the name for each one's own),
`package = name` (Go), `prefix = name` (C, Harbour, Xbase++), and `service = name`
in a section with a side: the multiplexer (`server`) or the client
(`client`); default `Server`/`Client` in Go, the prefix in C.
Lowercase with `_`,
converted per language; a type name is whole (no prefix added) and its
functions follow it. Types are named only in sections with no side.
`-pkg`/`-prefix` override.

- **Go:** `CmdLogin`, `RecEvent`; per block a struct (`Login`, `LoginReply`,
  `Event`) with `Pack() *kvpack.Message` and `Unpack(m) error`. Optional
  scalars are plain values (zero = absent), single records are pointers,
  lists are slices.
- **C:** `API_CMD_LOGIN`, keys `API_LOGIN_USER`; a fixed-size struct
  `api_login` over `kvp_arena.h` (compile `kvpack.c`, `dyn_buffer.c`,
  `kvp_arena.c`). Members are records: scalars `{ null, value }` assigned
  directly; text/bin/msg `{ null, size, off }` set with `kvp_set_text` /
  `kvp_set_bytes(&a, &s.f, ...)` and read with `kvp_st_ptr(&b, &s.f)`;
  records `{ null, has, value }`. Variable data lives in an arena, a
  `kvp_buffer` (`kvp_buffer_init(&a, malloc, free, 0, 0)` …
  `kvp_buffer_free(&a)`), by offset. `memset` the struct to zero first.
  Functions: `_size(&s, &a)` (exact message size), `_encode(&s, &a, buf,
  cap, &len)`, `_decode(&b, &s)` over a buffer holding the message
  (`kvp_buffer_wrap(&b, bytes, n)`, nothing copied), per list
  `_add_<f>(&a, &s, v)` and the walk `_<f>(&b, &s, &it, &v)` of a decoded
  struct (zero `it` first). A decoded struct encodes again, with the
  buffer it was decoded from, to the same bytes.
- **Harbour and Xbase++:** the same classes, used in the same way, over
  `TKvpRequest` and `TKvpResponse`: in Harbour those of `capi/kvpclass.prg` (link it
  with `kvpack.c` and `hbkvpack.c`), in Xbase++ those of ot4xb (1.8.2.0 or higher;
  nothing of `capi/`). Only `int64` and `ts` differ: numbers in Harbour, objects in
  Xbase++. Per command `api_login`, with
  `n_command`, `c_command` and the objects `req` (`api_login_request`) and
  `res` (`api_login_response`, or a plain `TKvpResponse`, with no fields, when
  the command declares no reply);
  per record `api_event`, with `n_record`. A field is an access and assign
  method of its name; with `-genansimethods` a text has another,
  `<name>_a`, in ANSI (in Harbour, the code page of the program).
  `o:req` and `o:res` have `get_message()` --> the bytes, or `NIL` with
  `nError` set, and `set_message( cBytes )` --> `nError` (0 none, -10 a
  required field is missing, -11 an error reply). To reply with an error
  assign its text, in UTF-8, to `o:res:cError`: it is sent instead of the
  fields (`cError_a` is the same text in ANSI); after reading, `cError` holds the text of an error reply, `NIL` if
  it was none. Under them, in records too, `__kvp_serialize( ow )` and
  `__kvp_unserialize( rd )` write and read the fields over a `TKvpWriter` and
  a `TKvpReader`. An optional field not set is `NIL` and any other value is sent, a
  zero or `""` too. Not supported yet: a `tupleset`, and lists of anything but `text`,
  `int32` and records; a command or record that has one is not written and
  `kvpack gen` fails naming it after writing the rest.
  `<prefix>_service.prg` has the class a server inherits from: declare in yours
  `on_<command>( req , res )` per command, which fills `res` or sets `res:cError`;
  `__kvp_dispatch( nCommand , cRequest , @cReply , @lExecuted )` --> 0 or an error
  (-8 unknown command) calls it. No handler skeleton is generated. Refused as field names: in Xbase++ its
  words (`if`, `next`, `step`, `is`, `request`, ...) and in Harbour `if`, `iif`, `local` and
  `nil`; `classname`,
  `classobject`, `isderivedfrom`, `new`, `init`, `initclass`, the members of the two
  parents (`n_command`, `n_service`, `nerror`, `cerror`, `cerror_a`, `get_message`,
  `set_message`), `n_record`, and with
  `-genansimethods` the `_a` name of a text.
- **Server side** (Go and C): a
  multiplexer with no transport. It creates the message of the command,
  unpacks the request into it and calls the application's handler,
  `On<Command>`; replying is the handler's job, with the message and the
  context (the caller's, passed through untouched). Nobody is called for
  an unknown command (in Go `errors.Is(err, kvpack.ErrUnknownCommand)`, in C
  `KVP_E_NOT_FOUND`) or a missing required field. The multiplexer takes the
  command by its number alone: whoever serves several services finds the
  service by the id in the high 16 bits, takes the id out before
  dispatching and puts it back in the reply (the kvrpc servers
  do; by hand: `m.Command >> 16` in Go, `kvp_service` /
  `kvp_set_service` in C).
  - Go: `type Handler interface { OnLogin(ctx context.Context, msg
    *LoginMsg) ... }`; `LoginMsg{Request Login; Reply LoginReply}` with
    `Pack()` and `PackError(text)`; `NewServer(h).Dispatch(ctx, m) error`.
  - C: `api_handler` (a struct of `void (*on_login)(void *app,
    api_login_msg *msg, void *ctx)`; `NULL` = not served);
    `api_login_msg { request; reply; b }` (`b`: the buffer the request
    lies in; the reply is encoded with its own `_encode` and the handler's
    arena); `api_dispatch(&h, app, &b, ctx)` --> `KVP_OK`, the error of
    `kvp_parse`, `KVP_E_NOT_FOUND` or `KVP_E_MISSING`.
  Both also write a handler skeleton to copy, regenerated each run and not
  compiled: `<pkg>_handler-go.txt`, `<prefix>_handler-c.txt`.
- **Client side** (Go and C), no transport in it either: a call per
  command over whatever carries it.
  - Go: `type Caller interface { Call(ctx, req *kvpack.Message)
    (*kvpack.Message, error) }`; `NewClient(c).Login(ctx, &req)
    (*LoginReply, error)`; a command with no reply returns `error`. An
    error reply is the error, with the server's text. The client has a
    `Service uint16` field, `ServiceID` by default: set it for a server
    that has the service under another id.
  - C: `api_client { int (*call)(void *transport, kvp_buffer *io); void
    *transport; uint16_t service; }`, filled by `api_client_init(&c, call,
    transport)` (`service` = `API_SERVICE_ID`; set it after for another
    id): `call` sends the request `io` holds and leaves the
    reply in `io`, returning 0. `api_call_login(&c, &req, &a, &io,
    &reply)` (`io`: a growing `kvp_buffer` other than the arena `a`; the
    reply refers to it; no `reply` argument for a command with none) -->
    `KVP_OK`, `KVP_E_CALL` (the transport failed), `KVP_E_REPLY` (read
    the text with `kvp_error_text` over `io`), `KVP_E_MISSING`.
  Every generated call writes the id of the client's service into the high
  16 bits of the command. Client and server can be joined in memory (a call
  straight into the multiplexer, the id taken out on the way), which is how
  the tests run them.

| `.kvp` | Go | C | Harbour | Xbase++ |
|---|---|---|---|---|
| `int32` / `int64` | `int32` / `int64` | `kvp_int32_st` / `kvp_int64_st` | numeric | numeric / `LARGE_INTEGER` |
| `ts` | `time.Time` | `kvp_ts_st` (Unix seconds) | numeric (Unix seconds) | `FILETIME64` in UTC, assigned with its `SetValue()`: a timestamp, a date, 0 for now |
| `text` | `string` | `kvp_text_st` | string | character |
| `bin` | `[]byte` | `kvp_bin_st` | string | character |
| `bool` | `bool` | `kvp_bool_st` | logical | logical |
| `float64` | `float64` | `kvp_float64_st` | numeric | numeric |
| `ds` | `time.Time` (zero = null date) | `kvp_ds_st` `yyyymmdd` (0 = null date) | date (empty = null) | date (empty = null) |
| `msg` | `*kvpack.Message` | `kvp_msg_st` (encoded bytes; `kvp_st_msg` parses) | character: the bytes of a whole message | character: the bytes of a whole message |
| record | `*Rec` (`[]Rec` in a list) | `<prefix>_<rec>_st`: `{ null, has, value }` | object of class `<prefix>_<rec>` | object of class `<prefix>_<rec>` |
| list | slice | `kvp_list_st` (`count`; `_add_<f>`, walk `_<f>`) | array; `text`, `int32` and records only, for now | array; `text`, `int32` and records only, for now |
| `tupleset` | `*kvpack.TupleSet` | `kvp_tupleset_st` (`nfields`, `ntuples`); built with `kvp_tupleset_field` / `_begin` / `_int32`… / `_null` / `_end(&a, &s.f)`, read with `kvp_tupleset_open(&b, &s.kvp, KEY, &m, &def)` then `kvp_tuple_next` / `kvp_tuple_field` | not supported yet | not supported yet |

Modifiers: `optional`, `list` (the key repeats), `nullable` (the key may
hold a null instead of a value: Go `<Field>Null bool`, C the record's
`null`, Harbour and Xbase++ `NIL`). They decide when a field is written:

| declared | written | when it does not arrive |
|---|---|---|
| (nothing) | always | decode fails |
| `optional` | when not empty (zero, no bytes); in Harbour and Xbase++ when not `NIL` | reads empty; `NIL` in Harbour and Xbase++ |
| `nullable` | always, as value or as null | decode fails |
| `optional nullable` | when not null (a zero IS written) | reads null |

`nullable` goes with neither `list` nor `tupleset`. A `tupleset` declares
no fields — the definition travels in the message — and takes `optional`
only.

Empty values: zero, no bytes, false, null date, a message of command 0 and
no items, a record of empty fields, a tuple definition of no fields. A field
nobody set holds its empty value, so a struct that was only created (Go zero
value, with `nil` pointers; C `memset` to zero; Harbour and Xbase++
`new()`) writes the same bytes in every language: every non-optional field as its empty
value. An optional tupleset of no fields is not written and an absent one
reads as no fields. A record that always holds itself (through fields that
are neither optional nor lists) is refused.

Rules: a decode fails only when a required field is missing or of another
type — a null counts as another type unless the field is `nullable` (Go: an error naming it; C: `KVP_E_MISSING`; Harbour and Xbase++: -10); a reply with
key 0 is an error reply (Go: the error is the server's text; C:
`KVP_E_REPLY`; Harbour and Xbase++: -11). Unknown keys are ignored. Never edit the generated files:
change the `.kvp` and regenerate.
