// The missing members are an error when their blocks are used
module sub #(parameter bit F = 0, parameter int N = 1)
   (input struct packed { logic [3:0] a, b; } s, output logic [3:0] o);
  if (F) begin : full
    assign o = s.zz;
  end
  else begin : part
    assign o = s.a + s.b;
  end

  case (N)
    1: begin : one
      wire q = ^s.b;
    end
    default: begin : other
      wire q = s.d[1];
    end
  endcase
endmodule

module member12;
  wire [3:0] o1, o2;
  sub #(1, 1) u1(8'h23, o1);
  sub #(0, 2) u2(8'h23, o2);
endmodule
