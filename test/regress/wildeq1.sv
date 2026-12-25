module wildeq1;
  int fails = 0;

  task automatic check(input logic got, input logic want, input int id);
    if (got !== want) begin
      $display("FAILED %0d: got %b want %b", id, got, want);
      fails++;
    end
  endtask

  localparam bit P = 4'b1010 ==? 4'b1xx0;

  logic [3:0] a, b;
  logic [99:0] wa, wb;
  logic signed [3:0] s;
  bit [3:0] t;

  initial begin
    check(P, 1, 1);

    // Wildcards on the right only
    a = 4'b1010;
    check(a ==? 4'b1x1z, 1, 2); check(a !=? 4'b1x1z, 0, 3);
    check(a ==? 4'b0xxx, 0, 4); check(a !=? 4'b0xxx, 1, 5);
    a = 4'b1x10;
    check(a ==? 4'b1010, 1'bx, 6); check(a !=? 4'b1010, 1'bx, 7);
    check(a ==? 4'b1x10, 1, 8);  check(a ==? 4'b1z10, 1, 9);
    check(a ==? 4'b0010, 0, 10); check(a !=? 4'b0010, 1, 11);
    check(4'b1010 ==? a, 1, 12); check(4'b1110 ==? a, 1, 13);
    check(4'b1111 ==? a, 0, 14);
    b = 4'bxxxx; check(a ==? b, 1, 15); check(a !=? b, 0, 16);
    b = 4'bzzzz; check(a ==? b, 1, 17);
    check(b ==? a, 1'bx, 18);

    // Operand sizes: zero or sign extension as for ==
    s = -1; check(s ==? -1, 1, 19); check(s ==? 8'hff, 0, 20);
    check(s ==? 8'h0f, 1, 21);
    t = 5; check(t ==? 4'bx1x1, 1, 22); check(t !=? 32'd5, 0, 23);
    a = 4'b0001; check(a ==? 8'bx0000001, 1, 24);
    check(a ==? 8'b1000001, 0, 25);

    // More than 64 bits
    wa = 100'h5_00000000_00000000_00001234; wb = wa;
    check(wa ==? wb, 1, 26); check(wa !=? wb, 0, 27);
    wb[99:96] = 4'bx; check(wa ==? wb, 1, 28); check(wb ==? wa, 1'bx, 29);
    wa[0] = 1; check(wa ==? wb, 0, 30); check(wa !=? wb, 1, 31);
    check(wb ==? wa, 0, 32);

    // Unknown conditions are false
    a = 4'bxxxx;
    if (a ==? 4'b0000) check(0, 1, 33);
    if (a !=? 4'b0000) check(0, 1, 34);
    if (fails == 0) $display("PASSED");
  end
endmodule
