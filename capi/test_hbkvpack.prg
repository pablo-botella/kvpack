/*
 * test_hbkvpack.prg — exercises the Harbour wrapper: the canonical message
 * shared with the Go and C tests (same bytes), lists, nested messages,
 * error replies, rejections and handles left to the garbage collector.
 *   hbmk2 test_hbkvpack.hbp
 * Exit code 0 when all good; each failure prints its line.
 */
#include "hbclass.ch"
#include "kvpack.ch"

STATIC s_nFail := 0

#xcommand CHECK <expr> => IF !( <expr> ) ; s_nFail++ ; ? "FAIL line", ProcLine(), <"expr"> ; ENDIF

// command 7, int32 -2, int64 1234567890123, ts 1700000000, text "héllo", bin 00 ff 10, keys 1..5
#define CANONICAL_HEX "4b56500207000000050000005000000079ef4d43000000000100010004000000feffffff000000000200020008000000cb04fb711f010000030003000800000000f1536500000000040004000600000068c3a96c6c6f0000050005000300000000ff100000000000"

// command 8, bool true, bool false, float64 1.5, ds "20261111", null ds (8 spaces), keys 1..5
#define CANONICAL2_HEX "4b5650020800000005000000500000004e3187f10000000001000700010000000100000000000000020007000100000000000000000000000300080008000000000000000000f83f0400090008000000323032363131313105000900080000002020202020202020"

// command 9, int32 7, null, an empty text, keys 1..3
#define CANONICAL3_HEX "4b56500209000000030000002000000001caf6a3000000000100010004000000070000000000000002000a00000000000300040000000000"

// command 10: under key 1 a definition (id int32, name text with meta "len=40", born ds) and the
// tuples 1, "Ana", 1980-01-15 and 2, "Luis", null; under key 2 a definition (n int64) with no tuples
#define CANONICAL4_HEX ;
   "4b5650020a00000004000000d0000000f6a0c61f0000000001000b00400000000300000000000000010002000000000069" + ;
   "6400000000000004000400060000006e616d65000000006c656e3d343000000900040000000000626f726e000000000100" + ;
   "0c0030000000010001000400000001000000000000000200040003000000416e6100000000000300090008000000313938" + ;
   "303031313501000c00280000000100010004000000020000000000000002000400040000004c7569730000000003000a00" + ;
   "0000000002000b0018000000010000000000000002000100000000006e00000000000000"

PROCEDURE Main()
   TestWriteCanonical()
   TestReadCanonical()
   TestCanonical2()
   TestCanonical3()
   TestCanonical4()
   TestClasses()
   TestTupleOrder()
   TestListsAndNested()
   TestErrorsAndRejects()
   TestGarbage()
   IF s_nFail > 0
      ? s_nFail, "failure(s)"
      ErrorLevel( 1 )
   ELSE
      ? "kvpack Harbour: all good"
   ENDIF
   ?
   RETURN

STATIC PROCEDURE TestCanonical2()
   LOCAL hMsg := KvpNew( 8 ), hIn, nErr

   KvpAddBool( hMsg, 1, .T. )
   KvpAddBool( hMsg, 2, .F. )
   KvpAddFloat64( hMsg, 3, 1.5 )
   KvpAddDs( hMsg, 4, hb_SToD( "20261111" ) )
   KvpAddDs( hMsg, 5, hb_SToD( "" ) )
   CHECK Lower( hb_StrToHex( KvpEncode( hMsg ) ) ) == CANONICAL2_HEX

   hIn := KvpParse( hb_HexToStr( CANONICAL2_HEX ), @nErr )
   CHECK hIn != NIL .AND. nErr == KVP_OK
   CHECK KvpGet( hIn, 1 ) == .T.
   CHECK KvpGet( hIn, 2 ) == .F.
   CHECK KvpGet( hIn, 3 ) == 1.5
   CHECK DToS( KvpGet( hIn, 4 ) ) == "20261111"
   CHECK Empty( KvpGet( hIn, 5 ) ) .AND. ValType( KvpGet( hIn, 5 ) ) == "D"
   CHECK KvpType( hIn, 4 ) == KVP_DS
   RETURN

