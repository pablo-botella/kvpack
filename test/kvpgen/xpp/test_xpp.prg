#include "ot4xb.ch"
//----------------------------------------------------------------------------------------------------------------------
// Test of the classes of this folder over ot4xb: the messages against the canonical one that the tests of Go, C and
// Harbour share, every type in every form, the errors and the classes that inherit. See build.bat
//----------------------------------------------------------------------------------------------------------------------
static snChecks := 0
static snFailed := 0
//----------------------------------------------------------------------------------------------------------------------
CLASS my_request FROM api_login_request      // an application over a generated class
ENDCLASS
CLASS my_response FROM TKvpResponse
ENDCLASS
CLASS my_service FROM api_service           // the server side: it has no on_ping
   EXPORTED:
      INLINE METHOD on_login( req , res )
         if req:user == "crash"
            res:name := req:user + 1
         elseif empty( req:password )
            res:cError := "no password"
         else
            res:name := "Hello " + req:user
         end
      return NIL
ENDCLASS
CLASS my_writer FROM TKvpWriter
ENDCLASS
CLASS my_reader FROM TKvpReader
ENDCLASS
//----------------------------------------------------------------------------------------------------------------------
procedure dbesys()      // no database engine is needed
return
//----------------------------------------------------------------------------------------------------------------------
procedure main()
   errorblock( {|e| say( "ERROR " + var2char(e:description) + " " + var2char(e:operation) + " " + procname(2) + " " + var2char(procline(2)) ) , errorlevel(1) , _quit() } )
   test_login()
   test_error()
   test_no_reply()
   test_inherit()
   test_every()
   test_service()
   say( "kvpack classes for Xbase++: " + var2char(snChecks) + " checks, " + var2char(snFailed) + " failed" )
   errorlevel( iif( snFailed > 0 , 1 , 0 ) )
return
//----------------------------------------------------------------------------------------------------------------------
static procedure say( c )
   outstd( c + chr(13) + chr(10) )
return
//----------------------------------------------------------------------------------------------------------------------
static procedure check( cWhat , got , expected )
   snChecks++
   if !( valtype(got) == valtype(expected) ) .or. !( got == expected )
      snFailed++
      say( "FAILED " + cWhat + ": got " + var2char(got) + ", expected " + var2char(expected) )
   end
return
//----------------------------------------------------------------------------------------------------------------------
static procedure test_service()
   local o := api_login():new()
   local sv := my_service():new()
   local cReply := NIL , lExecuted := .f. , e , eb
   check( "service id" , sv:n_service , 0 )
   o:req:user     := "bob"
   o:req:password := "secret"
   check( "dispatch" , sv:__kvp_dispatch( 1 , o:req:get_message() , @cReply , @lExecuted ) , 0 )
   check( "dispatch executed" , lExecuted , .t. )
   check( "dispatch reply" , o:res:set_message( cReply ) , 0 )
   check( "dispatch name" , o:res:name , "Hello bob" )
   o:req:password := ""
   check( "dispatch error" , sv:__kvp_dispatch( 1 , o:req:get_message() , @cReply , @lExecuted ) , 0 )
   check( "dispatch error reply" , o:res:set_message( cReply ) , -11 )
   check( "dispatch error text" , o:res:cError , "no password" )
   check( "unknown command" , sv:__kvp_dispatch( 99 , o:req:get_message() , @cReply , @lExecuted ) , -8 )
   check( "unknown command executed" , lExecuted , .f. )
   check( "no method" , sv:__kvp_dispatch( 2 , o:req:get_message() , @cReply , @lExecuted ) , -8 )
   check( "bad request" , sv:__kvp_dispatch( 1 , "nothing" , @cReply , @lExecuted ) != 0 , .t. )
   check( "bad request executed" , lExecuted , .f. )
   check( "bad request reply" , cReply , NIL )
   o:req:user := "crash"
   eb := errorblock( {|x| break(x) } )
   BEGIN SEQUENCE
      sv:__kvp_dispatch( 1 , o:req:get_message() , @cReply , @lExecuted )
      check( "crash" , "nothing" , "an error" )
   RECOVER USING e
      check( "crash executed" , lExecuted , .t. )
   END SEQUENCE
   errorblock( eb )
