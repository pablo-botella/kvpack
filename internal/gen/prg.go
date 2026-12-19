package gen

import (
	"fmt"
	"strings"

	"github.com/pablo-botella/kvpack/internal/schema"
)

// What the generators of Xbase++ and Harbour share: the classes of both have
// the same names and are used in the same way. The parents they inherit from,
// TKvpRequest and TKvpResponse, and the TKvpWriter and TKvpReader they work
// with, are in ot4xb for Xbase++ and in capi/kvpclass.prg for Harbour.

// PrgFile is a .prg of the generated classes.
type PrgFile struct {
	Name string // with no folder
	Text []byte
}

// prgLang is what is of one language.
type prgLang struct {
	lang, label string   // schema.Xbase, "Xbase++"
	crlf        bool     // the line ends
	shared      []string // the classes the generated code works with
	sharedBy    string   // who has them
	include     string
	ansi        bool   // a member in ansiName, its name and _a, for each text
	ansiName    string // what _a is
	// taken says whether the methods of a class cannot have that name
	taken func(bl *schema.Block, name string) bool
	call  func(w func(string, ...any), f *schema.File, b *schema.Block, c prgNames)
	block func(w func(string, ...any), f *schema.File, tn names, bl *schema.Block, cls string, ansi bool)
	// service writes the class cls that a server inherits from, with those
	// commands; nil when the language has none yet
	service func(w func(string, ...any), f *schema.File, cls string, cmds []*schema.Block, calls map[*schema.Block]prgNames)
}

// prgParent is the class a block inherits from, "" for a record.
func prgParent(bl *schema.Block) string {
	switch bl.Kind {
	case schema.Command:
		return "TKvpRequest"
	case schema.Reply:
		return "TKvpResponse"
	}
	return ""
}

// prgParentNames are the members that a request and a response take from
// their parents; cerror and cerror_a are of the response alone.
var prgParentNames = map[string]bool{
	"n_command": true, "n_service": true, "nerror": true, "get_message": true, "set_message": true,
}

// prgNames are the names of the three classes of a command.
type prgNames struct {
	call, req, res string
	reply          *schema.Block // nil when the command declares none
}

const prgRule = "//----------------------------------------------------------------------------------------------------------------------\n"

// prgUsage is the comment before the classes of the messages.
func (l *prgLang) usage() string {
	s := "// Text is UTF-8.\n"
	if l.ansi {
		s = "// Text is stored as UTF-8: name is UTF-8, name_a is the same text in " + l.ansiName + ".\n"
	}
	return s + "// An optional field holds NIL when it is not set.\n"
}

