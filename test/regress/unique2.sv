// Violation reports for unique, unique0 and priority, see 1800-2023
// sections 12.4.2 and 12.5.3
module sub (input logic [1:0] s);
  logic y;
  always_comb begin
    unique case (s)                       // Glitch when s changes
      2'd0: y = 0;
      2'd1: y = 1;
      2'd2: y = 0;
    endcase
  end
endmodule

module unique2;
  logic [1:0] s;
  logic [1:0] a = 0, b;
  int         r, same;
  typedef enum logic [1:0] { IDLE, RUN, STOP } state_t;
  state_t     st;

  assign b = a;                           // One delta later

  sub u (.s);

  // Never matches while a and b are different
  always_comb
    unique if (a == b) same = 1;

  function automatic int decode(logic [1:0] v);
    unique case (v)                       // Called from the procedure
      0: return 1;
      1: return 2;
    endcase
    return 0;
  endfunction

  initial begin
    s = 0;
    #1 a = 1;

    // No violation
    #1 unique case (s)
      0, 0: r = 1;                        // Same item twice
      1: r = 2;
    endcase
    unique case (s)
      1: r = 1;
      default: r = 2;
    endcase
    unique0 case (s)
      1: r = 1;
      2: r = 2;
    endcase
    unique0 if (s == 1) r = 1;
    priority case (1'b1)
      s == 0: r = 1;
      s == 0: r = 2;
    endcase
    priority if (s == 0) r = 1;
    else if (s == 0) r = 2;
    st = RUN;
    unique case (st)
      IDLE: r = 1;
      RUN: r = 2;
      STOP: r = 3;
    endcase
    unique casez (s)
      2'b1?: r = 1;
      2'b01: r = 2;
      2'b00: r = 3;
    endcase
    unique case (s) inside
      [0:1]: r = 1;
      2'b1?: r = 2;
    endcase
    unique if (s == 1) r = 1;
    else if (s == 0) r = 2;
    else r = 3;

    // Nothing matches
    #1 unique case (s)                    // Violation
      1: r = 1;
      2: r = 2;
    endcase
    #1 priority case (s)                  // Violation
      1: r = 1;
    endcase
    #1 unique case (s) inside             // Violation
      [1:3]: r = 1;
    endcase
    #1 unique if (s == 1) r = 1;          // Violation
    else if (s == 2) r = 2;
    #1 priority if (s == 1) r = 1;        // Violation
    #1 r = decode(3);                     // Violation

    // More than one matches
    #1 unique case (1'b1)                 // Violation
      s == 0: r = 1;
      s[0]: r = 2;
      !s[1]: r = 3;
    endcase
    if (r != 1) $fatal(1, "first item was not executed");
    #1 unique0 casez (s)                  // Violation
      2'b0?: r = 4;
      2'b?0: r = 5;
      default: r = 6;
    endcase
    if (r != 4) $fatal(1, "first item was not executed");
    #1 unique case (s) inside             // Violation
      [0:1]: r = 7;
      [0:2]: r = 8;
    endcase
    #1 unique if (s == 0) r = 9;          // Violation
    else if (s == 1) r = 10;
    else if (!s[0]) r = 11;
    else r = 12;
    if (r != 9) $fatal(1, "first branch was not executed");

    // Reported once for each time step
    #1 for (int i = 0; i < 5; i++)
      unique if (s == 1) r = 1;           // Violation

    #1 s = 3;                             // Violation in u
    #1 s = 1;
    #1 $display("done");
  end
endmodule
