// Package compiler is the kvpack command as a package: it reads a .kvp
// declaration, checks it, generates the code of its messages in Go, C,
// Harbour and Xbase++, and validates messages against it. The commands of
// kvpack and of the packages built on it are a thin layer over it.
//
//	f, err := compiler.Load("api.kvp")
//	if err == nil {
//		err = f.Generate(compiler.Output{Go: "api_kvp.go", C: "api_kvp.h"})
//	}
package compiler

import (
	"bytes"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"

	"github.com/pablo-botella/kvpack/internal/gen"
	"github.com/pablo-botella/kvpack/internal/schema"
)

// File is a .kvp declaration already read and checked, with the files it
// includes.
type File struct {
	path string
	decl *schema.File
}

// Load reads and checks a declaration. An error names the file and the line.
func Load(path string) (*File, error) {
	d, err := schema.ParseFile(path)
	if err != nil {
		return nil, err
	}
	return &File{path: path, decl: d}, nil
}

// Summary says in one line what the file declares.
func (f *File) Summary() string {
	return fmt.Sprintf("%s: %d commands, %d replies, %d records", f.path, len(f.decl.Commands()), len(f.decl.Replies()), len(f.decl.Records()))
}

// Output says what Generate writes. An empty file name leaves that language
// out.
type Output struct {
	Go string // the Go file; next to it, <package>_handler-go.txt
	C  string // the C header; next to it, the .c of the same name and <prefix>_handler-c.txt
	// Harbour and Xbase are folders that exist: the messages as classes, a
	// .prg per command, <prefix>_records.prg and <prefix>_service.prg, the
	// class a server inherits from. Both have the same names and
	// are used in the same way: in Harbour over capi/kvpclass.prg, in Xbase++
	// over ot4xb.
	Harbour string
	Xbase   string
	// AnsiMethods adds to those classes a member for each text, its name and
	// _a: the same text in ANSI.
	AnsiMethods bool

	// Package is the Go package and Prefix what the C, Harbour and Xbase++
	// names start with. Both default to what the declaration proposes in a
	// names section, then to the service it declares, then to its file name.
	Package string
	Prefix  string
}

// ErrNothing is what Generate returns when no file is asked for.
var ErrNothing = errors.New("nothing to write")

// Generate writes the code. A file whose content would not change is left
// untouched.
func (f *File) Generate(o Output) error {
	if o.Go == "" && o.C == "" && o.Harbour == "" && o.Xbase == "" {
		return ErrNothing
	}
	base := defaultName(f.path)
	if f.decl.Service != "" { // the names start from the service, when there is one
		base = f.decl.Service
	}
	// a name given here wins; then the one the declaration proposes in a
	// names section; then the service, or the file name
	pkg := o.Package
	if pkg == "" {
		if pkg = f.decl.Package(); pkg == "" {
			pkg = base
		}
	}
	prefixOf := func(lang string) string {
		if o.Prefix != "" {
			return o.Prefix
		}
		if p := f.decl.Prefix(lang); p != "" {
			return p
		}
		return base
	}
	if o.Go != "" {
		b, err := gen.Go(f.decl, pkg)
		if err != nil {
			return err
		}
		if err := write(o.Go, b); err != nil {
			return err
		}
		skel, err := gen.GoHandler(f.decl, pkg)
		if err != nil {
			return err
		}
		if skel != nil {
			if err := write(filepath.Join(filepath.Dir(o.Go), pkg+"_handler-go.txt"), skel); err != nil {
				return err
			}
		}
	}
	if o.C != "" {
		h, c, err := gen.C(f.decl, prefixOf(schema.C), o.C)
		if err != nil {
			return err
		}
		if err := write(o.C, h); err != nil {
			return err
		}
		if err := write(swapExt(o.C, ".c"), c); err != nil {
			return err
		}
		skel, err := gen.CHandler(f.decl, prefixOf(schema.C), o.C)
		if err != nil {
			return err
		}
		if skel != nil {
			if err := write(filepath.Join(filepath.Dir(o.C), prefixOf(schema.C)+"_handler-c.txt"), skel); err != nil {
				return err
			}
		}
	}
	// what one of the two cannot have is left out, and the rest is written: it
	// does not depend on it
	var lacks []string
	for _, l := range []struct {
		lang, label, folder string
		classes             func(*schema.File, string, bool) ([]gen.PrgFile, []string, error)
	}{
		{schema.Harbour, "Harbour", o.Harbour, gen.Harbour},
		{schema.Xbase, "Xbase++", o.Xbase, gen.Xbase},
	} {
		if l.folder == "" {
			continue
		}
		files, missing, err := l.classes(f.decl, prefixOf(l.lang), o.AnsiMethods)
		if err != nil {
			return err
		}
		for _, x := range files {
			if err := write(filepath.Join(l.folder, x.Name), x.Text); err != nil {
				return err
			}
		}
		if len(missing) > 0 {
			lacks = append(lacks, fmt.Sprintf("the %s classes cannot have these yet, and they were not written:\n  %s", l.label, strings.Join(missing, "\n  ")))
		}
	}
	if len(lacks) > 0 {
		return errors.New(strings.Join(lacks, "\n"))
	}
	return nil
}

// defaultName is the .kvp base name as an identifier: "my-api.kvp" -> "my_api".
func defaultName(path string) string {
	n := strings.TrimSuffix(filepath.Base(path), filepath.Ext(path))
	n = regexp.MustCompile(`[^a-z0-9_]`).ReplaceAllString(strings.ToLower(n), "_")
	if n == "" || n[0] < 'a' || n[0] > 'z' {
		n = "kvp_" + n
	}
	return n
}

func swapExt(path, ext string) string {
	return strings.TrimSuffix(path, filepath.Ext(path)) + ext
}

// write leaves a file untouched when its content is already b, so a build
// that depends on timestamps does not rebuild for nothing.
func write(path string, b []byte) error {
	if old, err := os.ReadFile(path); err == nil && bytes.Equal(old, b) {
		return nil
	}
	return os.WriteFile(path, b, 0o644)
}
