/*
 * kvpclass.prg — the Harbour classes of kvpack, over the functions of
 * hbkvpack.c. The classes kvpack generates from a .kvp are written over them:
 *
 *   TKvpRequest    the parent of the request of a command
 *   TKvpResponse   the parent of its response, and the response itself of a
 *                  command that declares none
 *   TKvpWriter     writes a message field by field
 *   TKvpReader     reads the fields of a message
 *
 * They are used as the classes of the same names that ot4xb has for Xbase++.
 * Two types are not the same: here an int64 is a number, and so is a ts, its
 * Unix seconds in UTC, 0 for the null date.
 *
 * Text is UTF-8. What ends in _a is the same text in the code page of the
 * program (hb_cdpSelect): cError_a here, and one for each text in the classes
 * generated with -genansimethods.
 */
#include "hbclass.ch"
#include "kvpack.ch"

/* The command of a call is two numbers of 16 bits: the id of its service in
 * the high ones, 0 for the service with no id, and the number of the command
 * in the low ones. A service knows its commands by their number alone; who
 * serves several services tells them apart by the id and takes it out
 * before handing the message over.
 *
 * KvpService returns the id in the bytes of a message, 0 when they are not
 * even a header; KvpSetService returns the bytes with the id nService
 * (0 takes it out). The crc32 of a message covers its items, not its
 * header, so nothing else changes. */
FUNCTION KvpService( cBytes )

   IF ! HB_ISSTRING( cBytes ) .OR. hb_BLen( cBytes ) < 24
      RETURN 0
   ENDIF

   RETURN hb_BPeek( cBytes, 7 ) + hb_BPeek( cBytes, 8 ) * 256

FUNCTION KvpSetService( cBytes, nService )

   IF ! HB_ISSTRING( cBytes ) .OR. hb_BLen( cBytes ) < 24 .OR. ! HB_ISNUMERIC( nService )
      RETURN cBytes
   ENDIF

   RETURN hb_BLeft( cBytes, 6 ) + hb_BChar( Int( nService ) % 256 ) + ;
          hb_BChar( Int( nService / 256 ) % 256 ) + hb_BSubStr( cBytes, 9 )

/* KvpToDate returns a value as a date: a date, the one of a timestamp, or a
 * "YYYYMMDD" string. NIL when it is none of them and, with lNoEmpty, when the
 * date is empty. */
FUNCTION KvpToDate( xValue, lNoEmpty )

   IF HB_ISSTRING( xValue )
      xValue := hb_SToD( xValue )
   ELSEIF HB_ISTIMESTAMP( xValue )
      xValue := hb_TToD( xValue )
   ELSEIF ! HB_ISDATE( xValue )
      RETURN NIL
   ENDIF

   RETURN iif( hb_defaultValue( lNoEmpty, .F. ) .AND. Empty( xValue ), NIL, xValue )

/* KvpTextList returns a new array with the texts of another one turned to
 * UTF-8 (lToUtf8) or to the code page of the program. */
FUNCTION KvpTextList( aText, lToUtf8 )

   LOCAL aNew := {}, cText

   IF HB_ISARRAY( aText )
      FOR EACH cText IN aText
         IF ! HB_ISSTRING( cText )
            cText := ""
         ENDIF
         AAdd( aNew, iif( lToUtf8, hb_StrToUTF8( cText ), hb_UTF8ToStr( cText ) ) )
      NEXT
   ENDIF

   RETURN aNew

/* TKvpWriter: writes a message field by field.
 *
 *   ow := TKvpWriter():new( nCommand, [nService] )
 *   ow:put_text( 1, "bob" )
 *   cMessage := ow:get_message()      // NIL when there was an error
 *   nErr := ow:nError
 *   ow:destroy()
 *
 * The first error stays in nError and from then on nothing is added, so it is
 * enough to check it at the end. The put methods return .T. when the field
 * was added. A value that is not of the type of its method is KVP_E_TYPE. */
