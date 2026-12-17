package kvpack

import (
	"encoding/binary"
	"fmt"
	"math"
	"time"
)

// Tuples are for data whose shape is only known when the message is built
// (the rows of a query, say): a structure declared on the fly and then
// repeated. Under one key travel a TupDef item, the definition, and right
// after it zero or more Tup items, one per tuple, each holding only values
// in the order of the definition.
//
// On the wire:
//
//	TupDef value:  nfields uint32 | reserved uint32 (0), then per field
//	               type uint16 | name size uint16 | meta size uint32 | name | meta
//	Tup value:     per field of the definition, in order, an item
//	               key uint16 | type uint16 | size uint32 | value
//
// Name, meta and value are each followed by zeros up to a multiple of 8.
// The key of a field in a tuple is its position in the definition, from 1.
// The name is UTF-8, of up to 65535 bytes. The meta is the application's: raw bytes carried as
// they are and never looked at. A field takes any value type (Int32 to
// Date); a tuple holds no tuples. In a tuple each value says its type
// again: the one the definition declares for the field, or Null (size 0)
// when the field is null.
//
// The order is strict and a decoder enforces it: a key has at most one
// TupDef, a Tup comes right after its TupDef or after another Tup of the
// same key, and every tuple carries exactly the fields of the definition,
// each of its type and the size that type demands, or null.

// TupleField is one field of a tuple definition.
type TupleField struct {
	Name string
	Type Type
	Meta []byte // the application's, opaque; may be empty
}

// TupleDef is the definition of the tuples that follow it under its key.
type TupleDef struct {
	Fields []TupleField
}

// TupleSet is a definition with its tuples, as [Message.AddTupleSet] writes
// them and [Message.TupleSet] reads them. A row holds one value per field,
// of the Go type of the field's type: int32, int64, time.Time (Time and
// Date), string, []byte, *Message, bool, float64, or nil for a null.
type TupleSet struct {
	Def  *TupleDef
	Rows [][]any
}

// tupleField reports whether a tuple field may be of type t: the value
// types, not Null (any field can be null) nor tuples themselves.
func (t Type) tupleField() bool {
	return t >= Int32 && t <= Date
}

// NewTupleDef starts an empty definition.
func NewTupleDef() *TupleDef {
	return &TupleDef{}
}

// Field appends a field with no meta. It panics on a definition a decoder
// would refuse: an empty or repeated name, a type a field cannot have.
func (d *TupleDef) Field(name string, t Type) *TupleDef {
	return d.FieldMeta(name, t, nil)
}

// FieldMeta appends a field with its meta, kept by reference.
func (d *TupleDef) FieldMeta(name string, t Type, meta []byte) *TupleDef {
	if err := d.checkField(name, t); err != nil {
		panic("kvpack: " + err.Error())
	}
	d.Fields = append(d.Fields, TupleField{Name: name, Type: t, Meta: meta})
	return d
}

func (d *TupleDef) checkField(name string, t Type) error {
	if name == "" {
		return fmt.Errorf("tuple field %d has no name", len(d.Fields)+1)
	}
	if len(name) > math.MaxUint16 {
		return fmt.Errorf("the name of tuple field %d has %d bytes, more than %d", len(d.Fields)+1, len(name), math.MaxUint16)
	}
	if len(d.Fields) >= math.MaxUint16 {
		return fmt.Errorf("a tuple has at most %d fields", math.MaxUint16)
	}
	if !t.tupleField() {
		return fmt.Errorf("tuple field %s cannot be of type %s", name, t)
	}
	for i := range d.Fields {
		if d.Fields[i].Name == name {
			return fmt.Errorf("tuple field %s is repeated", name)
		}
	}
	return nil
}

const (
	tupleDefSize   = 8 // field count and reserved, before the fields of a definition
	tupleFieldSize = 8 // type and sizes of name and meta, before the name of a field
)