STATIC PROCEDURE TestCanonical3()
   LOCAL hMsg := KvpNew( 9 ), hIn, nErr, aItem, aAll

   KvpAddInt32( hMsg, 1, 7 )
   KvpAddNull( hMsg, 2 )
   KvpAddText( hMsg, 3, "" )
   CHECK Lower( hb_StrToHex( KvpEncode( hMsg ) ) ) == CANONICAL3_HEX

   hIn := KvpParse( hb_HexToStr( CANONICAL3_HEX ), @nErr )
   CHECK hIn != NIL .AND. nErr == KVP_OK
   CHECK KvpIsNull( hIn, 2 )
   CHECK ! KvpIsNull( hIn, 1 ) .AND. ! KvpIsNull( hIn, 3 )
   CHECK ! KvpIsNull( hIn, 9 )                 // absent is not null
   CHECK KvpGet( hIn, 2 ) == NIL
   CHECK KvpType( hIn, 2 ) == KVP_NULL .AND. KvpType( hIn, 9 ) == 0
   CHECK KvpGet( hIn, 3 ) == ""
   aItem := KvpItem( hIn, 2 )
   CHECK aItem[ KVP_ITEM_KEY ] == 2 .AND. aItem[ KVP_ITEM_TYPE ] == KVP_NULL .AND. aItem[ KVP_ITEM_VALUE ] == NIL
   aAll := KvpGetAll( hIn, 2 )
   CHECK Len( aAll ) == 1 .AND. aAll[ 1 ] == NIL
   CHECK KvpTypeStr( KVP_NULL ) == "null"
   RETURN

STATIC PROCEDURE TestCanonical4()
   LOCAL hMsg := KvpNew( 10 ), hIn, nErr, aDef, aRows, aAll

   KvpAddTupleDef( hMsg, 1, { { "id", KVP_INT32 }, { "name", KVP_TEXT, "len=40" }, { "born", KVP_DS } } )
   KvpAddTuple( hMsg, 1, { 1, "Ana", hb_SToD( "19800115" ) } )
   KvpAddTuple( hMsg, 1, { 2, "Luis", NIL } )
   KvpAddTupleDef( hMsg, 2, { { "n", KVP_INT64 } } )
   CHECK Lower( hb_StrToHex( KvpEncode( hMsg ) ) ) == CANONICAL4_HEX

   hIn := KvpParse( hb_HexToStr( CANONICAL4_HEX ), @nErr )
   CHECK hIn != NIL .AND. nErr == KVP_OK
   IF hIn == NIL
      RETURN
   ENDIF
   aDef := KvpTupleDef( hIn, 1 )
   CHECK Len( aDef ) == 3
   CHECK aDef[ 1 ][ KVP_FIELD_NAME ] == "id" .AND. aDef[ 1 ][ KVP_FIELD_TYPE ] == KVP_INT32 .AND. aDef[ 1 ][ KVP_FIELD_META ] == ""
   CHECK aDef[ 2 ][ KVP_FIELD_NAME ] == "name" .AND. aDef[ 2 ][ KVP_FIELD_TYPE ] == KVP_TEXT .AND. aDef[ 2 ][ KVP_FIELD_META ] == "len=40"
   CHECK aDef[ 3 ][ KVP_FIELD_NAME ] == "born" .AND. aDef[ 3 ][ KVP_FIELD_TYPE ] == KVP_DS

   aRows := KvpTuples( hIn, 1 )
   CHECK Len( aRows ) == 2
   CHECK aRows[ 1 ][ 1 ] == 1 .AND. aRows[ 1 ][ 2 ] == "Ana" .AND. DToS( aRows[ 1 ][ 3 ] ) == "19800115"
   CHECK aRows[ 2 ][ 1 ] == 2 .AND. aRows[ 2 ][ 2 ] == "Luis" .AND. aRows[ 2 ][ 3 ] == NIL

   // the definition with no tuples, and a key with no definition
   CHECK Len( KvpTupleDef( hIn, 2 ) ) == 1 .AND. Len( KvpTuples( hIn, 2 ) ) == 0
   CHECK KvpTupleDef( hIn, 9 ) == NIL .AND. KvpTuples( hIn, 9 ) == NIL

   // the generic readers see the definition and then its tuples
   CHECK KvpType( hIn, 1 ) == KVP_TUPLEDEF
   CHECK Len( KvpGet( hIn, 1 ) ) == 3 .AND. KvpGet( hIn, 1 )[ 2 ][ KVP_FIELD_NAME ] == "name"
   CHECK KvpGet( hIn, 1, 3 )[ 2 ] == "Luis"
   aAll := KvpGetAll( hIn, 1 )
   CHECK Len( aAll ) == 3 .AND. aAll[ 2 ][ 2 ] == "Ana"
   CHECK KvpItem( hIn, 2 )[ KVP_ITEM_TYPE ] == KVP_TUPLE .AND. KvpItem( hIn, 2 )[ KVP_ITEM_VALUE ][ 1 ] == 1
   CHECK KvpTypeStr( KVP_TUPLEDEF ) == "tupledef" .AND. KvpTypeStr( KVP_TUPLE ) == "tuple"
   RETURN