CREATE CLASS TKvpWriter

   VAR hMsg                                  // the handle of hbkvpack.c, NIL after destroy()
   VAR nFail INIT KVP_OK

   METHOD init( nCommand, nService )
   METHOD destroy()                          // releases the memory. It can be called twice
   METHOD fail( nError )                     // --> .F., with the error set when there was none yet
   METHOD get_message()                      // --> the whole message, NIL when there was an error
   ACCESS nError INLINE iif( ::hMsg == NIL, KVP_E_ARGUMENT, ::nFail )

   METHOD put_int32( nKey, nValue )   INLINE ::put_value( HB_ISNUMERIC( nValue ), {| h, k, v | KvpAddInt32( h, k, v ) }, nKey, nValue )
   METHOD put_int64( nKey, nValue )   INLINE ::put_value( HB_ISNUMERIC( nValue ), {| h, k, v | KvpAddInt64( h, k, v ) }, nKey, nValue )
   METHOD put_ts( nKey, nValue )      INLINE ::put_value( HB_ISNUMERIC( nValue ), {| h, k, v | KvpAddTs( h, k, v ) }, nKey, nValue )
   METHOD put_float64( nKey, nValue ) INLINE ::put_value( HB_ISNUMERIC( nValue ), {| h, k, v | KvpAddFloat64( h, k, v ) }, nKey, nValue )
   METHOD put_bool( nKey, lValue )    INLINE ::put_value( HB_ISLOGICAL( lValue ), {| h, k, v | KvpAddBool( h, k, v ) }, nKey, lValue )
   METHOD put_null( nKey )            INLINE ::put_value( .T., {| h, k | KvpAddNull( h, k ) }, nKey )
   METHOD put_text( nKey, cUtf8 )     // NIL is an empty one. The bytes are written as they are
   METHOD put_bin( nKey, cBytes )     // NIL is an empty one
   METHOD put_ds( nKey, xDate )       // a date or a "YYYYMMDD" string
   METHOD put_msg( nKey, cMessage )   // a message already made, after checking it
   METHOD put_text_list( nKey, aUtf8 )            // a text per element; what is not an array has none
   METHOD put_record( nKey, nRecord, oRecord )    // the fields oRecord:__kvp_serialize( ow ) adds, in a message inside this one

   METHOD put_value( lType, bAdd, nKey, xValue )  // what the others do: bAdd adds the value

ENDCLASS

METHOD init( nCommand, nService ) CLASS TKvpWriter

   ::hMsg := KvpNew( nCommand + hb_defaultValue( nService, 0 ) * 65536 )

   RETURN Self

METHOD destroy() CLASS TKvpWriter

   ::hMsg := NIL

   RETURN NIL

METHOD fail( nError ) CLASS TKvpWriter

   IF ::nFail == KVP_OK
      ::nFail := nError
   ENDIF

   RETURN .F.

METHOD put_value( lType, bAdd, nKey, xValue ) CLASS TKvpWriter

   IF ::nError != KVP_OK
      RETURN .F.
   ENDIF
   IF ! lType
      RETURN ::fail( KVP_E_TYPE )
   ENDIF
   Eval( bAdd, ::hMsg, nKey, xValue )

   RETURN .T.

METHOD get_message() CLASS TKvpWriter

   LOCAL cMessage

   IF ::nError != KVP_OK
      RETURN NIL
   ENDIF
   cMessage := KvpEncode( ::hMsg )
   IF cMessage == NIL
      ::fail( KVP_E_FORMAT )
   ENDIF

   RETURN cMessage

METHOD put_text( nKey, cUtf8 ) CLASS TKvpWriter

   IF cUtf8 == NIL
      cUtf8 := ""
   ENDIF

   RETURN ::put_value( HB_ISSTRING( cUtf8 ), {| h, k, v | KvpAddText( h, k, v ) }, nKey, cUtf8 )

