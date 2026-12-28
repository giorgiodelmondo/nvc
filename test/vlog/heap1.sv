module sub(input int i);
endmodule

module top;
  class c;
    int x;
  endclass
  c     h;
  int   d[], e[], y, z;
  wire  [31:0] w = h.x;                 // Error
  sub u (.i(h.x));                      // Error
  assign w = d.size();                  // OK
  assign d = e;                         // Error
  initial begin
    wait (d.size() == 2);               // OK
    wait (h.x == 3);                    // Error
    @(h.x);                             // Error
    @(posedge w iff h.x == 1);          // OK
    d <= e;                             // Error
    h.x <= 1;                           // Error
    #(h.x) y = h.x;                     // OK
  end
  always @(y, d.size()) z = 1;          // OK
  always @* z = h.x;                    // Warning
  always_comb z = y + d.size();         // OK
  initial begin
    automatic int l[$];
    wait (l.size() > 0);                // Error
  end
  struct { int q[$]; } s;
  initial wait (s.q.size() > 0);        // Error
  function int f();
    return h.x;                         // Warning
  endfunction
  int k;
  always_comb k = f();
endmodule
