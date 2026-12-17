package gen

import (
	"fmt"

	"github.com/pablo-botella/kvpack/internal/schema"
)

// xbKeywords are the words the Xbase++ compiler refuses as the name of a
// member (VAR x, o:x, ::x): each was tried with the compiler.
var xbKeywords = map[string]bool{
	"announce": true, "begin": true, "case": true, "class": true, "declare": true, "do": true, "else": true,
	"elseif": true, "end": true, "endcase": true, "endclass": true, "enddo": true, "endif": true, "exit": true,
	"exported": true, "field": true, "for": true, "from": true, "function": true, "hidden": true, "if": true,
	"in": true, "local": true, "loop": true, "memvar": true, "method": true, "next": true, "nil": true,
	"otherwise": true, "parameters": true, "private": true, "procedure": true, "protected": true,
	"public": true, "readonly": true, "recover": true, "request": true, "return": true, "sequence": true,
	"shared": true, "static": true, "step": true, "to": true, "try": true, "using": true, "var": true,
	"while": true, "with": true,
}

// xbmRefused are the words the compiler takes as a variable of a class but
// not as a method: each was tried with it.
var xbmRefused = map[string]bool{"is": true, "iif": true}

// xbmReserved are the methods every object already answers, and those of the
// generated classes.
var xbmReserved = map[string]bool{
	"classname": true, "classobject": true, "isderivedfrom": true, "classdescribe": true,
	"new": true, "init": true, "self": true, "super": true, "initclass": true,
}

// xbmShared are the classes of ot4xb the generated code works with.
var xbmShared = []string{"TKvpWriter", "TKvpReader", "TKvpRequest", "TKvpResponse", "FILETIME64", "LARGE_INTEGER"}

// xbmEmptyMsg is the empty value of a msg: the header of a message of
// command 0 with no items.
const xbmEmptyMsg = `"KVP" + chr(2) + replicate( chr(0) , 20 )`

const (
	xbmLine = "      // ----------------------------\n"
	// every class declares it, even if it only returns Self: Xbase++ calls it
	// in the parent when a class inherits
	xbmInitClass = xbmLine + "      INLINE CLASS METHOD initClass()\n         return Self\n"
)

// Xbase generates the messages of a declaration as plain classes of
// Xbase++ over those of ot4xb: see prgClasses.
func Xbase(f *schema.File, prefix string, ansi bool) (files []PrgFile, missing []string, err error) {
	return prgClasses(f, prefix, &prgLang{
		lang: schema.Xbase, label: "Xbase++", crlf: true,
		shared: xbmShared, sharedBy: "ot4xb", include: "ot4xb.ch", ansi: ansi, ansiName: "ANSI",
		taken: func(bl *schema.Block, name string) bool {
			return xbKeywords[name] || xbmRefused[name] || xbmReserved[name]
		},
		call: xbmCall, block: xbmBlock,
	})
}

// xbmCall writes the class of a command: its number, its name and the objects
// of its request and its response.
func xbmCall(w func(string, ...any), f *schema.File, b *schema.Block, c prgNames) {
	w("// command %s = %d\n%s", b.Name, b.Number, prgRule)
	w("CLASS %s\n   EXPORTED:\n", c.call)
	w("      PROPERTY  n_command IS CONSTANT  %d\n", b.Number)
	w("      PROPERTY  c_command IS CONSTANT  \"%s\"\n", b.Name)
	if f.ServiceID != 0 {
		w("      PROPERTY  n_service IS CONSTANT  %d\n", f.ServiceID)
	}
	if c.reply != nil {
		w("      VAR req , res\n")
	} else {
		w("      VAR req , res  // res has no fields: the command declares no reply\n")
	}
	w("%s", xbmInitClass)
	w("%s      INLINE METHOD init()\n         ::req := %s():new()\n", xbmLine, c.req)
	if c.reply != nil {
		w("         ::res := %s():new()\n", c.res)
	} else {
		w("         ::res := TKvpResponse():new( %s )\n", prgNew(f, b))
	}
	w("         return Self\nENDCLASS\n")
}

// xbmEmpty is the empty value of the type of a field.
func xbmEmpty(tn names, fl *schema.Field) string {
	switch fl.Type {
	case schema.Int32, schema.Float64:
		return "0"
	case schema.Int64:
		return "LARGE_INTEGER():new()"
	case schema.TS:
		return "FILETIME64():new()"
	case schema.Msg:
		return xbmEmptyMsg
	case schema.Bool:
		return ".f."
	case schema.DS:
		return `stod("")`
	case schema.Rec:
		return tn[fl.Record] + "():new()"
	}
	return `""`
}

// xbmBlock writes the class of a request, a response or a record.
func xbmBlock(w func(string, ...any), f *schema.File, tn names, bl *schema.Block, cls string, ansi bool) {
	width, vars := prgVars(bl)

	parent := prgParent(bl)
	if parent != "" {
		w("CLASS %s FROM %s\n", cls, parent)
	} else {
		w("CLASS %s\n", cls)
	}
	w("   EXPORTED:\n") // the variables too, to reach them from C
	for i, fl := range bl.Fields {
		w("      VAR __%-*s    %s\n", width, fl.Name, vars[i])
	}
	if bl.Kind == schema.Record {
		w("      PROPERTY  n_record IS CONSTANT  %d\n", bl.Number)
	}

	w("%s", xbmInitClass)
	// what is not optional starts with the empty value of its type, so that a
	// new object writes the same as in the other languages
	w("%s      INLINE METHOD init()\n", xbmLine)
	if parent != "" {
		w("         ::%s:init( %s )\n", parent, prgNew(f, bl))
	}
	for _, fl := range bl.Fields {
		v := xbmEmpty(tn, fl)
		if fl.List {
			v = "{}"
		} else if fl.Optional {
			v = "NIL"
		}
		w("         ::__%-*s := %s\n", width, fl.Name, v)
	}
	w("         return Self\n")

	for _, fl := range bl.Fields {
		w("%s", xbmLine)
		xbmAccess(w, tn, fl, ansi)
	}

	w("%s", xbmLine)
	prgSerialize(w, bl, "      INLINE METHOD __kvp_serialize( ow )\n", "         ")
	w("%s", xbmLine)
	prgUnserialize(w, tn, bl, "      INLINE METHOD __kvp_unserialize( rd )\n", "         ")
	w("ENDCLASS\n")
}

