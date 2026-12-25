// The unique, unique0, and priority qualifiers do not change which
// statement is executed: IEEE 1800-2023 sections 12.4.2 and 12.5.3
module unique1;
  logic [2:0] a;
  logic [3:0] y, z, w;
  int errors = 0;

  always_comb
    unique case (a)
      3'd0, 3'd1: y = 1;
      3'd2:       y = 2;
      default:    y = 3;
    endcase

  always_comb begin
    z = 0;
    priority casez (a)
      3'b1??: z = 4;
      3'b?1?: z = 2;
      3'b??1: z = 1;
    endcase
  end

  always_comb begin
    w = 0;
    unique if (a == 0) w = 1;
    else if (a == 1) w = 2;
    else if (a > 5) begin
      unique0 if (a == 6) w = 3;
      else if (a == 7) w = 4;
    end
    else begin
      priority if (a[0]) w = 5;
      else if (a[1]) w = 6;
      else w = 7;
    end
  end

  task check(input logic [2:0] v, input logic [11:0] exp);
    a = v;
    #1;
    if ({y, z, w} !== exp) begin
      $display("%0d: %h != %h", v, {y, z, w}, exp);
      errors++;
    end
  endtask

  initial begin
    check(0, 12'h101);
    check(1, 12'h112);
    check(2, 12'h226);
    check(3, 12'h325);
    check(4, 12'h347);
    check(5, 12'h345);
    check(6, 12'h343);
    check(7, 12'h344);
    unique0 casex (a) 3'b0xx: errors++; endcase
    if (errors == 0) $display("PASSED");
    else $fatal(1);
  end
endmodule