METHOD put_bin( nKey, cBytes ) CLASS TKvpWriter

   IF cBytes == NIL
      cBytes := ""
   ENDIF

   RETURN ::put_value( HB_ISSTRING( cBytes ), {| h, k, v | KvpAddBin( h, k, v ) }, nKey, cBytes )

METHOD put_ds( nKey, xDate ) CLASS TKvpWriter

   LOCAL dDate := KvpToDate( xDate )

   RETURN ::put_value( dDate != NIL, {| h, k, v | KvpAddDs( h, k, v ) }, nKey, dDate )

METHOD put_msg( nKey, cMessage ) CLASS TKvpWriter

   LOCAL nErr, hIn

   IF HB_ISSTRING( cMessage ) .AND. ( hIn := KvpParse( cMessage, @nErr ) ) == NIL .AND. ::nError == KVP_OK
      RETURN ::fail( nErr )
   ENDIF

   RETURN ::put_value( hIn != NIL, {| h, k, v | KvpAddMsg( h, k, v ) }, nKey, hIn )

METHOD put_text_list( nKey, aUtf8 ) CLASS TKvpWriter

   LOCAL cUtf8

   IF HB_ISARRAY( aUtf8 )
      FOR EACH cUtf8 IN aUtf8
         ::put_text( nKey, cUtf8 )
      NEXT
   ENDIF

   RETURN ::nError == KVP_OK

METHOD put_record( nKey, nRecord, oRecord ) CLASS TKvpWriter

   LOCAL ow

   IF ::nError != KVP_OK
      RETURN .F.
   ENDIF
   IF ! HB_ISOBJECT( oRecord )
      RETURN ::fail( KVP_E_TYPE )
   ENDIF
   ow := TKvpWriter():new( nRecord )
   oRecord:__kvp_serialize( ow )
   IF ow:nError != KVP_OK
      RETURN ::fail( ow:nError )
   ENDIF

   RETURN ::put_value( .T., {| h, k, v | KvpAddMsg( h, k, v ) }, nKey, ow:hMsg )

/* TKvpReader: reads the fields of a message. The whole message is checked
 * when the object is created.
 *
 *   rd := TKvpReader():new( cMessage )
 *   cUser := rd:get_text( 1 )
 *   nWhen := rd:get_ts( 3, .T. )      // .T.: optional, NIL when it did not come
 *   nErr := rd:nError
 *   rd:destroy()
 *
 * The first error stays in nError, so it is enough to check it at the end. A
 * field that did not come gives NIL when it is optional; when it is not,
 * nError is KVP_E_MISSING and the value is the empty one of its type. A value
 * of another type is a field that did not come. */
