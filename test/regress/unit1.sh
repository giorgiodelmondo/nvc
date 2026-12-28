set -xe

# Declarations outside modules in several files, IEEE 1800-2023 section 3.12.1

cat >a.sv <<'EOF'
`timescale 1ns/1ps
`default_nettype none
typedef enum logic [1:0] { IDLE, RUN } state_t;
parameter int W = 8;
function automatic int twice(int x);
  return x * 2;
endfunction
module lower (output var int w);
  initial w = W;
endmodule
EOF

cat >b.sv <<'EOF'
parameter int W = 16;
module top;
  int w;
  lower u (w);
  initial #1 $display("%0d %0d", w, W);
endmodule
EOF

# Each file is a compilation unit

nvc -a a.sv b.sv -e top -r top >out.txt
grep "^8 16$" out.txt

nvc --work=lib2 -a b.sv
nvc --work=lib2 -a a.sv
nvc --work=lib2 -a b.sv -e top -r top >out.txt
grep "^8 16$" out.txt

cat >c.sv <<'EOF'
parameter int V = twice(W);
module user (output var state_t s, output var int v);
  initial begin
    s = RUN;
    v = V + W;
  end
endmodule
EOF

if nvc --work=lib3 -a a.sv c.sv >out.txt 2>&1; then exit 1; fi
grep "no visible declaration for 'W'" out.txt

# All files are one compilation unit

cat >d.sv <<'EOF'
function int thrice(int x);
  return twice(x) + x;
endfunction
module top2;
  state_t s;
  int v;
  user u (s, v);
  initial #1.5 $display("%s %0d %0d %0t", s.name(), v, thrice(W), $realtime);
endmodule
EOF

nvc --work=lib4 -a --single-unit a.sv c.sv d.sv -e top2 -r top2 >out.txt
cat out.txt
grep "^RUN 24 24 1500$" out.txt
nvc --work=lib4 -e top2 -r top2 >out.txt
grep "^RUN 24 24 1500$" out.txt

if nvc --work=lib5 -a --single-unit a.sv b.sv >out.txt 2>&1; then exit 1; fi
grep "duplicate declaration of 'W'" out.txt

echo 'function int bad(int x); return nofunc(x); endfunction' >e.sv
echo 'module m; endmodule' >f.sv
if nvc --work=lib6 -a --single-unit e.sv f.sv >out.txt 2>&1; then exit 1; fi
grep "no visible declaration for 'nofunc'" out.txt