return
//----------------------------------------------------------------------------------------------------------------------
static function person( cName )
   local o := api_person():new()
   o:name := cName
return o
//----------------------------------------------------------------------------------------------------------------------
// the canonical reply: canonicalReplyHex in test/kvpgen/kvpgen_test.go
static function canonical_hex()
   local c := ""
   c += "4b56500201000000050000009001000078599d4c000000000100040003000000616e6e000000000002000300080000"
   c += "0000f153650000000005000600280000004b565002650000000100000010000000376ccbfd00000000010004000200"
   c += "0000646900000000000004000600880000004b56500264000000050000007000000092b556d3000000000100010004"
   c += "00000007000000000000000200040001000000610000000000000007000600280000004b5650026500000001000000"
   c += "100000008a507458000000000100040002000000626f00000000000006000100040000000100000000000000060001"
   c += "0004000000020000000000000004000600a80000004b5650026400000007000000900000001f0e9899000000000100"
   c += "0100040000000800000000000000020004000100000062000000000000000300020008000000050000000000000007"
   c += "000600280000004b565002650000000100000010000000e0f9d0900000000001000400020000006379000000000000"
   c += "08000700010000000100000000000000090008000800000000000000000004400a0009000800000032303236313131"
   c += "31"
return c
//----------------------------------------------------------------------------------------------------------------------
static function canonical_response()
   local o := api_login_response():new() , e
   o:name    := "ann"
   o:expires := "2023-11-14 22:13:20"
   o:owner   := person("di")
   e := api_event():new()
   e:id    := 7
   e:title := "a"
   e:codes := { 1 , 2 }
   e:who   := person("bo")
   aadd( o:events , e )
   e := api_event():new()
   e:id     := 8
   e:title  := "b"
   e:big    := 5
   e:who    := person("cy")
   e:active := .t.
   e:score  := 2.5
   e:day    := "20261111"
   aadd( o:events , e )
return o
//----------------------------------------------------------------------------------------------------------------------
static procedure test_login()
   local o := api_login():new() , c , p
   c := canonical_response():get_message()
   check( "canonical reply" , lower( cBin2Hex( c ) ) , canonical_hex() )
   check( "read it" , o:res:set_message( c ) , 0 )
   check( "name" , o:res:name , "ann" )
   check( "expires" , o:res:expires:GetTimeStamp() , "2023-11-14 22:13:20" )
   check( "level" , o:res:level == NIL , .t. )
   check( "owner" , o:res:owner:name , "di" )
   check( "events" , len( o:res:events ) , 2 )
   check( "a record in a list" , o:res:events[2]:who:name , "cy" )
   check( "its int64" , o:res:events[2]:big:Str() , "5" )
   check( "its ds" , o:res:events[2]:day , stod("20261111") )
   check( "write it again" , o:res:get_message() == c , .t. )

   o:req:user_a   := "Jos" + chr(233)
   o:req:password := "secret"
   o:req:tags_a   := { "a" , chr(241) }
   check( "command" , o:req:n_command , o:n_command )
   p := api_login_request():new()
   check( "request" , p:set_message( o:req:get_message() ) , 0 )
   check( "text in UTF-8" , p:user , "Jos" + chr(195) + chr(169) )
   check( "text in ANSI" , p:user_a , "Jos" + chr(233) )
   check( "optional not set" , p:when == NIL , .t. )
   check( "list in UTF-8" , p:tags[2] , chr(195) + chr(177) )
   check( "list in ANSI" , p:tags_a[2] , chr(241) )
