package dpi1_pack;
  import "DPI-C" function int add(input int a, input int b);       // OK
  export "DPI-C" function other;                         // Error
  import "DPI-C" context c_name = task load(input string file);    // OK
endpackage

module dpi1;
  import "DPI-C" pure function real sin(real);           // OK
  import "DPI-C" function void bad1(ref int a);          // Error
  import "XYZ" function void bad2();                     // Error
  import "DPI" function void old();                      // Error
  export "DPI-C" name = task t;                          // Error
  import "DPI-C" function chandle get(chandle h);        // OK
  class c;
    import "DPI-C" function int bad3();                  // Error
  endclass
  chandle h = null;                                      // OK
  initial h = get(null);                                 // OK
  initial begin
    import "DPI-C" function int bad4();                  // Error
  end
endmodule
