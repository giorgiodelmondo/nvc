// Ranges of enumeration names, see 1800-2023 section 6.19.2
module enum8;
  typedef enum { R[3], S[4:5], T[2:0] = 10, U } e_t;
  enum logic [3:0] { X[2] = 4'd7, Y } v;
  int errors = 0;
  task check(input int line, got, want);
    if (got !== want) begin
      $display("%0d: got %0d expected %0d", line, got, want);
      errors = errors + 1;
    end
  endtask
  initial begin
    check(1, R0, 0);
    check(2, R2, 2);
    check(3, S4, 3);
    check(4, S5, 4);
    check(5, T2, 10);
    check(6, T0, 12);
    check(7, U, 13);
    v = X1;
    check(8, v, 8);
    check(9, Y, 9);
    if (errors == 0) $display("PASSED"); else $display("FAILED %0d", errors);
  end
endmodule
