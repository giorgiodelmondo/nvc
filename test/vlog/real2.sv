// Errors for real numbers in arrays and structures
module real2;
  real a [2], b [3];
  shortreal c [2];
  struct { real r; logic [1:0] v; } s;
  logic [63:0] w;
  initial begin
    w = {a[0], 1'b0};           // Error
    a = b;                      // Error
    a = c;                      // Error
    w = a;                      // Error
    w = a[0][1];                // Error
    a[0] = s;                   // Error
    a[0] = a[1] & 1;            // Error
    a[1] = s.r + b[0];          // OK
  end
endmodule