// prgClasses generates the messages of a declaration as classes: a .prg per
// command, named after its class <prefix>_<command>, with that class (req and
// res) and the classes of its request and its response, over TKvpRequest and
// TKvpResponse (the second one as it is when the command declares no reply);
// and <prefix>_records.prg, with a class per record. A field is a variable,
// its name after __, with an access and an assign method of its name; with
// ansi, a text has another one, its name and _a. A field that is not set, or a
// null, is NIL. And, where there is one, <prefix>_service.prg, with the class
// a server inherits from.
//
// TKvpReader does not read every type yet (see prgMissing): what needs one of
// those is left out, and missing says what and why, a line for each.
func prgClasses(f *schema.File, prefix string, l *prgLang) (files []PrgFile, missing []string, err error) {
	if !prefixRe.MatchString(prefix) {
		return nil, nil, fmt.Errorf("%s prefix %q: use lowercase letters, digits and _", l.label, prefix)
	}
	tn, err := typeNames(f, l.lang, prefix)
	if err != nil {
		return nil, nil, err
	}
	if err := holdsItself(f); err != nil {
		return nil, nil, err
	}
	for _, bl := range f.Blocks {
		if err := prgFieldNames(l, bl); err != nil {
			return nil, nil, err
		}
	}

	// the names of the classes, which neither language tells apart by case
	taken := map[string]string{}
	for _, n := range l.shared {
		taken[strings.ToUpper(n)] = "a class of " + l.sharedBy
	}
	take := func(cls string, b *schema.Block) error {
		if o, ok := taken[strings.ToUpper(cls)]; ok {
			return fmt.Errorf("%s:%d: the %s class %s of %s %s has the name of %s", b.File, b.Line, l.label, cls, b.Kind, b.Name, o)
		}
		taken[strings.ToUpper(cls)] = "a class of " + b.Kind.String() + " " + b.Name
		return nil
	}
	replies := map[string]*schema.Block{}
	for _, b := range f.Replies() {
		replies[b.Name] = b
	}
	calls := map[*schema.Block]prgNames{}
	for _, b := range f.Commands() {
		c := prgNames{call: tn[b], req: tn[b] + "_request", res: tn[b] + "_response", reply: replies[b.Name]}
		if c.reply != nil {
			if n := f.TypeName(l.lang, c.reply); n != "" { // the declaration names it
				c.res = n
			}
		}
		for _, cls := range []string{c.call, c.req} {
			if err := take(cls, b); err != nil {
				return nil, nil, err
			}
		}
		if c.reply != nil {
			if err := take(c.res, c.reply); err != nil {
				return nil, nil, err
			}
		}
		calls[b] = c
	}
	for _, b := range f.Records() {
		if err := take(tn[b], b); err != nil {
			return nil, nil, err
		}
	}

	svc := prefix + "_service"
	if l.service != nil && len(f.Commands()) > 0 {
		if o, ok := taken[strings.ToUpper(svc)]; ok {
			return nil, nil, fmt.Errorf("%s: the %s class %s of the server has the name of %s", f.Name, l.label, svc, o)
		}
	}

	add := func(name, text string) {
		if l.crlf {
			text = strings.ReplaceAll(text, "\n", "\r\n")
		}
		files = append(files, PrgFile{name, []byte(text)})
	}
	start := "// " + header(f) + "\n#include \"" + l.include + "\"\n" + prgRule
	recName := prefix + "_records.prg"

	var written []*schema.Block
	for _, b := range f.Commands() {
		c := calls[b]
		if c.call+".prg" == recName && len(f.Records()) > 0 {
			return nil, nil, fmt.Errorf("%s:%d: command %s and the records would both be written to %s", b.File, b.Line, b.Name, recName)
		}
		why := prgMissing(b, nil)
		if why == "" && c.reply != nil {
			why = prgMissing(c.reply, nil)
		}
		if why != "" {
			missing = append(missing, fmt.Sprintf("command %s: %s", b.Name, why))
			continue
		}
		var sb strings.Builder
		w := func(format string, a ...any) { fmt.Fprintf(&sb, format, a...) }
		w("%s", start)
		l.call(w, f, b, c)
		w("%s", prgRule+l.usage()+prgRule)
		l.block(w, f, tn, b, c.req, l.ansi)
		w("%s", prgRule)
		if c.reply != nil {
			l.block(w, f, tn, c.reply, c.res, l.ansi)
			w("%s", prgRule)
		}
		add(c.call+".prg", sb.String())
		written = append(written, b)
	}

	var sb strings.Builder
	w := func(format string, a ...any) { fmt.Fprintf(&sb, format, a...) }
	w("%s// The records: messages that travel inside the messages of the calls\n%s", start, l.usage()+prgRule)
	some := false
	for _, b := range f.Records() {
		if why := prgMissing(b, nil); why != "" {
			missing = append(missing, fmt.Sprintf("record %s: %s", b.Name, why))
			continue
		}
		some = true
		l.block(w, f, tn, b, tn[b], l.ansi)
		w("%s", prgRule)
	}
	if some {
		add(recName, sb.String())
	}

	if l.service != nil && len(written) > 0 {
		sb.Reset()
		w("%s", start)
		l.service(w, f, svc, written, calls)
		w("%s", prgRule)
		add(svc+".prg", sb.String())
	}
	return files, missing, nil
}

// prgNew are the parameters of the init of TKvpRequest and TKvpResponse: the
// command and, when it is not 0, the id of the service.
func prgNew(f *schema.File, b *schema.Block) string {
	if f.ServiceID != 0 {
		return fmt.Sprintf("%d , %d", b.Number, f.ServiceID)
	}
	return fmt.Sprint(b.Number)
}

// prgFieldNames refuses the names the methods of a class cannot take.
func prgFieldNames(l *prgLang, bl *schema.Block) error {
	other := map[string]string{} // the _a members
	for _, fl := range bl.Fields {
		if l.ansi && fl.Type == schema.Text {
			other[fl.Name+"_a"] = fl.Name
		}
	}
	for _, fl := range bl.Fields {
		if l.taken(bl, fl.Name) || bl.Kind != schema.Record && prgParentNames[fl.Name] ||
			bl.Kind == schema.Record && fl.Name == "n_record" ||
			bl.Kind == schema.Reply && (fl.Name == "cerror" || fl.Name == "cerror_a") {
			return fmt.Errorf("%s:%d: field name %q is taken in %s class", fl.File, fl.Line, fl.Name, article(l.label))
		}
		if o := other[fl.Name]; o != "" {
			return fmt.Errorf("%s:%d: field name %q is the one of the text %s in %s in %s class", fl.File, fl.Line, fl.Name, o, l.ansiName, article(l.label))
		}
	}
	return nil
}

func article(label string) string {
	if label[0] == 'X' {
		return "an " + label
	}
	return "a " + label
}

