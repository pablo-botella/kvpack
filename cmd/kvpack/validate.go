package main

import (
	"flag"
	"fmt"
	"os"

	"github.com/pablo-botella/kvpack/compiler"
)

// cmdValidate checks a message file against a declaration with the rules of
// the generated code and prints it with the declared names.
func cmdValidate(args []string) error {
	fs := flag.NewFlagSet("validate", flag.ContinueOnError)
	fs.Usage = func() { fmt.Fprint(os.Stderr, usage) }
	reply := fs.Bool("reply", false, "")
	if err := fs.Parse(args); err != nil {
		return err
	}
	if fs.NArg() != 2 {
		return fmt.Errorf("validate takes a .kvp file and a message file (flags go before them)")
	}
	f, err := compiler.Load(fs.Arg(0))
	if err != nil {
		return err
	}
	b, err := os.ReadFile(fs.Arg(1))
	if err != nil {
		return err
	}
	n, err := f.Validate(os.Stdout, b, *reply)
	if err != nil {
		return err
	}
	if n > 0 {
		return fmt.Errorf("%s: %d problem(s)", fs.Arg(1), n)
	}
	return nil
}