/* The classes of kvpclass.prg, by hand: the generated code and its test
 * (test/kvpgen/hb) are over them. */
STATIC PROCEDURE TestClasses()
   LOCAL ow := TKvpWriter():new( 5, 16 ), rd, cMsg, cIn := KvpEncode( KvpNew( 9 ) ), oBox := TestBox():New(), oOut

   CHECK ow:put_int32( 1, -5 ) .AND. ow:put_int64( 2, 1234567890123 ) .AND. ow:put_ts( 3, 1700000000 )
   CHECK ow:put_text( 4, "x" ) .AND. ow:put_text( 5, NIL ) .AND. ow:put_bin( 6, Chr( 0 ) ) .AND. ow:put_bool( 7, .T. )
   CHECK ow:put_float64( 8, 1.5 ) .AND. ow:put_ds( 9, "20261216" ) .AND. ow:put_ds( 10, hb_SToD( "" ) ) .AND. ow:put_null( 11 )
   CHECK ow:put_msg( 12, cIn ) .AND. ow:put_text_list( 13, { "a", "b" } ) .AND. ow:put_text_list( 14, NIL )
   oBox:n := 42
   CHECK ow:put_record( 15, 77, oBox ) .AND. ow:put_record( 15, 77, oBox )
   cMsg := ow:get_message()
   CHECK ow:nError == KVP_OK .AND. HB_ISSTRING( cMsg )
   ow:destroy()
   CHECK ow:nError == KVP_E_ARGUMENT .AND. ow:get_message() == NIL .AND. ! ow:put_int32( 1, 1 )
   CHECK ow:destroy() == NIL

   rd := TKvpReader():new( cMsg )
   CHECK rd:nError == KVP_OK .AND. rd:n_command == 5 .AND. rd:n_service == 16 .AND. rd:c_reply_error == NIL
   CHECK rd:get_int32( 1 ) == -5 .AND. rd:get_int64( 2 ) == 1234567890123 .AND. rd:get_ts( 3 ) == 1700000000
   CHECK rd:get_text( 4 ) == "x" .AND. rd:get_text( 5 ) == "" .AND. rd:get_bin( 6 ) == Chr( 0 ) .AND. rd:get_bool( 7 )
   CHECK rd:get_float64( 8 ) == 1.5 .AND. rd:get_ds( 9 ) == hb_SToD( "20261216" ) .AND. Empty( rd:get_ds( 10 ) )
   CHECK rd:is_null( 11 ) .AND. ! rd:is_null( 1 ) .AND. rd:get_msg( 12 ) == cIn
   CHECK Len( rd:get_text_list( 13 ) ) == 2 .AND. Len( rd:get_text_list( 14 ) ) == 0 .AND. Len( rd:get_int32_list( 13 ) ) == 0
   CHECK rd:get_record( 15, TestBox():New() ):n == 42
   CHECK Len( rd:get_record_list( 15, {|| TestBox():New() } ) ) == 2 .AND. rd:nError == KVP_OK
   CHECK rd:get_int32( 99, .T. ) == NIL .AND. rd:get_record( 99, oBox, .T. ) == NIL .AND. rd:nError == KVP_OK
   CHECK rd:get_text( 1 ) == "" .AND. rd:nError == KVP_E_MISSING         // of another type
   rd:fail( KVP_E_FORMAT )
   CHECK rd:nError == KVP_E_MISSING                                      // the first one stays
   rd:destroy()
   CHECK rd:n_command == NIL .AND. rd:get_int32( 1, .T. ) == NIL .AND. rd:destroy() == NIL
   CHECK TKvpReader():new( "junk" ):nError == KVP_E_TRUNCATED .AND. TKvpReader():new( NIL ):nError == KVP_E_ARGUMENT

   // what is not of the type of its method
   ow := TKvpWriter():new( 1 )
   CHECK ! ow:put_int32( 1, "1" ) .AND. ow:nError == KVP_E_TYPE .AND. ! ow:put_int32( 1, 1 ) .AND. ow:get_message() == NIL
   ow := TKvpWriter():new( 1 )
   CHECK ! ow:put_msg( 1, "junk" ) .AND. ow:nError == KVP_E_TRUNCATED
   ow := TKvpWriter():new( 1 )
   CHECK ! ow:put_record( 1, 77, NIL ) .AND. ow:nError == KVP_E_TYPE
   ow := TKvpWriter():new( 1 )
   CHECK ! ow:put_text_list( 1, { 5 } ) .AND. ow:nError == KVP_E_TYPE

   // a request with no fields, and the error of a response
   CHECK TKvpRequest():new( 3 ):set_message( TKvpRequest():new( 3 ):get_message() ) == KVP_OK
   oOut := TKvpResponse():new( 3, 16 )
   oOut:cError := "no"
   cMsg := oOut:get_message()
   oOut := TKvpResponse():new( 3 )
   CHECK oOut:set_message( cMsg ) == KVP_E_REPLY .AND. oOut:nError == KVP_E_REPLY .AND. oOut:cError == "no" .AND. oOut:cError_a == "no"
   CHECK KvpService( cMsg ) == 16 .AND. KvpService( KvpSetService( cMsg, 0 ) ) == 0

   // the functions under them: one type alone, and the bytes of what was read
   CHECK Len( KvpGetAll( KvpParse( cMsg ), 0, KVP_TEXT ) ) == 1 .AND. Len( KvpGetAll( KvpParse( cMsg ), 0, KVP_BIN ) ) == 0
   CHECK KvpEncode( KvpParse( cMsg ) ) == cMsg
   RETURN

