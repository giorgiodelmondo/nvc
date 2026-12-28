`default_nettype none
module sub1 (input a, input wire b,       // Error for a
             output d, inout e,           // Error for both
             output logic f, input logic g);
endmodule

module sub2 (a, b, c, x, z);
   input a;
   output b;
   input x;                               // Error
   output wire c;
   output z;
   wire a;
   reg b;
   wire z;
endmodule

module real1;
   wire real r;                           // Error
   wire real s[1:0];
endmodule
