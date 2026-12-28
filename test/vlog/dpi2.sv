package dpi2_pack;
  import "DPI-C" function int add(input int a, input int b);       // OK
  import "DPI-C" context c_name = task load(input string file);    // OK
endpackage

module dpi2;
  import dpi2_pack::*;
  typedef struct { int a; } rec;
  typedef logic [99:0] vec;
  import "DPI-C" pure function real sin(real);           // OK
  import "DPI-C" function vec bad1();                    // Error
  import "DPI-C" function void bad3(input rec a);        // Error
  import "DPI-C" function void open(input vec a[], output bit [0:3] b[]);  // OK
  import "DPI-C" function chandle get(chandle h, vec v, inout logic l);    // OK
  chandle h, k;
  wire chandle w;                                        // Error
  logic l;
  int x;
  initial begin
    h = null;                                            // OK
    k = get(h, 1, l);                                    // OK
    if (h == k || h != null) x = add(1, 2);              // OK
    h = 5;                                               // Error
    x = h;                                               // Error
    h = h + 1;                                           // Error
    h++;                                                 // Error
    add(1, 2, 3);                                        // Error
    load("abc");                                         // OK
    k = get(h, 1, 1);                                    // Error
    x = {h, h};                                          // Error
  end
  assign k = h;                                          // Error
endmodule
