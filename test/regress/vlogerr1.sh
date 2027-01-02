set -xe

# Each of these breaks a rule of the language
check() {
  cat >t.sv
  if nvc -a t.sv -e --no-save t 2>out.txt; then
    echo "not reported: $1"
    exit 1
  fi
  grep "Error: .*$1" out.txt
}

check "cannot be a dynamic array or queue" <<'END'
module t; struct packed { int q[$]; } s; endmodule
END
check "cannot have a real type" <<'END'
module t; typedef union packed { real r; } u_t; u_t u; endmodule
END
check "the base type of an enumeration" <<'END'
module t; typedef bit [1:0][1:0] b_t; enum b_t { A } e; endmodule
END
check "the base type of an enumeration" <<'END'
module t; typedef real b_t; enum b_t { A } e; endmodule
END
check "enum name 'b' has no value" <<'END'
module t; enum bit [1:0] { a = -1, b } e; endmodule
END
check "does not fit in the 4 bits" <<'END'
module t; enum logic [3:0] { a = 'b0xxxxx } e; endmodule
END
check "cannot have unknown bits" <<'END'
module t; localparam integer L = 32'b01x; logic [L:0] v; endmodule
END
check "cannot have a class type" <<'END'
module t; class c; endclass wire c w; endmodule
END
check "timing check cannot be negative" <<'END'
module t; wire c; specify $width(posedge c, -1); endspecify endmodule
END
check "timing check cannot be negative" <<'END'
module t; wire c, d; specify $setup(d, posedge c, -5); endspecify endmodule
END
check "can only appear once" <<'END'
module m(input a); endmodule
module t; wire a; m u(.*, .*); endmodule
END
check "constructor cannot have an expression" <<'END'
module t; class c; function new; return this; endfunction endclass endmodule
END
check "duplicate declaration of 'v'" <<'END'
module t; class c; int v; typedef int v; endclass endmodule
END
check "the handle 'this' cannot be modified" <<'END'
module t;
  class c;
    function void f(c x); void'($cast(this, x)); endfunction
  endclass
endmodule
END
check "cannot be used in a concatenation" <<'END'
module t; class c; endclass c x; int i; initial {i, x} = 1; endmodule
END
check "a string cannot be used as an index" <<'END'
module t; string s = "ab", i = "c"; byte b = s[i]; endmodule
END
check "cannot be real" <<'END'
module t; logic [7:0] v = $signed(1.0); endmodule
END
check "connected to a bidirectional terminal" <<'END'
module t; reg a, b, c; tranif0(a, b, c); endmodule
END
check "automatic variable 'l' cannot be used" <<'END'
module t; reg g; task automatic a; reg l; force g = l; endtask endmodule
END
check "automatic variable 'l' cannot be used" <<'END'
module t; reg g; task automatic a(input l); assign g = l; endtask endmodule
END

check "type parameter 'T' must be a class" <<'END'
module t #(parameter type class T = int); endmodule
END
check "type parameter 'T' must be an enumeration" <<'END'
typedef enum { A } e_t;
module s #(parameter type enum T = e_t); endmodule
module t; s #(.T(int)) u(); endmodule
END

# The limits of these can be negative and a constructor can return
cat >ok.sv <<'END'
module ok #(parameter A = 1, localparam B = 2, int C = 3) ();
  wire c, d;
  class k;
    function new(int i); if (i < 0) return; endfunction
  endclass
  specify $setuphold(posedge c, d, -5, 10); endspecify
  enum logic [1:0] { x = 'x, y = 1 } e;
endmodule
module top; ok #(.A(4)) u(); endmodule
END
nvc -a ok.sv -e --no-save top

# localparam applies to the names after it
cat >lp.sv <<'END'
module lp #(parameter A = 1, localparam B = 2, int C = 3) (); endmodule
module top; lp #(.C(4)) u(); endmodule
END
! nvc -a lp.sv -e --no-save top
