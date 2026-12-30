// A macro whose text uses the macro itself
`define M1 `M1
`define A `B
`define B 1 + `A
`define C(x) x
`define D 5
module pprecur1;
  localparam p = `C(`C(`D));   // OK
  localparam q = `M1 1;        // Error
  localparam r = `A 1;         // Error
endmodule
