set -e

# Errors in the use of names, classes, generate loops and final procedures

n=0
check() {  # message, source from standard input
  n=$((n + 1))
  cat >t$n.sv
  if nvc --work=w$n -a t$n.sv -e --no-save t >log 2>&1; then
    echo "accepted: $1"; exit 1
  fi
  grep -q "Error: .*$1" log || { echo "no error: $1"; cat log; exit 1; }
}

check "duplicate declaration of 'A'" <<'END'
module t;
  class c;
    int A;
    enum {A, B} e;
  endclass
endmodule
END
check "must change genvar 'i'" <<'END'
module t;
  genvar i, j;
  for (i = 0; i < 2; j = j + 1) begin : g end
endmodule
END
check "enum names 'A' and 'B' both have value 1" <<'END'
module t; enum {A = 1, B = 1} e; endmodule
END
check "non-blocking assignment in a final procedure" <<'END'
module t; int x; final x <= 1; endmodule
END
check "default value of port 'i' must be constant" <<'END'
module t(input r, input i = r); endmodule
END
check "replication cannot be connected to inout port 'p'" <<'END'
module s(inout [3:0] p); endmodule
module t; wire w; s u(.p({4{w}})); endmodule
END
check "cannot be exported from another package" <<'END'
package p; int x; endpackage
package q; import p::*; int x; export p::x; endpackage
module t; endmodule
END
