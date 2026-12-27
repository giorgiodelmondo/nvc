module ports3 (input logic a, input var logic b, input int c, inout logic d,
               output logic e, output var f);
  initial begin
    a = 1;     // Error
    b = 1;     // OK
    c = 1;     // OK
    d = 1;     // Error
    e = 1;     // OK
    f = 1;     // OK
  end
endmodule
