// A member that the structure does not have in a generate block which is not
// part of the instance
package member11_pkg;
  typedef struct packed { logic [3:0] a, b; } s_t;
endpackage

module sub #(parameter bit F = 0, parameter int N = 1)
   (input member11_pkg::s_t s, output logic [3:0] o);
  import member11_pkg::*;

  if (F) begin : full
    logic [3:0] k;
    always_comb
      for (int j = 0; j < 2; j++)
        if (s.key[j].qe) k = s.key[j].q;
    assign o = k ^ s.zz.y;
  end
  else begin : part
    assign o = s.a + s.b;
  end

  case (N)
    1: begin : one
      wire q = ^s.b;
    end
    2: begin : two
      wire q = ^s.c;
    end
    default: begin : other
      wire q = s.d[1];
    end
  endcase
endmodule

module member11;
  member11_pkg::s_t s = 8'h23;
  wire [3:0] o;
  sub u(s, o);

  initial begin
    #1;
    if (o !== 5 || u.one.q !== 0) $fatal(1, "%0d %b", o, u.one.q);
    s = 8'h71;
    #1;
    if (o !== 8 || u.one.q !== 1) $fatal(1, "%0d %b", o, u.one.q);
    $display("PASSED");
  end
endmodule