CREATE CLASS TestBox
   VAR n INIT 0
   METHOD __kvp_serialize( ow )
   METHOD __kvp_unserialize( rd )
ENDCLASS

METHOD __kvp_serialize( ow ) CLASS TestBox
   ow:put_int32( 1, ::n )
   RETURN ow:nError

METHOD __kvp_unserialize( rd ) CLASS TestBox
   ::n := rd:get_int32( 1 )
   RETURN rd:nError

STATIC FUNCTION Raises( bCode )
   LOCAL lRaised := .F.

   BEGIN SEQUENCE WITH {| oErr | Break( oErr ) }
      Eval( bCode )
   RECOVER
      lRaised := .T.
   END SEQUENCE
   RETURN lRaised

STATIC PROCEDURE TestTupleOrder()
   LOCAL hMsg, hIn, aRows, aDef := { { "n", KVP_INT32 }, { "s", KVP_TEXT } }

   // every field type, and nulls
   hMsg := KvpNew( 1 )
   KvpAddTupleDef( hMsg, 7, { { "a", KVP_INT32 }, { "b", KVP_INT64 }, { "c", KVP_TS }, { "d", KVP_TEXT }, { "e", KVP_BIN }, ;
                              { "f", KVP_MSG }, { "g", KVP_BOOL }, { "h", KVP_FLOAT64 }, { "i", KVP_DS } } )
   KvpAddTuple( hMsg, 7, { -2, 1234567890123, 1700000000, "", Chr( 0 ) + Chr( 255 ), MakeRow( 3, "x" ), .T., 1.5, hb_SToD( "20261111" ) } )
   KvpAddTuple( hMsg, 7, { NIL, NIL, NIL, NIL, NIL, NIL, NIL, NIL, NIL } )
   hIn := KvpParse( KvpEncode( hMsg ) )
   CHECK hIn != NIL
   aRows := KvpTuples( hIn, 7 )
   CHECK Len( aRows ) == 2
   CHECK aRows[ 1 ][ 1 ] == -2 .AND. aRows[ 1 ][ 2 ] == 1234567890123 .AND. aRows[ 1 ][ 3 ] == 1700000000
   CHECK aRows[ 1 ][ 4 ] == "" .AND. aRows[ 1 ][ 5 ] == Chr( 0 ) + Chr( 255 )
   CHECK KvpCommand( aRows[ 1 ][ 6 ] ) == 100 .AND. KvpGet( aRows[ 1 ][ 6 ], 1 ) == 3
   CHECK aRows[ 1 ][ 7 ] == .T. .AND. aRows[ 1 ][ 8 ] == 1.5 .AND. DToS( aRows[ 1 ][ 9 ] ) == "20261111"
   CHECK AScan( aRows[ 2 ], {| x | x != NIL } ) == 0

   // the writer holds tuples to their order
   hMsg := KvpNew( 1 )
   CHECK Raises( {|| KvpAddTuple( hMsg, 1, { 1, "a" } ) } )                 // no definition
   KvpAddTupleDef( hMsg, 1, aDef )
   CHECK Raises( {|| KvpAddTupleDef( hMsg, 1, aDef ) } )                    // a second definition
   CHECK Raises( {|| KvpAddTuple( hMsg, 2, { 1, "a" } ) } )                 // another key
   CHECK Raises( {|| KvpAddTuple( hMsg, 1, { 1 } ) } )                      // one value short
   CHECK Raises( {|| KvpAddTuple( hMsg, 1, { 1, "a", 2 } ) } )              // one too many
   CHECK Raises( {|| KvpAddTuple( hMsg, 1, { "x", "a" } ) } )               // a text for the int32
   KvpAddTuple( hMsg, 1, { 1, "a" } )
   KvpAddTuple( hMsg, 1, { NIL, NIL } )
   KvpAddInt32( hMsg, 5, 1 )
   CHECK Raises( {|| KvpAddTuple( hMsg, 1, { 1, "a" } ) } )                 // an item in between
   hIn := KvpParse( KvpEncode( hMsg ) )
   CHECK hIn != NIL .AND. Len( KvpTuples( hIn, 1 ) ) == 2 .AND. KvpGet( hIn, 5 ) == 1

   // and a definition a reader would refuse cannot be written
   hMsg := KvpNew( 1 )
   CHECK Raises( {|| KvpAddTupleDef( hMsg, 1, { { "", KVP_INT32 } } ) } )
   CHECK Raises( {|| KvpAddTupleDef( hMsg, 1, { { "a", KVP_INT32 }, { "a", KVP_TEXT } } ) } )
   CHECK Raises( {|| KvpAddTupleDef( hMsg, 1, { { "a", KVP_NULL } } ) } )
   CHECK Raises( {|| KvpAddTupleDef( hMsg, 1, { { "a", KVP_TUPLE } } ) } )
   CHECK Raises( {|| KvpAddTupleDef( hMsg, 1, { "a" } ) } )
   RETURN

