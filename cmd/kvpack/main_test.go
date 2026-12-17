package main

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

const apiKvp = "../../test/kvpgen/api.kvp"

func TestGen(t *testing.T) {
	dir := t.TempDir()
	err := run([]string{"gen", "-go", filepath.Join(dir, "a.go"), "-c", filepath.Join(dir, "a.h"), apiKvp})
	if err != nil {
		t.Fatal(err)
	}
	for _, f := range []string{"a.go", "a.h", "a.c"} {
		b, err := os.ReadFile(filepath.Join(dir, f))
		if err != nil || !bytes.Contains(b, []byte("DO NOT EDIT")) {
			t.Errorf("%s: %v", f, err)
		}
	}
	// the skeletons of the handler, named after the package and the prefix
	for f, want := range map[string]string{
		"api_handler-go.txt": "func (h *MyHandler) OnLogin(ctx context.Context, msg *LoginMsg) {",
		"api_handler-c.txt":  "static void on_login(void *app, api_login_msg *msg, void *ctx)",
	} {
		if b, err := os.ReadFile(filepath.Join(dir, f)); err != nil || !bytes.Contains(b, []byte(want)) {
			t.Errorf("%s: %v", f, err)
		}
	}
	if b, _ := os.ReadFile(filepath.Join(dir, "a.go")); !bytes.Contains(b, []byte("package api")) {
		t.Error("default package is not the .kvp name")
	}
	if err := run([]string{"gen", apiKvp}); err == nil {
		t.Error("gen with nothing to write accepted")
	}
}

// -hb and -xpp write what they can, and fail naming what they cannot.
func TestGenClasses(t *testing.T) {
	hb, xpp, ansi := t.TempDir(), t.TempDir(), t.TempDir()
	err := run([]string{"gen", "-hb", hb, "-xpp", xpp, apiKvp})
	if err == nil || strings.Count(err.Error(), "command query: ") != 2 || strings.Count(err.Error(), "command every: ") != 2 {
		t.Errorf("%v, want query and every named twice", err)
	}
	if err := run([]string{"gen", "-hb", ansi, "-genansimethods", apiKvp}); err == nil {
		t.Error("query and every were not named")
	}
	for _, c := range []struct{ dir, file, want string }{
		{hb, "api_login.prg", "CREATE CLASS api_login_request INHERIT TKvpRequest\n"},
		{hb, "api_heartbeat.prg", "::res := TKvpResponse():new( 2 )\n"},
		{hb, "api_records.prg", "CREATE CLASS api_person\n"},
		{xpp, "api_login.prg", "CLASS api_login_request FROM TKvpRequest\r\n"},
		{xpp, "api_heartbeat.prg", "::res := TKvpResponse():new( 2 )\r\n"},
		{xpp, "api_records.prg", "CLASS api_person\r\n"},
		{ansi, "api_login.prg", "ASSIGN user_a( v ) INLINE "},
	} {
		if b, err := os.ReadFile(filepath.Join(c.dir, c.file)); err != nil || !bytes.Contains(b, []byte(c.want)) {
			t.Errorf("%s: no %q: %v", c.file, c.want, err)
		}
	}
	for _, dir := range []string{hb, xpp} {
		if b, _ := os.ReadFile(filepath.Join(dir, "api_login.prg")); bytes.Contains(b, []byte("user_a")) {
			t.Error("ANSI methods that nobody asked for")
		}
		if _, err := os.Stat(filepath.Join(dir, "api_query.prg")); err == nil {
			t.Error("query was written")
		}
	}
}

// A declaration that names its service gives the generated names from it,
// not from its file name, and may be spread over files it includes.
func TestGenService(t *testing.T) {
	dir := t.TempDir()
	for name, text := range map[string]string{
		"main.kvp":  "service sqlbk\ninclude \"types.kvp\"\ncommand query = 1\n sql text = 1\nreply query\n results result = 1 list\n",
		"types.kvp": "record result = 100\n rows text = 1\n",
	} {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	err := run([]string{"gen", "-go", filepath.Join(dir, "a.go"), "-c", filepath.Join(dir, "a.h"), "-hb", dir, filepath.Join(dir, "main.kvp")})
	if err != nil {
		t.Fatal(err)
	}
	for file, want := range map[string]string{
		"a.go":              "package sqlbk",
		"a.h":               "} sqlbk_result;",
		"sqlbk_records.prg": "CREATE CLASS sqlbk_result\n",
	} {
		if b, _ := os.ReadFile(filepath.Join(dir, file)); !bytes.Contains(b, []byte(want)) {
			t.Errorf("%s: no %q: the names do not start from the service", file, want)
		}
	}
	// -pkg and -prefix still have the last word
	err = run([]string{"gen", "-go", filepath.Join(dir, "b.go"), "-pkg", "other", filepath.Join(dir, "main.kvp")})
	if b, _ := os.ReadFile(filepath.Join(dir, "b.go")); err != nil || !bytes.Contains(b, []byte("package other")) {
		t.Errorf("-pkg ignored: %v", err)
	}
	if err := run([]string{"check", filepath.Join(dir, "main.kvp")}); err != nil {
		t.Error(err)
	}
}