// xbmAccess writes the access and assign method of a field, and the one in
// ANSI of a text when it is asked for.
func xbmAccess(w func(string, ...any), tn names, fl *schema.Field, ansi bool) {
	v := "::__" + fl.Name
	method := func(name, note, set, get string) {
		if note != "" {
			note = "  // " + note
		}
		w("      INLINE ACCESS ASSIGN METHOD %s(v)%s\n         if pcount() > 0\n%s            return NIL\n         end\n         return %s\n", name, note, set, get)
	}
	assign := func(x string) string { return fmt.Sprintf("            %s := %s\n", v, x) }
	canNil := fl.Optional || fl.Nullable
	// x, or NIL when the field can be NIL and cond does not hold
	orNil := func(cond, x, empty string) string {
		if canNil {
			empty = "NIL"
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
		method(fl.Name, note, assign(`iif( valtype(v) == "A" , v , {} )`), v)
		if fl.Type == schema.Text && ansi {
			w("      INLINE ACCESS ASSIGN METHOD %s_a(v)  // returns a new array: AAdd() to ::%s, not to this one\n", fl.Name, fl.Name)
			w("         local aa := {}\n         if pcount() > 0\n            if valtype(v) == \"A\"\n")
			w("               aeval( v , {|c| aadd( aa , _mb2mb(__vstr(c,\"\"),0,65001) ) } )\n            end\n")
			w("            %s := aa\n            return NIL\n         end\n", v)
			w("         aeval( %s , {|c| aadd( aa , _mb2mb(__vstr(c,\"\"),65001,0) ) } )\n         return aa\n", v)
		}
		return
	}

	switch fl.Type {
	case schema.Text:
		if canNil {
			method(fl.Name, "", "            "+v+" := __vstr(v)  // NIL when not a string\n", v)
			if ansi {
				method(fl.Name+"_a", "", assign("iif( __vstr(v) == NIL , NIL , _mb2mb(v,0,65001) )"), fmt.Sprintf("iif( %s == NIL , NIL , _mb2mb(%s,65001,0) )", v, v))
			}
		} else {
			method(fl.Name, "", assign(`__vstr(v,"")`), v)
			if ansi {
				method(fl.Name+"_a", "", assign(`_mb2mb(__vstr(v,""),0,65001)`), fmt.Sprintf("_mb2mb(%s,65001,0)", v))
			}
		}
	case schema.Bin, schema.Msg:
		note := ""
		if fl.Type == schema.Msg {
			note = "the bytes of a whole message"
		}
		if canNil {
			method(fl.Name, note, "            "+v+" := __vstr(v)  // NIL when not a string\n", v)
		} else {
			method(fl.Name, note, assign("__vstr(v,"+xbmEmpty(tn, fl)+")"), v)
		}
	case schema.Int32, schema.Float64:
		if canNil {
			method(fl.Name, "", "            "+v+" := __vnum(v)  // NIL when not a number\n", v)
		} else {
			method(fl.Name, "", assign("__vnum(v,0)"), v)
		}
	case schema.Bool:
		if canNil {
			method(fl.Name, "", assign("iif( v == NIL , NIL , lAnd(v) )"), v)
		} else {
			method(fl.Name, "", assign("lAnd(v)"), v)
		}
	case schema.Int64:
		x := "LARGE_INTEGER():New64(v)"
		if canNil {
			x = "iif( v == NIL , NIL , " + x + " )"
		}
		method(fl.Name, "LARGE_INTEGER. It takes an object, a number, {low,high} or 8 bytes", assign(x), v)
	case schema.TS:
		set := "FILETIME64():new():SetValue(v)"
		switch {
		case !canNil:
			method(fl.Name, "NIL: a null date, 0: now (UTC), see FILETIME64:SetValue()", assign(set), v)
		case fl.Nullable: // an empty date is a value, not a null
			method(fl.Name, "NIL: null, 0: now (UTC), see FILETIME64:SetValue()", assign("iif( v == NIL , NIL , "+set+" )"), v)
		default:
			method(fl.Name, "NIL: not set, 0: now (UTC), see FILETIME64:SetValue()",
				fmt.Sprintf("            if v == NIL .or. ( valtype(v) $ \"CD\" .and. empty(v) )\n               %s := NIL\n            else\n               %s := %s\n            end\n", v, v, set), v)
		}
	case schema.DS:
		conv := "            if __vstr(v) != NIL\n               v := stod(v)\n            end\n"
		if fl.Optional && !fl.Nullable {
			method(fl.Name, `a date, or a "YYYYMMDD" string. An empty one is NIL`, conv+assign(`iif( valtype(v) == "D" .and. !empty(v) , v , NIL )`), v)
		} else {
			method(fl.Name, `a date, or a "YYYYMMDD" string`, conv+assign(orNil(`valtype(v) == "D"`, "v", `stod("")`)), v)
		}
	case schema.Rec:
		note := tn[fl.Record]
		if !canNil {
			note += ", never NIL because not optional"
		}
		method(fl.Name, note, assign(orNil(`valtype(v) == "O"`, "v", tn[fl.Record]+"():new()")), v)
	}
}