STATIC PROCEDURE TestWriteCanonical()
   LOCAL hMsg := KvpNew( 7 ), cBytes

   KvpAddInt32( hMsg, 1, -2 )
   KvpAddInt64( hMsg, 2, 1234567890123 )
   KvpAddTs( hMsg, 3, 1700000000 )
   KvpAddText( hMsg, 4, "h" + Chr( 0xC3 ) + Chr( 0xA9 ) + "llo" )
   KvpAddBin( hMsg, 5, Chr( 0 ) + Chr( 0xFF ) + Chr( 0x10 ) )
   cBytes := KvpEncode( hMsg )
   CHECK Len( cBytes ) == 104
   CHECK Lower( hb_StrToHex( cBytes ) ) == CANONICAL_HEX
   // the writer is still usable after encoding
   KvpAddInt32( hMsg, 6, 1 )
   CHECK Len( KvpEncode( hMsg ) ) == 104 + 16
   RETURN

STATIC PROCEDURE TestReadCanonical()
   LOCAL hMsg, nErr := 99, aItem, i

   hMsg := KvpParse( hb_HexToStr( CANONICAL_HEX ), @nErr )
   CHECK hMsg != NIL .AND. nErr == KVP_OK
   CHECK KvpCommand( hMsg ) == 7
   CHECK KvpCount( hMsg ) == 5
   CHECK KvpGet( hMsg, 1 ) == -2
   CHECK KvpGet( hMsg, 2 ) == 1234567890123
   CHECK KvpGet( hMsg, 3 ) == 1700000000
   CHECK KvpGet( hMsg, 4 ) == "h" + Chr( 0xC3 ) + Chr( 0xA9 ) + "llo"
   CHECK KvpGet( hMsg, 5 ) == Chr( 0 ) + Chr( 0xFF ) + Chr( 0x10 )
   CHECK KvpGet( hMsg, 9 ) == NIL
   CHECK KvpGet( hMsg, 1, 2 ) == NIL          // no second item under key 1
   CHECK KvpType( hMsg, 3 ) == KVP_TS
   CHECK KvpType( hMsg, 9 ) == 0
   CHECK KvpErrorText( hMsg ) == NIL
   FOR i := 1 TO 5
      aItem := KvpItem( hMsg, i )
      CHECK aItem[ KVP_ITEM_KEY ] == i .AND. aItem[ KVP_ITEM_TYPE ] == i
   NEXT
   CHECK KvpItem( hMsg, 6 ) == NIL
   CHECK KvpItem( hMsg, 0 ) == NIL
   CHECK KvpTypeStr( KVP_MSG ) == "msg"
   RETURN

