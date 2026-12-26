package p1;
  localparam int X = 1;
  localparam int Y = 2;
  typedef logic [3:0] t;
  function int f(int a);
    return a;
  endfunction
endpackage

package p2;
  import p1::X;
  localparam int Y = 3;
  localparam int Z = 4;
endpackage

package p3;
  import p1::X;
  export p1::X;
  export p1::nothere;     // Error
endpackage

package p4;
  import p1::X, p1::Y;
  export *::*;
endpackage

module m1;
  import p1::*;
  import p2::*;
  int a = X;              // OK, p2 does not export this
  int b = Z;              // OK
  int c = Y;              // Error
  int d = p1::Y + p2::Y;  // OK
  int e = p4::X;          // OK
  int g = p2::X;          // Error
endmodule

module m2;
  import p1::Y;
  import p2::Y;           // Error
endmodule

module m3;
  localparam int X = 5;
  import p1::X;           // Error
  import p1::q;           // Error
  import p5::*;           // Error
  p1::t v;                // OK
  p1::X w;                // Error
endmodule

module m5;
  p1::Q w1;               // Error
endmodule

module m6;
  int y = p1::Q;          // Error
  int z = p1::g(1);       // Error
  int z1 = p5::g(1);      // Error
endmodule

module m4;
  import p1::*;
  localparam int X = 7;   // OK, hides imported name
  t x = X;                // OK
endmodule
