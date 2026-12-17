---
mkskill:
  pos: 225
---

## The compiler as a package

`github.com/pablo-botella/kvpack/compiler` is the `kvpack` command as a Go
package, for a tool that reads `.kvp` files itself. The command is a thin
layer over it.

```go
f, err := compiler.Load("api.kvp")            // read and check, includes too
fmt.Println(f.Summary())
err = f.Generate(compiler.Output{             // what is left empty is not written
	Go: "api_kvp.go", Package: "api",
	C:  "client/api_kvp.h",
})
err = f.Validate(os.Stdout, message, false)   // true: as the reply of its command
```