STATIC FUNCTION MakeRow( nId, cName )
   LOCAL h := KvpNew( 100 )
   KvpAddInt32( h, 1, nId )
   KvpAddText( h, 2, cName )
   RETURN h

STATIC PROCEDURE TestListsAndNested()
   LOCAL hMsg := KvpNew( 5 ), hIn, hSub, aRows, i, cBytes

   KvpAddMsg( hMsg, 1, MakeRow( 1, "a" ) )
   KvpAddMsg( hMsg, 1, MakeRow( 2, "b" ) )
   KvpAddText( hMsg, 2, "x" )
   KvpAddText( hMsg, 2, "y" )
   cBytes := KvpEncode( hMsg )
   hIn := KvpParse( cBytes )
   CHECK hIn != NIL
   CHECK KvpCount( hIn ) == 4
   aRows := KvpGetAll( hIn, 1 )
   CHECK Len( aRows ) == 2
   FOR i := 1 TO Len( aRows )
      CHECK KvpCommand( aRows[ i ] ) == 100
      CHECK KvpGet( aRows[ i ], 1 ) == i
   NEXT
   hSub := KvpGet( hIn, 1, 2 )
   CHECK hSub != NIL .AND. KvpGet( hSub, 2 ) == "b"
   CHECK KvpGet( hIn, 2 ) == "x" .AND. KvpGet( hIn, 2, 2 ) == "y"
   CHECK Len( KvpGetAll( hIn, 2 ) ) == 2
   CHECK Len( KvpGetAll( hIn, 9 ) ) == 0
   // a parsed message can be nested again, as bytes
   hMsg := KvpNew( 6 )
   KvpAddMsg( hMsg, 1, hIn )
   hIn := KvpParse( KvpEncode( hMsg ) )
   CHECK hIn != NIL .AND. KvpCommand( KvpGet( hIn, 1 ) ) == 5
   // the child survives its parent
   hIn := NIL
   hb_gcAll()
   CHECK KvpGet( hSub, 1 ) == 2
   RETURN

