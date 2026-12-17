package gen

import (
	"fmt"

	"github.com/pablo-botella/kvpack/internal/schema"
)

// hbReserved are the field names a Harbour class cannot take: the messages
// every object already answers, and the words the compiler refuses as one.
var hbReserved = map[string]bool{
	"new": true, "init": true, "error": true, "self": true, "super": true,
	"classname": true, "classh": true, "classsel": true, "isderivedfrom": true, "iskindof": true, "msgnotfound": true, "nil": true, "if": true, "iif": true, "local": true,
}

// Harbour generates the messages of a declaration as Harbour classes over
// those of capi/kvpclass.prg: see prgClasses. An int64 is a number, and so is
// a ts, its Unix seconds.
func Harbour(f *schema.File, prefix string, ansi bool) (files []PrgFile, missing []string, err error) {
	return prgClasses(f, prefix, &prgLang{
		lang: schema.Harbour, label: "Harbour",
		shared: []string{"TKvpWriter", "TKvpReader", "TKvpRequest", "TKvpResponse"}, sharedBy: "kvpclass.prg",
		include: "hbclass.ch", ansi: ansi, ansiName: "the code page of the program",
		taken: func(bl *schema.Block, name string) bool { return hbReserved[name] },
		call:  hbCall, block: hbBlock,
	})
}

// hbCall writes the class of a command: its number, its name and the objects
// of its request and its response.
func hbCall(w func(string, ...any), f *schema.File, b *schema.Block, c prgNames) {
	w("// command %s = %d\n%s", b.Name, b.Number, prgRule)
	w("CREATE CLASS %s\n", c.call)
	w("   ACCESS n_command INLINE %d\n", b.Number)
	w("   ACCESS c_command INLINE \"%s\"\n", b.Name)
	if f.ServiceID != 0 {
		w("   ACCESS n_service INLINE %d\n", f.ServiceID)
	}
	if c.reply != nil {
		w("   VAR req , res\n")
	} else {
		w("   VAR req , res  // res has no fields: the command declares no reply\n")
	}
	w("   METHOD init()\nENDCLASS\n\nMETHOD init() CLASS %s\n   ::req := %s():new()\n", c.call, c.req)
	if c.reply != nil {
		w("   ::res := %s():new()\n", c.res)
	} else {
		w("   ::res := TKvpResponse():new( %s )\n", prgNew(f, b))
	}
	w("   return Self\n")
}

// hbEmpty is the empty value of the type of a field.
func hbEmpty(tn names, fl *schema.Field) string {
	switch fl.Type {
	case schema.Int32, schema.Int64, schema.TS, schema.Float64:
		return "0"
	case schema.Msg:
		return xbmEmptyMsg
	case schema.Bool:
		return ".f."
	case schema.DS:
		return `hb_SToD( "" )`
	case schema.Rec:
		return tn[fl.Record] + "():new()"
	}
	return `""`
}

// hbBlock writes the class of a request, a response or a record.
func hbBlock(w func(string, ...any), f *schema.File, tn names, bl *schema.Block, cls string, ansi bool) {
	width, vars := prgVars(bl)
	parent := prgParent(bl)
	if parent != "" {
		w("CREATE CLASS %s INHERIT %s\n", cls, parent)
	} else {
		w("CREATE CLASS %s\n", cls)
	}
	for i, fl := range bl.Fields {
		w("   VAR __%-*s    %s\n", width, fl.Name, vars[i])
	}
	if bl.Kind == schema.Record {
		w("   ACCESS n_record INLINE %d\n", bl.Number)
	}
	w("\n")
	for _, fl := range bl.Fields {
		hbAccess(w, tn, fl, ansi)
	}
	w("\n   METHOD init()\n   METHOD __kvp_serialize( ow )\n   METHOD __kvp_unserialize( rd )\nENDCLASS\n")

	// what is not optional starts with the empty value of its type, so that a
	// new object writes the same as in the other languages
	w("\nMETHOD init() CLASS %s\n", cls)
	if parent != "" {
		w("   ::%s:init( %s )\n", parent, prgNew(f, bl))
	}
	for _, fl := range bl.Fields {
		v := hbEmpty(tn, fl)
		if fl.List {
			v = "{}"
		} else if fl.Optional {
			v = "NIL"
		}
		w("   ::__%-*s := %s\n", width, fl.Name, v)
	}
	w("   return Self\n\n")
	prgSerialize(w, bl, fmt.Sprintf("METHOD __kvp_serialize( ow ) CLASS %s\n", cls), "   ")
	w("\n")
	prgUnserialize(w, tn, bl, fmt.Sprintf("METHOD __kvp_unserialize( rd ) CLASS %s\n", cls), "   ")
}

