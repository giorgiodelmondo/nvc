`define PATH "pp6.vh"
`define NOT_A_NAME 5
`define PAIR(a, b) a b
one
`include `PATH // Comment
two `PAIR(x, // first
  y) three
`include `NOT_A_NAME
four