STATIC PROCEDURE TestErrorsAndRejects()
   LOCAL hMsg, nErr, cGood := hb_HexToStr( CANONICAL_HEX ), cBad

   hMsg := KvpNew( 9 )
   KvpAddText( hMsg, KVP_KEY_ERROR, "no such user" )
   hMsg := KvpParse( KvpEncode( hMsg ) )
   CHECK KvpErrorText( hMsg ) == "no such user"
   CHECK KvpCommand( hMsg ) == 9

   // empty message
   hMsg := KvpParse( KvpEncode( KvpNew( 3 ) ), @nErr )
   CHECK hMsg != NIL .AND. KvpCount( hMsg ) == 0 .AND. KvpCommand( hMsg ) == 3

   cBad := "X" + SubStr( cGood, 2 )
   CHECK KvpParse( cBad, @nErr ) == NIL .AND. nErr == KVP_E_MAGIC
   CHECK KvpParse( Left( cGood, 10 ), @nErr ) == NIL .AND. nErr == KVP_E_TRUNCATED
   CHECK KvpParse( cGood + "x", @nErr ) == NIL .AND. nErr == KVP_E_FORMAT
   cBad := Left( cGood, Len( cGood ) - 1 ) + Chr( 0x11 )
   CHECK KvpParse( cBad, @nErr ) == NIL .AND. nErr == KVP_E_CRC
   CHECK KvpParse( "", @nErr ) == NIL .AND. nErr == KVP_E_TRUNCATED
   CHECK KvpErrorStr( KVP_E_CRC ) == "crc32 mismatch"

   // the header alone says how long the message is
   CHECK KvpSize( Left( cGood, 24 ), @nErr ) == Len( cGood ) .AND. nErr == KVP_OK
   CHECK KvpSize( cGood ) == 104
   CHECK KvpSize( KvpEncode( KvpNew( 3 ) ) ) == 24
   CHECK KvpSize( Left( cGood, 23 ), @nErr ) == NIL .AND. nErr == KVP_E_TRUNCATED
   CHECK KvpSize( "X" + SubStr( cGood, 2, 23 ), @nErr ) == NIL .AND. nErr == KVP_E_MAGIC

   // a closed-over wrong handle kind raises a catchable runtime error
   hMsg := KvpNew( 1 )
   BEGIN SEQUENCE WITH {| oErr | Break( oErr ) }
      KvpCount( hMsg )
      CHECK .F.
   RECOVER
      CHECK .T.
   END SEQUENCE
   RETURN

STATIC PROCEDURE TestGarbage()
   LOCAL i, h, hIn

   FOR i := 1 TO 5000
      h := KvpNew( i )
      KvpAddText( h, 1, Replicate( "x", 100 ) )
      hIn := KvpParse( KvpEncode( h ) )
      KvpGet( hIn, 1 )
   NEXT
   h := NIL
   hIn := NIL
   hb_gcAll()
   CHECK .T.
   RETURN