// Encode returns the definition as the bytes of a TupDef value.
func (d *TupleDef) Encode() []byte {
	n := tupleDefSize
	for i := range d.Fields {
		n += tupleFieldSize + pad(len(d.Fields[i].Name)) + pad(len(d.Fields[i].Meta))
	}
	b := make([]byte, n) // zeros: the padding is what is left unwritten
	binary.LittleEndian.PutUint32(b, uint32(len(d.Fields)))
	p := tupleDefSize
	for i := range d.Fields {
		f := &d.Fields[i]
		binary.LittleEndian.PutUint16(b[p:], uint16(f.Type))
		binary.LittleEndian.PutUint16(b[p+2:], uint16(len(f.Name)))
		binary.LittleEndian.PutUint32(b[p+4:], uint32(len(f.Meta)))
		p += tupleFieldSize
		copy(b[p:], f.Name)
		p += pad(len(f.Name))
		copy(b[p:], f.Meta)
		p += pad(len(f.Meta))
	}
	return b
}

// DecodeTupleDef parses the bytes of a TupDef value, checking what Decode
// checks: the field count, every size, the padding, the types, and that
// names are neither empty nor repeated. Metas alias b.
func DecodeTupleDef(b []byte) (*TupleDef, error) {
	if len(b) < tupleDefSize || binary.LittleEndian.Uint32(b[4:]) != 0 {
		return nil, ErrFormat
	}
	count := binary.LittleEndian.Uint32(b)
	p := tupleDefSize
	if uint64(count)*(tupleFieldSize+Align) > uint64(len(b)-p) { // a name is never empty
		return nil, ErrFormat
	}
	d := &TupleDef{Fields: make([]TupleField, 0, count)}
	for i := uint32(0); i < count; i++ {
		if len(b)-p < tupleFieldSize {
			return nil, ErrFormat
		}
		t := Type(binary.LittleEndian.Uint16(b[p:]))
		nameSize := uint32(binary.LittleEndian.Uint16(b[p+2:]))
		metaSize := binary.LittleEndian.Uint32(b[p+4:])
		p += tupleFieldSize
		name, n, ok := padded(b[p:], nameSize)
		if !ok {
			return nil, ErrFormat
		}
		p += n
		meta, n, ok := padded(b[p:], metaSize)
		p += n
		if !ok || d.checkField(string(name), t) != nil {
			return nil, ErrFormat
		}
		if len(meta) == 0 {
			meta = nil // as a definition built with Field has it
		}
		d.Fields = append(d.Fields, TupleField{Name: string(name), Type: t, Meta: meta})
	}
	if p != len(b) {
		return nil, ErrFormat
	}
	return d, nil
}

// EncodeRow returns one tuple as the bytes of a Tup value: values holds
// one value per field, in order, of the Go type of the field's type (an int
// is also taken for Int32, when it fits, and for Int64), or nil for null.
func (d *TupleDef) EncodeRow(values ...any) ([]byte, error) {
	if len(values) != len(d.Fields) {
		return nil, fmt.Errorf("kvpack: tuple of %d values for %d fields", len(values), len(d.Fields))
	}
	items := make([]Item, len(values))
	for i, v := range values {
		f := &d.Fields[i]
		items[i] = Item{Key: uint16(i + 1), Type: Null}
		if v == nil {
			continue
		}
		val, ok := fieldValue(f.Type, v)
		if !ok {
			return nil, fmt.Errorf("kvpack: tuple field %s (%s) cannot take a %T", f.Name, f.Type, v)
		}
		items[i].Type, items[i].Value = f.Type, val
	}
	b := make([]byte, itemsSize(items))
	putItems(b, items)
	return b, nil
}

// fieldValue encodes v as a value of type t; ok is false when v is not of
// a Go type that t takes.
func fieldValue(t Type, v any) (val []byte, ok bool) {
	switch t {
	case Int32:
		switch x := v.(type) {
		case int32:
			return int32Value(x), true
		case int:
			if x >= math.MinInt32 && x <= math.MaxInt32 {
				return int32Value(int32(x)), true
			}
		}
	case Int64:
		switch x := v.(type) {
		case int64:
			return int64Value(x), true
		case int:
			return int64Value(int64(x)), true
		case int32:
			return int64Value(int64(x)), true
		}
	case Time:
		if x, ok := v.(time.Time); ok {
			return timeValue(x), true
		}
	case Text:
		if x, ok := v.(string); ok {
			return []byte(x), true
		}
	case Bin:
		if x, ok := v.([]byte); ok {
			return x, true
		}
	case Msg:
		if x, ok := v.(*Message); ok && x != nil {
			b := x.Encode()
			return b, !deeper(b, MaxDepth-1)
		}
	case Bool:
		if x, ok := v.(bool); ok {
			return boolValue(x), true
		}
	case Float64:
		if x, ok := v.(float64); ok {
			return float64Value(x), true
		}
	case Date:
		if x, ok := v.(time.Time); ok {
			return dateValue(x), true
		}
	}
	return nil, false
}

