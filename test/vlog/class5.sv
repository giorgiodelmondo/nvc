module top;
  class c;
    int x;
    int d[];
  endclass
  class b;
    int x;
  endclass
  c    h = new;
  b    j = null;
  c    a[3];                            // Error
  c    q[];                             // Error
  int  y;
  mailbox #(c) m = new;
  initial begin
    if (h && !j) y = 1;                 // OK
    if (h == null || null == h) y = 1;  // OK
    if (h < h) y = 1;                   // Error
    h = j;                              // Error
    h = y ? h : j;                      // Error
    h = 5;                              // Error
    h.d = new[3];                       // Error
    m.put(h);                           // Error
  end
endmodule