CREATE CLASS TKvpReader

   VAR hMsg                                  // the handle of hbkvpack.c, NIL with an error or after destroy()
   VAR nError INIT KVP_OK

   METHOD init( xMessage )                   // the bytes, or the handle of a message inside another one
   METHOD destroy()                          // releases the memory. It can be called twice
   METHOD fail( nError )                     // sets nError when there was none yet
   ACCESS n_command     INLINE iif( ::hMsg == NIL, NIL, KvpCommand( ::hMsg ) % 65536 )
   ACCESS n_service     INLINE iif( ::hMsg == NIL, NIL, Int( KvpCommand( ::hMsg ) / 65536 ) )
   ACCESS c_reply_error INLINE iif( ::hMsg == NIL, NIL, KvpErrorText( ::hMsg ) )   // NIL when the message is no error reply
   METHOD is_null( nKey ) INLINE ::hMsg != NIL .AND. KvpIsNull( ::hMsg, nKey )

   METHOD get_int32( nKey, lOptional )   INLINE ::get_value( nKey, KVP_INT32, lOptional, 0 )
   METHOD get_int64( nKey, lOptional )   INLINE ::get_value( nKey, KVP_INT64, lOptional, 0 )
   METHOD get_ts( nKey, lOptional )      INLINE ::get_value( nKey, KVP_TS, lOptional, 0 )
   METHOD get_text( nKey, lOptional )    INLINE ::get_value( nKey, KVP_TEXT, lOptional, "" )
   METHOD get_bin( nKey, lOptional )     INLINE ::get_value( nKey, KVP_BIN, lOptional, "" )
   METHOD get_bool( nKey, lOptional )    INLINE ::get_value( nKey, KVP_BOOL, lOptional, .F. )
   METHOD get_float64( nKey, lOptional ) INLINE ::get_value( nKey, KVP_FLOAT64, lOptional, 0 )
   METHOD get_ds( nKey, lOptional )      INLINE ::get_value( nKey, KVP_DS, lOptional, hb_SToD( "" ) )
   METHOD get_msg( nKey, lOptional )                 // the bytes of the message
   METHOD get_text_list( nKey )  INLINE ::get_values( nKey, KVP_TEXT )      // empty when none came
   METHOD get_int32_list( nKey ) INLINE ::get_values( nKey, KVP_INT32 )
   METHOD get_record( nKey, oRecord, lOptional )     // --> oRecord, filled by its __kvp_unserialize( rd )
   METHOD get_record_list( nKey, bNew )              // bNew gives the object to fill, for each one

   METHOD get_value( nKey, nType, lOptional, xEmpty )
   METHOD get_values( nKey, nType ) INLINE iif( ::hMsg == NIL, {}, KvpGetAll( ::hMsg, nKey, nType ) )
   METHOD read_record( hMsg, oRecord )

ENDCLASS

METHOD init( xMessage ) CLASS TKvpReader

   LOCAL nErr := KVP_E_ARGUMENT

   IF HB_ISPOINTER( xMessage )
      ::hMsg := xMessage
   ELSE
      IF HB_ISSTRING( xMessage )
         ::hMsg := KvpParse( xMessage, @nErr )
      ENDIF
      IF ::hMsg == NIL
         ::nError := nErr
      ENDIF
   ENDIF

   RETURN Self

METHOD destroy() CLASS TKvpReader

   ::hMsg := NIL

   RETURN NIL

METHOD fail( nError ) CLASS TKvpReader

   IF ::nError == KVP_OK
      ::nError := nError
   ENDIF

   RETURN NIL

METHOD get_value( nKey, nType, lOptional, xEmpty ) CLASS TKvpReader

   IF ::hMsg == NIL
      ::fail( KVP_E_ARGUMENT )
   ELSEIF KvpType( ::hMsg, nKey ) == nType
      RETURN KvpGet( ::hMsg, nKey )
   ENDIF
   IF hb_defaultValue( lOptional, .F. )
      RETURN NIL
   ENDIF
   ::fail( KVP_E_MISSING )

   RETURN xEmpty

METHOD get_msg( nKey, lOptional ) CLASS TKvpReader

   LOCAL xMsg := ::get_value( nKey, KVP_MSG, lOptional, "" )

   RETURN iif( HB_ISPOINTER( xMsg ), KvpEncode( xMsg ), xMsg )

METHOD get_record( nKey, oRecord, lOptional ) CLASS TKvpReader

   LOCAL hMsg := ::get_value( nKey, KVP_MSG, lOptional )

   IF hMsg == NIL
      RETURN iif( hb_defaultValue( lOptional, .F. ), NIL, oRecord )
   ENDIF

   RETURN ::read_record( hMsg, oRecord )

METHOD get_record_list( nKey, bNew ) CLASS TKvpReader

   LOCAL aRecords := {}, hMsg

   FOR EACH hMsg IN ::get_values( nKey, KVP_MSG )
      AAdd( aRecords, ::read_record( hMsg, Eval( bNew ) ) )
   NEXT

   RETURN aRecords

