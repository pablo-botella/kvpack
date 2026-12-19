// Command kvpack checks a .kvp declaration, generates the code that packs
// and unpacks its commands, replies and records — Go, C (over capi/kvpack.h)
// Harbour (over capi/kvpclass.prg) and Xbase++ (over ot4xb) — and validates
// message files against it.
//
//	kvpack check api.kvp
//	kvpack gen [-go api_kvp.go] [-pkg api] [-c api_kvp.h] [-hb folder] [-xpp folder] [-genansimethods] [-prefix api] api.kvp
//	kvpack validate [-reply] api.kvp message.bin
//	kvpack version
//
// -c writes the header and, next to it, the .c of the same name. -go and -c
// also write the skeleton of the handler of the server side, to copy and fill:
// <package>_handler-go.txt and <prefix>_handler-c.txt. -hb and -xpp write the
// messages as classes, a .prg per command and one with the records, and the
// class a server inherits from, <prefix>_service.prg; -genansimethods adds to
// them each text in ANSI. -prefix starts the C, Harbour
// and Xbase++ names and -pkg is the Go package; both default to what the .kvp proposes
// in a names section, then to the service it declares, then to its file
// name.
// validate applies the rules of the generated code to one message and
// prints it with the declared names.
package main

import (
	"errors"
	"flag"
	"fmt"
	"os"
	"runtime/debug"
	"strings"

	"github.com/pablo-botella/kvpack/compiler"
)

const usage = `kvpack checks a .kvp declaration, generates code from it and validates
messages against it.

usage:
  kvpack check file.kvp
  kvpack gen [flags] file.kvp
  kvpack validate [-reply] file.kvp message.bin
  kvpack version

gen flags:
  -go file      write Go code (package -pkg) and, next to it, <package>_handler-go.txt
  -pkg name     Go package name (default: what the .kvp names, its service, or its base name)
  -c file.h     write a C header and, next to it, the .c of the same name and
                <prefix>_handler-c.txt
  -hb folder    write the messages as Harbour classes over capi/kvpclass.prg: a
                .prg per command, <prefix>_<command>.prg, <prefix>_records.prg and
                <prefix>_service.prg, the class a server inherits from
  -xpp folder   the same as Xbase++ classes over ot4xb. They have the same names
                and are used in the same way
  -genansimethods
                with -hb and -xpp: each text has another member, its name and _a,
                with the same text in ANSI (in Harbour, in the code page of the
                program)
  -prefix p     prefix of C, Harbour and Xbase++ names (default: what the .kvp names, its service, or its base name)

Tuplesets, and lists of anything but text, int32 and records, are not supported
yet by -hb and -xpp: what has one is not written and the command fails naming it.

The _handler-*.txt files are the skeleton of the handler of the server side:
code to copy and fill, written again on every run.

validate reads the message as the command (or record) its number names, or
as that command's reply with -reply, and fails when a generated decoder
would refuse it.
`

func main() {
	// mkskill owns the generate-* documentation commands: CheckParams runs
	// one if kvpack was invoked as such, else falls through.
	if err, done := MkskillSpec.CheckParams(); done {
		return
	} else if err != nil {
		fmt.Fprintln(os.Stderr, "kvpack:", err)
		os.Exit(1)
	}
	if err := run(os.Args[1:]); err != nil {
		fmt.Fprintln(os.Stderr, "kvpack:", err)
		os.Exit(1)
	}
}

func printUsage() {
	fmt.Fprint(os.Stderr, usage)
	fmt.Fprintf(os.Stderr, "  %s\n", strings.ReplaceAll(MkskillSpec.Usage(false), "\n", "\n  "))
}

func run(args []string) error {
	if len(args) == 0 {
		printUsage()
		os.Exit(2)
	}
	switch args[0] {
	case "check":
		if len(args) != 2 {
			return fmt.Errorf("check takes one .kvp file")
		}
		f, err := compiler.Load(args[1])
		if err != nil {
			return err
		}
		fmt.Println(f.Summary())
		return nil
	case "gen":
		return generate(args[1:])
	case "validate":
		return cmdValidate(args[1:])
	case "version":
		// the embed says which release this claims to be; the build info
		// says what was actually compiled
		if MkskillSpec.Version != "" {
			fmt.Println("kvpack " + MkskillSpec.Version + " (" + buildVersion() + ")")
		} else {
			fmt.Println("kvpack " + buildVersion())
		}
		return nil
	case "-h", "-help", "--help", "help":
		printUsage()
		return nil
	}
	return fmt.Errorf("unknown command %q (check, gen, validate, version)", args[0])
}

// buildVersion is the module version the binary was compiled at: a tagged
// build or `go install ...@vX.Y.Z` reports the tag, a local build "dev".
func buildVersion() string {
	bi, ok := debug.ReadBuildInfo()
	if !ok || bi.Main.Version == "" || bi.Main.Version == "(devel)" {
		return "dev"
	}
	return bi.Main.Version
}

func generate(args []string) error {
	fs := flag.NewFlagSet("gen", flag.ContinueOnError)
	fs.Usage = func() { fmt.Fprint(os.Stderr, usage) }
	goOut := fs.String("go", "", "")
	pkg := fs.String("pkg", "", "")
	cOut := fs.String("c", "", "")
	hbOut := fs.String("hb", "", "")
	xppOut := fs.String("xpp", "", "")
	ansi := fs.Bool("genansimethods", false, "")
	prefix := fs.String("prefix", "", "")
	if err := fs.Parse(args); err != nil {
		return err
	}
	if fs.NArg() != 1 {
		return fmt.Errorf("gen takes one .kvp file (flags go before it)")
	}
	f, err := compiler.Load(fs.Arg(0))
	if err != nil {
		return err
	}
	err = f.Generate(compiler.Output{Go: *goOut, C: *cOut, Harbour: *hbOut, Xbase: *xppOut, AnsiMethods: *ansi, Package: *pkg, Prefix: *prefix})
	if errors.Is(err, compiler.ErrNothing) {
		return fmt.Errorf("gen: nothing to write (-go, -c, -hb or -xpp)")
	}
	return err
}
