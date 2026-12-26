module inside1;
  int fails = 0, calls = 0;

  task automatic check(input logic [31:0] got, input logic [31:0] want,
                       input int id);
    if (got !== want) begin
      $display("FAILED %0d: got %h want %h", id, got, want);
      fails++;
    end
  endtask

  function int next(input int x);
    calls = calls + 1;
    return x;
  endfunction

  function automatic int classify(input logic [7:0] op);
    case (op) inside
      8'h00:            return 0;
      8'b0001_????, 8'h2x: return 1;
      [8'h30:8'h3f], [8'hf0:$]: return 2;
      [$:8'h05]:        return 3;
      default:          return 4;
    endcase
  endfunction

  localparam bit P = 7 inside {1, [5:9]};
  localparam int C = classify(8'h1a);

  logic [3:0] a;
  logic [7:0] u;
  logic signed [7:0] s;
  logic comb_hit, wire_hit;
  int i, lo, hi;

  assign wire_hit = a inside {[lo:hi], 4'd12};
  always_comb comb_hit = a inside {[lo:hi], 4'd12};

  initial begin
    check(P, 1, 1); check(C, 1, 2);

    a = 5; check(a inside {1, 5, 9}, 1, 3); check(a inside {1, 4, 9}, 0, 4);
    check(!(a inside {1, 5}), 0, 5);
    check(a inside {[3:5]}, 1, 6); check(a inside {[5:3]}, 0, 7);
    check(a inside {[$:4]}, 0, 8); check(a inside {[4:$]}, 1, 9);
    check(a inside {[$:$]}, 1, 10);

    // Wildcards in the items but not in the left operand
    check(a inside {4'b0x01}, 1, 11);
    a = 4'b0x01; check(a inside {4'b0001}, 1'bx, 12);
    check(a inside {4'b0001, 4'b0x01}, 1, 13);
    check(a inside {4'b1000}, 0, 14);
    check(a inside {[0:3]}, 1'bx, 15);
    check(a inside {[0:3], 4'bxxxx}, 1, 16);
    check(a inside {[8:9]}, 1'bx, 17);

    // Each comparison has its own type
    s = -1; check(s inside {[-5:5]}, 1, 18);
    check(s inside {[-5:5], 8'h01}, 1, 19);
    check(s inside {8'hff}, 1, 20); check(s inside {32'hff}, 1, 21);
    check(s inside {32'hffffffff}, 0, 22);
    u = 8'hff; check(u inside {-1}, 0, 23); check((u + 1'b1) inside {0}, 0, 24);
    check((u + 1'b1) inside {8'h00}, 1, 25);

    // Precedence: relational binds tighter than equality and logical
    a = 3; check(a inside {3} && a > 2, 1, 26);
    check(1 == a inside {3}, 1, 27);

    // The left operand is evaluated once
    calls = 0; check(next(7) inside {1, 2, [3:8], 9}, 1, 28); check(calls, 1, 29);
    i = 4; check(i++ inside {[0:3], 4, 5}, 1, 30); check(i, 5, 31);
    calls = 0;
    case (next(3)) inside
      [0:1], 2: check(0, 1, 32);
      [3:4]:    check(calls, 1, 33);
      default:  check(0, 1, 34);
    endcase

    check(classify(0), 0, 35); check(classify(8'h2f), 1, 36);
    check(classify(8'h35), 2, 37); check(classify(8'hff), 2, 38);
    check(classify(8'h04), 3, 39); check(classify(8'h40), 4, 40);
    check(classify(8'bx), 4, 41);

    // No match and no default
    i = 0;
    case (a) inside
      1, 2: i = 1;
      [8:9]: i = 2;
    endcase
    check(i, 0, 42);

    // Sensitivity includes the bounds
    lo = 6; hi = 8; a = 9; #1 check({comb_hit, wire_hit}, 2'b00, 43);
    hi = 9; #1 check({comb_hit, wire_hit}, 2'b11, 44);
    lo = 10; #1 check({comb_hit, wire_hit}, 2'b00, 45);
    a = 12; #1 check({comb_hit, wire_hit}, 2'b11, 46);

    $display("%b", a inside {12});
    if (fails == 0) $display("PASSED");
  end
endmodule