return
//----------------------------------------------------------------------------------------------------------------------
static procedure test_error()
   local o := canonical_response() , p := api_login_response():new() , c := o:get_message() , r
   p:set_message( c )
   o:cError := "wrong password"
   check( "error reply" , p:set_message( o:get_message() ) , -11 )
   check( "nError" , p:nError , -11 )
   check( "cError" , p:cError , "wrong password" )
   check( "the fields stay" , p:name , "ann" )
   o:cError_a := "contrase" + chr(241) + "a"
   check( "cError_a to UTF-8" , o:cError , "contrase" + chr(195) + chr(177) + "a" )
   p:set_message( o:get_message() )
   check( "cError_a" , p:cError_a , "contrase" + chr(241) + "a" )
   o:cError := NIL
   check( "no error" , p:set_message( o:get_message() ) , 0 )
   check( "no text" , p:cError == NIL .and. p:cError_a == NIL , .t. )

   check( "truncated" , p:set_message( left( c , 30 ) ) , -4 )
   check( "not a string" , p:set_message( NIL ) , -1 )
   check( "missing field" , p:set_message( TKvpResponse():new( 1 ):get_message() ) , -10 )
   r := api_login_request():new()
   r:tags := { 5 }
   check( "a value of another type" , r:get_message() == NIL .and. r:nError != 0 , .t. )
return
//----------------------------------------------------------------------------------------------------------------------
static procedure test_no_reply()      // the command ping declares no reply, and is called api_heartbeat
   local o := api_heartbeat():new() , p := api_heartbeat():new() , r
   check( "request with no fields" , p:req:set_message( o:req:get_message() ) , 0 )
   check( "class of the response" , o:res:classname() , "TKvpResponse" )
   check( "only the header" , len( o:res:get_message() ) , 24 )
   check( "read it" , p:res:set_message( o:res:get_message() ) , 0 )
   o:res:cError := "no"
   check( "its error" , p:res:set_message( o:res:get_message() ) , -11 )
   check( "its text" , p:res:cError , "no" )
   // what a server replies to a command it does not know
   r := TKvpResponse():new( 99 , 16 )
   r:cError := "unknown command 99"
   r := TKvpReader():new( r:get_message() )
   check( "n_command" , r:n_command , 99 )
   check( "n_service" , r:n_service , 16 )
   check( "c_reply_error" , r:c_reply_error , "unknown command 99" )
   r:destroy()
return
//----------------------------------------------------------------------------------------------------------------------
static procedure test_inherit()
   local o := api_login_request():new() , p := my_request():new() , w , r
   o:user := "bob"
   check( "over a generated class" , p:set_message( o:get_message() ) , 0 )
   check( "its field" , p:user , "bob" )
   check( "isDerivedFrom" , p:isDerivedFrom( "TKvpRequest" ) , .t. )
   check( "over TKvpResponse" , my_response():new( 3 ):set_message( TKvpResponse():new( 3 ):get_message() ) , 0 )
   w := my_writer():new( 5 )
   r := my_reader():new( w:get_message() )
   check( "over TKvpWriter and TKvpReader" , r:n_command , 5 )
   w:destroy()
   r:destroy()
return
//----------------------------------------------------------------------------------------------------------------------
// the message goes to a file that build.bat gives to the Go code, and must be the same when written again
static function again( cName , o )
   local c := o:get_message() , p := api_every_request():new() , h
   check( cName + ": write" , o:nError , 0 )
   h := fcreate( cName + ".bin" )
   fwrite( h , c )
   fclose( h )
   check( cName + ": read" , p:set_message( c ) , 0 )
   check( cName + ": write again" , p:get_message() == c , .t. )
