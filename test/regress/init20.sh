set -e

# System task called by the initial value of a variable when the design was
# elaborated by another command

cat >t.sv <<EOF
module t;
   class c;
      int n;
      function new(int k); n = k; \$display("new %0d", k); endfunction
   endclass
   c x = new(5);
   initial \$display("n=%0d", x.n);
endmodule
EOF

nvc -a t.sv -e --no-save t -r t >out1
nvc -a t.sv
nvc -e t
nvc -r t >out2

cat out1 out2
grep -q "^n=5" out1
grep -q "^n=5" out2