METHOD read_record( hMsg, oRecord ) CLASS TKvpReader

   LOCAL nErr := oRecord:__kvp_unserialize( TKvpReader():new( hMsg ) )

   IF nErr != KVP_OK
      ::fail( nErr )
   ENDIF

   RETURN oRecord

/* TKvpRequest: the parent of the request of a command. A class that inherits
 * from it redefines __kvp_serialize and __kvp_unserialize to write and read its
 * fields; as it is, it is a request with no fields. */
CREATE CLASS TKvpRequest

   VAR n_command
   VAR n_service                             // 0 when there is none
   VAR nError INIT KVP_OK                    // of the last get_message() or set_message()

   METHOD init( nCommand, nService )
   METHOD get_message()                      // --> the whole message, NIL when there was an error
   METHOD set_message( cMessage )            // reads the message --> nError
   METHOD __kvp_serialize( ow )   INLINE ow:nError     // adds the fields to a TKvpWriter
   METHOD __kvp_unserialize( rd ) INLINE rd:nError     // reads them from a TKvpReader

ENDCLASS

METHOD init( nCommand, nService ) CLASS TKvpRequest

   ::n_command := nCommand
   ::n_service := hb_defaultValue( nService, 0 )

   RETURN Self

METHOD get_message() CLASS TKvpRequest

   LOCAL ow := TKvpWriter():new( ::n_command, ::n_service ), cMessage

   ::__kvp_serialize( ow )
   cMessage := ow:get_message()
   ::nError := ow:nError
   ow:destroy()

   RETURN cMessage

METHOD set_message( cMessage ) CLASS TKvpRequest

   LOCAL rd := TKvpReader():new( cMessage )

   ::__kvp_unserialize( rd )
   ::nError := rd:nError
   rd:destroy()

   RETURN ::nError

/* TKvpResponse: the parent of the response of a command, and the response
 * itself of a command that declares none. With cError it is an error reply:
 * that text and no fields. */
CREATE CLASS TKvpResponse

   VAR n_command
   VAR n_service                             // 0 when there is none
   VAR nError INIT KVP_OK                    // of the last get_message() or set_message()
   VAR cError                                // the text of the error when the call failed, NIL when it did not

   METHOD init( nCommand, nService )
   METHOD get_message()                      // --> the whole message, NIL when there was an error
   METHOD set_message( cMessage )            // --> nError. With an error reply it is KVP_E_REPLY, and the fields stay
   METHOD __kvp_serialize( ow )   INLINE ow:nError     // adds the fields to a TKvpWriter
   METHOD __kvp_unserialize( rd ) INLINE rd:nError     // reads them from a TKvpReader
   // the same text in the code page of the program
   ACCESS cError_a      INLINE iif( ::cError == NIL, NIL, hb_UTF8ToStr( ::cError ) )
   ASSIGN cError_a( v ) INLINE ::cError := iif( HB_ISSTRING( v ), hb_StrToUTF8( v ), NIL )

ENDCLASS

METHOD init( nCommand, nService ) CLASS TKvpResponse

   ::n_command := nCommand
   ::n_service := hb_defaultValue( nService, 0 )

   RETURN Self

METHOD get_message() CLASS TKvpResponse

   LOCAL ow := TKvpWriter():new( ::n_command, ::n_service ), cMessage

   IF ::cError == NIL
      ::__kvp_serialize( ow )
   ELSE
      ow:put_text( KVP_KEY_ERROR, ::cError )
   ENDIF
   cMessage := ow:get_message()
   ::nError := ow:nError
   ow:destroy()

   RETURN cMessage

METHOD set_message( cMessage ) CLASS TKvpResponse

   LOCAL rd := TKvpReader():new( cMessage )

   ::cError := rd:c_reply_error
   IF ::cError == NIL
      ::__kvp_unserialize( rd )
   ELSE
      rd:fail( KVP_E_REPLY )
   ENDIF
   ::nError := rd:nError
   rd:destroy()

   RETURN ::nError
