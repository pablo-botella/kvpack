---
mkskill:
  pos: 30
---

## Commands

| Command | Description |
|---|---|
| `check file.kvp` | Read and check a declaration; print what it declares |
| `gen [flags] file.kvp` | Generate Go, C, Harbour and/or Xbase++ code |
| `validate [-reply] file.kvp message.bin` | Check one message against the declaration and print it with names |
| `version` | Print the version (embedded release + build info) |
| `generate-claude-skill`, `generate-agent-docs` | Write the AI docs of kvpack |

`gen` flags (they go before the file):

| Flag | Description |
|---|---|
| `-go file` | Go code, package `-pkg`, and next to it `<package>_handler-go.txt`, the skeleton of the handler of the server side |
| `-pkg name` | Go package name (default: the one a `names` section of the `.kvp` gives, then its service, then its base name) |
| `-c file.h` | C header, and the `.c` of the same name next to it, and `<prefix>_handler-c.txt`, the skeleton of the handler |
| `-hb folder` | Harbour classes over `capi/kvpclass.prg`: a `.prg` per command, `<prefix>_records.prg` and `<prefix>_service.prg`, the class a server inherits from |
| `-xpp folder` | The same as Xbase++ classes over ot4xb, used in the same way |
| `-genansimethods` | With `-hb` and `-xpp`: each text has another method, its name and `_a`, with the same text in ANSI (in Harbour, the code page of the program) |
| `-prefix p` | Prefix of the C, Harbour and Xbase++ names (default: the one a `names` section of the `.kvp` gives, then its service, then its base name) |

Tuplesets, and lists of anything but `text`, `int32` and records, are not
supported yet by `-hb` and `-xpp`: what has one is not written, and the command
fails naming it after writing the rest.

A file whose content would not change is not rewritten, so builds that
look at timestamps stay quiet.