// DecodeRow parses the bytes of a Tup value against the definition and
// returns its values, nil for a null field. Bin values alias b.
func (d *TupleDef) DecodeRow(b []byte) ([]any, error) { return d.decodeRow(b, 1) }

// decodeRow is DecodeRow for a tuple of a message that lies depth-1 messages
// inside another.
func (d *TupleDef) decodeRow(b []byte, depth int) ([]any, error) {
	row := make([]any, len(d.Fields))
	p := 0
	for i := range d.Fields {
		if len(b)-p < ItemSize || binary.LittleEndian.Uint16(b[p:]) != uint16(i+1) {
			return nil, ErrFormat
		}
		t := Type(binary.LittleEndian.Uint16(b[p+2:]))
		size := binary.LittleEndian.Uint32(b[p+4:])
		p += ItemSize
		if t == Null {
			if size != 0 {
				return nil, ErrFormat
			}
			continue
		}
		value, n, ok := padded(b[p:], size)
		if !ok || t != d.Fields[i].Type {
			return nil, ErrFormat
		}
		it := Item{Type: t, Value: value}
		p += n
		if n := it.Type.fixedSize(); n >= 0 && int(size) != n {
			return nil, ErrFormat
		}
		if !it.Type.validValue(it.Value) {
			return nil, ErrFormat
		}
		if it.Type == Msg {
			m, err := decode(it.Value, depth+1)
			if err != nil {
				return nil, ErrFormat
			}
			row[i] = m
			continue
		}
		row[i] = it.Any()
	}
	if p != len(b) {
		return nil, ErrFormat
	}
	return row, nil
}

// NewTupleSet starts a set of tuples of the given definition.
func NewTupleSet(def *TupleDef) *TupleSet {
	return &TupleSet{Def: def}
}

// Add appends one tuple: one value per field of the definition, in order,
// as [TupleDef.EncodeRow] takes them. It fails, adding nothing, when the
// values do not fit the definition.
func (ts *TupleSet) Add(values ...any) error {
	if _, err := ts.Def.EncodeRow(values...); err != nil {
		return err
	}
	ts.Rows = append(ts.Rows, values)
	return nil
}

// AddTupleSet appends the definition (a TupDef item) and then one Tup item
// per row, all under key. It panics when a row does not fit the
// definition, which [TupleSet.Add] never lets in.
func (m *Message) AddTupleSet(key uint16, ts *TupleSet) *Message {
	m.Add(key, TupDef, ts.Def.Encode())
	for _, row := range ts.Rows {
		b, err := ts.Def.EncodeRow(row...)
		if err != nil {
			panic(err.Error())
		}
		m.Add(key, Tup, b)
	}
	return m
}

// TupleSet returns the definition under key with the tuples that follow it;
// ok is false when key holds no TupDef (or, in a message not built by
// Decode, when what follows does not fit it).
func (m *Message) TupleSet(key uint16) (ts *TupleSet, ok bool) {
	for i := range m.Items {
		if m.Items[i].Key != key || m.Items[i].Type != TupDef {
			continue
		}
		def, ok := m.Items[i].TupleDef()
		if !ok {
			return nil, false
		}
		ts = &TupleSet{Def: def}
		for _, it := range m.Items[i+1:] {
			if it.Key != key || it.Type != Tup {
				break
			}
			row, err := def.DecodeRow(it.Value)
			if err != nil {
				return nil, false
			}
			ts.Rows = append(ts.Rows, row)
		}
		return ts, true
	}
	return nil, false
}

// TupleDef returns the value decoded as a tuple definition when the item
// is a TupDef.
func (it *Item) TupleDef() (*TupleDef, bool) {
	if it == nil || it.Type != TupDef {
		return nil, false
	}
	d, err := DecodeTupleDef(it.Value)
	return d, err == nil
}
