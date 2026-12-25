module vreturn1;
  // No path reaches the end of these functions
  function automatic int f(input logic [7:0] op);
    case (op)
      1: return 1;
      2, 3: return 2;
      default: return 4;
    endcase
  endfunction

  function automatic int g(input logic [7:0] op);
    if (op == 1) return 3;
    else begin
      if (op == 2) return 5;
      else return 6;
    end
  endfunction

  function int h(input logic [7:0] op);
    case (op)
      1: begin h = 7; return h; end
      default: return g(op);
    endcase
    h = 100;
  endfunction

  localparam int P = f(3);

  initial begin
    if (P != 2) $display("FAILED 1: %0d", P);
    else if (f(1) != 1 || f(2) != 2 || f(9) != 4) $display("FAILED 2");
    else if (g(1) != 3 || g(2) != 5 || g(3) != 6) $display("FAILED 3");
    else if (h(1) != 7 || h(2) != 5) $display("FAILED 4");
    else $display("PASSED");
  end
endmodule