// hbAccess writes the access and the assign method of a field, and those of
// a text in the code page of the program when they are asked for.
func hbAccess(w func(string, ...any), tn names, fl *schema.Field, ansi bool) {
	v := "::__" + fl.Name
	canNil := fl.Optional || fl.Nullable
	member := func(name, get, set, note string) {
		if note != "" {
			note = "  // " + note
		}
		w("   ACCESS %s INLINE %s%s\n   ASSIGN %s( v ) INLINE %s := %s\n", name, get, note, name, v, set)
	}
	// x when cond holds, and if not NIL or, when the field cannot be, its empty value
	when := func(cond, x string) string {
		empty := "NIL"
		if !canNil {
			empty = hbEmpty(tn, fl)
		}
		return fmt.Sprintf("iif( %s , %s , %s )", cond, x, empty)
	}

	if fl.List {
		note := "array of numbers"
		switch fl.Type {
		case schema.Rec:
			note = "array of " + tn[fl.Record]
		case schema.Text:
			note = ""
		}
		member(fl.Name, v, "iif( HB_ISARRAY( v ) , v , {} )", note)
		if fl.Type == schema.Text && ansi {
			member(fl.Name+"_a", "KvpTextList( "+v+" , .f. )", "KvpTextList( v , .t. )", "returns a new array: AAdd() to ::"+fl.Name+", not to this one")
		}
		return
	}

	switch fl.Type {
	case schema.Text:
		member(fl.Name, v, when("HB_ISSTRING( v )", "v"), "")
		if ansi {
			get := "hb_UTF8ToStr( " + v + " )"
			if canNil {
				get = fmt.Sprintf("iif( %s == NIL , NIL , %s )", v, get)
			}
			member(fl.Name+"_a", get, when("HB_ISSTRING( v )", "hb_StrToUTF8( v )"), "")
		}
	case schema.Bin:
		member(fl.Name, v, when("HB_ISSTRING( v )", "v"), "")
	case schema.Msg:
		member(fl.Name, v, when("HB_ISSTRING( v )", "v"), "the bytes of a whole message")
	case schema.Int32, schema.Int64, schema.Float64:
		member(fl.Name, v, when("HB_ISNUMERIC( v )", "v"), "")
	case schema.TS:
		member(fl.Name, v, when("HB_ISNUMERIC( v )", "v"), "Unix seconds (UTC), 0: a null date")
	case schema.Bool:
		if canNil {
			member(fl.Name, v, "iif( v == NIL , NIL , HB_ISLOGICAL( v ) .and. v )", "")
		} else {
			member(fl.Name, v, "HB_ISLOGICAL( v ) .and. v", "")
		}
	case schema.DS:
		switch {
		case !canNil:
			member(fl.Name, v, `hb_defaultValue( KvpToDate( v ) , hb_SToD( "" ) )`, `a date, or a "YYYYMMDD" string`)
		case fl.Nullable: // an empty date is a value, not a null
			member(fl.Name, v, "KvpToDate( v )", `a date, or a "YYYYMMDD" string`)
		default:
			member(fl.Name, v, "KvpToDate( v , .t. )", `a date, or a "YYYYMMDD" string. An empty one is NIL`)
		}
	case schema.Rec:
		note := tn[fl.Record]
		if !canNil {
			note += ", never NIL because not optional"
		}
		member(fl.Name, v, when("HB_ISOBJECT( v )", "v"), note)
	}
}
