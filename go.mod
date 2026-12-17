module github.com/pablo-botella/kvpack

go 1.26

// Version 2 of the wire format, which does not read version 1: use v0.0.6 or later.
retract [v0.0.0, v0.0.5]

require github.com/pablo-botella/mkskill v0.5.5

require (
	github.com/pablo-botella/cargoxml v0.5.1 // indirect
	github.com/pablo-botella/fmlines v0.5.1 // indirect
	github.com/pablo-botella/linereader v0.5.1 // indirect
)