return p
//----------------------------------------------------------------------------------------------------------------------
// the fields: r_ required, o_ optional, n_ nullable, on_ optional nullable, l_ list
static procedure test_every()
   local o , cMsg := TKvpRequest():new( 2 ):get_message()

   o := again( "empty" , api_every_request():new() )      // a new object: what is not optional goes empty
   check( "empty int32" , o:r_int32 != NIL .and. o:o_int32 == NIL .and. o:n_int32 != NIL .and. o:on_int32 == NIL , .t. )
   check( "empty int64" , o:r_int64 != NIL .and. o:o_int64 == NIL .and. o:n_int64 != NIL .and. o:on_int64 == NIL , .t. )
   check( "empty ts" , o:r_ts != NIL .and. o:o_ts == NIL .and. o:n_ts != NIL .and. o:on_ts == NIL , .t. )
   check( "empty text" , o:r_text != NIL .and. o:o_text == NIL .and. o:n_text != NIL .and. o:on_text == NIL , .t. )
   check( "empty bin" , o:r_bin != NIL .and. o:o_bin == NIL .and. o:n_bin != NIL .and. o:on_bin == NIL , .t. )
   check( "empty bool" , o:r_bool != NIL .and. o:o_bool == NIL .and. o:n_bool != NIL .and. o:on_bool == NIL , .t. )
   check( "empty float64" , o:r_float64 != NIL .and. o:o_float64 == NIL .and. o:n_float64 != NIL .and. o:on_float64 == NIL , .t. )
   check( "empty ds" , o:r_ds != NIL .and. o:o_ds == NIL .and. o:n_ds != NIL .and. o:on_ds == NIL , .t. )
   check( "empty msg" , o:r_msg != NIL .and. o:o_msg == NIL .and. o:n_msg != NIL .and. o:on_msg == NIL , .t. )
   check( "empty rec" , o:r_rec != NIL .and. o:o_rec == NIL .and. o:n_rec != NIL .and. o:on_rec == NIL , .t. )

   o := api_every_request():new()                         // NIL is a null, or not set
   o:r_int32    := NIL ; o:o_int32    := NIL ; o:n_int32    := NIL ; o:on_int32   := NIL
   o:r_int64    := NIL ; o:o_int64    := NIL ; o:n_int64    := NIL ; o:on_int64   := NIL
   o:r_ts       := NIL ; o:o_ts       := NIL ; o:n_ts       := NIL ; o:on_ts      := NIL
   o:r_text     := NIL ; o:o_text     := NIL ; o:n_text     := NIL ; o:on_text    := NIL
   o:r_bin      := NIL ; o:o_bin      := NIL ; o:n_bin      := NIL ; o:on_bin     := NIL
   o:r_bool     := NIL ; o:o_bool     := NIL ; o:n_bool     := NIL ; o:on_bool    := NIL
   o:r_float64  := NIL ; o:o_float64  := NIL ; o:n_float64  := NIL ; o:on_float64 := NIL
   o:r_ds       := NIL ; o:o_ds       := NIL ; o:n_ds       := NIL ; o:on_ds      := NIL
   o:r_msg      := NIL ; o:o_msg      := NIL ; o:n_msg      := NIL ; o:on_msg     := NIL
   o:r_rec      := NIL ; o:o_rec      := NIL ; o:n_rec      := NIL ; o:on_rec     := NIL
   o := again( "nulls" , o )
   check( "nulls int32" , o:r_int32 != NIL .and. o:o_int32 == NIL .and. o:n_int32 == NIL .and. o:on_int32 == NIL , .t. )
   check( "nulls int64" , o:r_int64 != NIL .and. o:o_int64 == NIL .and. o:n_int64 == NIL .and. o:on_int64 == NIL , .t. )
   check( "nulls ts" , o:r_ts != NIL .and. o:o_ts == NIL .and. o:n_ts == NIL .and. o:on_ts == NIL , .t. )
   check( "nulls text" , o:r_text != NIL .and. o:o_text == NIL .and. o:n_text == NIL .and. o:on_text == NIL , .t. )
   check( "nulls bin" , o:r_bin != NIL .and. o:o_bin == NIL .and. o:n_bin == NIL .and. o:on_bin == NIL , .t. )
   check( "nulls bool" , o:r_bool != NIL .and. o:o_bool == NIL .and. o:n_bool == NIL .and. o:on_bool == NIL , .t. )
   check( "nulls float64" , o:r_float64 != NIL .and. o:o_float64 == NIL .and. o:n_float64 == NIL .and. o:on_float64 == NIL , .t. )
   check( "nulls ds" , o:r_ds != NIL .and. o:o_ds == NIL .and. o:n_ds == NIL .and. o:on_ds == NIL , .t. )
   check( "nulls msg" , o:r_msg != NIL .and. o:o_msg == NIL .and. o:n_msg == NIL .and. o:on_msg == NIL , .t. )
   check( "nulls rec" , o:r_rec != NIL .and. o:o_rec == NIL .and. o:n_rec == NIL .and. o:on_rec == NIL , .t. )

   o := api_every_request():new()
   o:r_int32    := -5
   o:o_int32    := -5
   o:n_int32    := -5
   o:on_int32   := -5
   o:r_int64    := 1234567890123
   o:o_int64    := 1234567890123
   o:n_int64    := 1234567890123
   o:on_int64   := 1234567890123
   o:r_ts       := "2023-11-14 22:13:20"
   o:o_ts       := "2023-11-14 22:13:20"
   o:n_ts       := "2023-11-14 22:13:20"
   o:on_ts      := "2023-11-14 22:13:20"
   o:r_text     := "x"
   o:o_text     := "x"
   o:n_text     := "x"
   o:on_text    := "x"
   o:r_bin      := "a" + chr(0)
   o:o_bin      := "a" + chr(0)
   o:n_bin      := "a" + chr(0)
   o:on_bin     := "a" + chr(0)
   o:r_bool     := .t.
   o:o_bool     := .t.
   o:n_bool     := .t.
   o:on_bool    := .t.
   o:r_float64  := 1.5
   o:o_float64  := 1.5
   o:n_float64  := 1.5
   o:on_float64 := 1.5
   o:r_ds       := stod("20261216")
   o:o_ds       := stod("20261216")
   o:n_ds       := stod("20261216")
   o:on_ds      := stod("20261216")
   o:r_msg      := cMsg
   o:o_msg      := cMsg
   o:n_msg      := cMsg
   o:on_msg     := cMsg
   o:r_rec      := person("Ann")
   o:o_rec      := person("Ann")
   o:n_rec      := person("Ann")
   o:on_rec     := person("Ann")
   o:l_int32 := { 1 , 2 }
   o:l_text  := { "a" , "" }
   o:l_rec   := { person("z") }
   o := again( "full" , o )
   check_full( "required" , o:r_int32 , o:r_int64 , o:r_ts , o:r_text , o:r_bin , o:r_bool , o:r_float64 , o:r_ds , o:r_msg == cMsg , o:r_rec )
   check_full( "optional" , o:o_int32 , o:o_int64 , o:o_ts , o:o_text , o:o_bin , o:o_bool , o:o_float64 , o:o_ds , o:o_msg == cMsg , o:o_rec )
   check_full( "nullable" , o:n_int32 , o:n_int64 , o:n_ts , o:n_text , o:n_bin , o:n_bool , o:n_float64 , o:n_ds , o:n_msg == cMsg , o:n_rec )
   check_full( "optional nullable" , o:on_int32 , o:on_int64 , o:on_ts , o:on_text , o:on_bin , o:on_bool , o:on_float64 , o:on_ds , o:on_msg == cMsg , o:on_rec )
   check( "list of int32" , var2char( o:l_int32 ) , var2char( { 1 , 2 } ) )
   check( "list of text" , var2char( o:l_text ) , var2char( { "a" , "" } ) )
   check( "list of records" , o:l_rec[1]:name , "z" )

   // an empty date is not set when optional, and a value when nullable
   o:o_ds  := ""
   o:o_ts  := ""
   o:n_ds  := ""
   o:on_ts := ""
   check( "empty optional dates" , o:o_ds == NIL .and. o:o_ts == NIL , .t. )
   check( "empty nullable dates" , valtype( o:n_ds ) + valtype( o:on_ts ) , "DO" )
   o:o_text_a := NIL
   check( "optional text in ANSI" , o:o_text == NIL .and. o:o_text_a == NIL , .t. )
return
//----------------------------------------------------------------------------------------------------------------------
static procedure check_full( c , i32 , i64 , ts , text , bin , bool , f64 , ds , lMsg , rec )
   check( c + " int32" , i32 , -5 )
   check( c + " int64" , i64:Str() , "1234567890123" )
   check( c + " ts" , ts:GetTimeStamp() , "2023-11-14 22:13:20" )
   check( c + " text" , text , "x" )
   check( c + " bin" , bin , "a" + chr(0) )
   check( c + " bool" , bool , .t. )
   check( c + " float64" , f64 , 1.5 )
   check( c + " ds" , ds , stod("20261216") )
   check( c + " msg" , lMsg , .t. )
   check( c + " record" , rec:name , "Ann" )
return
//----------------------------------------------------------------------------------------------------------------------
