module enum3;
  typedef enum { a, b, c, d } e_t;
  enum bit [1:0] { f = 0, g = 2'bxx, h = 1 } t1;        // Error
  enum integer { i = 0, j = 32'bx, k } t2;              // Error
  enum integer { l = 0, m = {32{1'bx}}, n = 1 } t3;     // OK
  e_t v, w [2];
  real r;
  logic [3:0] s;
  logic q;

  assign q = s[r];               // Error
  always @(posedge r) q = 1;     // Error

  initial begin
    v = a;                       // OK
    v = 1;                       // Warning
    v = e_t'(1);                 // OK
    v += 1;                      // Warning
    v++;                         // Warning
    v = v + 1;                   // Warning
    w[0] = b;                    // OK
    s = v + 1;                   // OK
    s = b;                       // OK
  end
endmodule
