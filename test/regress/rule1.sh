set -e

# Broken rules of Verilog are warnings and only errors with --strict

n=0
check() {  # message, source from standard input
  n=$((n + 1))
  cat >t$n.sv
  nvc --work=w$n -a t$n.sv -e --no-save t >log 2>&1 || { cat log; exit 1; }
  grep -q "Warning: .*$1" log || { echo "no warning: $1"; cat log; exit 1; }
  if nvc --strict --work=s$n -a t$n.sv -e --no-save t >log 2>&1; then
    echo "accepted with --strict: $1"; exit 1
  fi
  grep -q "Error: .*$1" log || { echo "no error: $1"; cat log; exit 1; }
}

check "number 0'd0 should not be zero" <<'END'
module t; initial $display("%d", 0'd0); endmodule
END
check "value of an attribute should be constant" <<'END'
module t; reg r; (* a = r *) wire w; endmodule
END
check "number in a concatenation should have a size" <<'END'
module t; wire [39:0] w = {8'd1, 5}; endmodule
END
check "operator should have only one operand" <<'END'
module t; wire a, b, c = a ~& b; endmodule
END
check "target of a procedural continuous assignment" <<'END'
module t; reg [3:0] r; initial assign r[1] = 1'b1; endmodule
END
check "delayed signal of a timing check should be a net" <<'END'
module t(input d, c);
  reg dd, dc;
  specify $setuphold(posedge c, d, 1, 1, , , , dc, dd); endspecify
endmodule
END
check "reference event of \$period should have an edge" <<'END'
module t(input c); specify $period(c, 5); endspecify endmodule
END
check "should have a cast to be" <<'END'
module t;
  typedef enum logic [1:0] {A, B} e_t;
  e_t e;
  initial e = 1;
endmodule
END
check "the number has 3 bits but the base type of the enumeration has 2" <<'END'
module t; typedef enum logic [1:0] {A = 3'd1, B} e_t; e_t e; endmodule
END
check "should have equivalent types but only one" <<'END'
module t; int a[2]; integer b[2]; initial a = b; endmodule
END
check "should not be declared again with an integer type" <<'END'
module t(o); output [31:0] o; integer o; endmodule
END
check "net 'w' should have a data type with the values x" <<'END'
module t; wire bit w; endmodule
END
check "should not be used in the arguments of \$monitor" <<'END'
module t;
  task automatic f(input int i); $monitor("%d", i); endtask
  initial f(1);
endmodule
END
check "should not be used by a system task which prints at the end" <<'END'
module t;
  task automatic f; int i; i = 1; $strobe("%d", i); endtask
  initial f;
endmodule
END
check "task 'f' should not be called in a final procedure" <<'END'
module t; task f; $display("f"); endtask final f; endmodule
END
check "virtual interfaces should be compared with" <<'END'
interface i; endinterface
module t; virtual i a, b; initial $display(a === b); endmodule
END
check "argument of \$bits should not be a real value" <<'END'
module t; initial $display($bits(1.0)); endmodule
END
check "is declared after it was used in this scope" <<'END'
package p; int x = 1; endpackage
module t;
  import p::*;
  initial $display(x);
  int x = 2;
endmodule
END
check "has the same name as function 'f'" <<'END'
module t;
  function void f; begin : f int x; x = 1; end endfunction
endmodule
END
check "duplicate assertion label 'l'" <<'END'
module t(input a);
  always_comb begin l: assert (a); l: assert (!a); end
endmodule
END
check "does not have the range which is given here" <<'END'
module t;
  task f; input x; reg [3:0] x; $display(x); endtask
endmodule
END
check "terminals of a parallel path should have the same width" <<'END'
module t(input [3:0] a, output [1:0] y);
  specify (a => y) = 1; endspecify
  assign y = a[1:0];
endmodule
END
check "class 'c' has parameters and should be followed by #()" <<'END'
module t;
  class c #(int n = 4); static int v = n; endclass
  initial $display("%d", c::v);
endmodule
END
check "zeros are added on the right" <<'END'
module t;
  typedef logic [15:0] w_t;
  logic [7:0] a = 8'h12;
  initial $display("%h", w_t'({<<4{a}}));
endmodule
END

# Only reported with --strict

cat >p.sv <<'END'
module u; parameter P; endmodule
module v #(parameter int P); endmodule
module t;
  parameter a = 1;
  if (1) begin : g
    localparam b = a;
    localparam a = 2;
  end
  u #(.P(1)) i();
  v #(.P(1)) j();
  reg [32'hffffffff:0] r;
  int q[$] = {1, 2, 3};
  initial q = {q, 4};
endmodule
END
nvc -a p.sv -e --no-save t >log 2>&1
[ ! -s log ] || { cat log; exit 1; }
if nvc --strict --work=p -a p.sv >log 2>&1; then exit 1; fi
grep -q "parameter 'P' which is not in the parameter port list" log
sed -i 's/parameter P;/parameter P = 1;/' p.sv
if nvc --strict --work=p -a p.sv -e t >log2 2>&1; then exit 1; fi
grep -q "the bound 4294967295 of the range is taken as -1" log2
[ $(grep -c "Error: " log) = 1 ] || { cat log; exit 1; }