// prgMissing says which field of a block, or of the records in it, has a type
// TKvpReader cannot read; "" when it reads them all.
func prgMissing(bl *schema.Block, seen map[*schema.Block]bool) string {
	if seen == nil {
		seen = map[*schema.Block]bool{}
	}
	seen[bl] = true
	for _, fl := range bl.Fields {
		switch {
		case fl.Type == schema.TupleSet:
			return fmt.Sprintf("field %s of %s %s is a tupleset", fl.Name, bl.Kind, bl.Name)
		case fl.Type == schema.Rec:
			if !seen[fl.Record] {
				if why := prgMissing(fl.Record, seen); why != "" {
					return why
				}
			}
		case fl.List && fl.Type != schema.Text && fl.Type != schema.Int32:
			return fmt.Sprintf("field %s of %s %s is a list of %s", fl.Name, bl.Kind, bl.Name, fl.Type)
		}
	}
	return ""
}

// prgVars gives the width of the names of the fields of a block and, for
// each field, the comment of its variable: the line of the declaration.
func prgVars(bl *schema.Block) (width int, notes []string) {
	twidth := 0
	typeOf := func(fl *schema.Field) string {
		if fl.Type == schema.Rec {
			return fl.Record.Name
		}
		return fl.Type
	}
	for _, fl := range bl.Fields {
		width = max(width, len(fl.Name))
		twidth = max(twidth, len(typeOf(fl)))
	}
	for _, fl := range bl.Fields {
		mod := ""
		if fl.List {
			mod += "   list"
		}
		if fl.Optional {
			mod += "   optional"
		}
		if fl.Nullable {
			mod += "   nullable"
		}
		notes = append(notes, fmt.Sprintf("//  %-*s  %-*s  = %d%s", width, fl.Name, twidth, typeOf(fl), fl.Key, mod))
	}
	return width, notes
}

// prgSerialize writes the method that writes the fields: its first line, and
// its body after in.
func prgSerialize(w func(string, ...any), bl *schema.Block, first, in string) {
	w("%s// Adds the fields to ow, a TKvpWriter that the caller creates and destroys. Returns its error, 0 when there is none\n%s", indentOf(first), first)
	for _, fl := range packOrder(bl) {
		v := "::__" + fl.Name
		put := fmt.Sprintf("ow:put_%s( %d , %s )", fl.Type, fl.Key, v)
		note := ""
		if fl.Type == schema.Rec {
			put = fmt.Sprintf("ow:put_record( %d , %d , %s )", fl.Key, fl.Record.Number, v)
			note = fmt.Sprintf("  // record %s = %d", fl.Record.Name, fl.Record.Number)
		}
		switch {
		case fl.List && fl.Type == schema.Text:
			w("%sow:put_text_list( %d , %s )\n", in, fl.Key, v)
		case fl.List && fl.Type == schema.Rec:
			w("%saeval( %s , {|o| ow:put_record( %d , %d , o ) } )%s\n", in, v, fl.Key, fl.Record.Number, note)
		case fl.List:
			w("%saeval( %s , {|n| ow:put_%s( %d , n ) } )\n", in, v, fl.Type, fl.Key)
		case fl.Optional:
			w("%[1]sif %[2]s != NIL\n%[1]s   %[3]s%[4]s\n%[1]send\n", in, v, put, note)
		case fl.Nullable:
			w("%[1]sif %[2]s != NIL\n%[1]s   %[3]s%[4]s\n%[1]selse\n%[1]s   ow:put_null( %[5]d )\n%[1]send\n", in, v, put, note, fl.Key)
		default:
			w("%s%s%s\n", in, put, note)
		}
	}
	w("%sreturn ow:nError\n", in)
}

// prgUnserialize writes the method that reads the fields, like prgSerialize.
func prgUnserialize(w func(string, ...any), tn names, bl *schema.Block, first, in string) {
	width, _ := prgVars(bl)
	w("%s// Fills the fields from rd, a TKvpReader that the caller creates and destroys. Returns its error, 0 when there is none\n%s", indentOf(first), first)
	for _, fl := range bl.Fields {
		opt := ""
		if fl.Optional {
			opt = " , .t." // NIL when it did not come
		}
		get := fmt.Sprintf("rd:get_%s( %d%s )", fl.Type, fl.Key, opt)
		switch {
		case fl.List && fl.Type == schema.Rec:
			get = fmt.Sprintf("rd:get_record_list( %d , {|| %s():new() } )", fl.Key, tn[fl.Record])
		case fl.List:
			get = fmt.Sprintf("rd:get_%s_list( %d )", fl.Type, fl.Key)
		case fl.Type == schema.Rec:
			get = fmt.Sprintf("rd:get_record( %d , %s():new()%s )", fl.Key, tn[fl.Record], opt)
		}
		if fl.Nullable && !fl.Optional {
			get = fmt.Sprintf("iif( rd:is_null( %d ) , NIL , %s )", fl.Key, get)
		}
		if fl.Optional && !fl.Nullable && fl.Type == schema.DS {
			w("%s::%-*s := %s  // a null date is NIL\n", in, width+2, fl.Name, get)
			continue
		}
		w("%s::__%-*s := %s\n", in, width, fl.Name, get)
	}
	w("%sreturn rd:nError\n", in)
}

func indentOf(s string) string { return s[:len(s)-len(strings.TrimLeft(s, " "))] }
