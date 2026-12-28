set -xe

# A unit that replaces one with the same name can use units which are
# analysed later in the same run

cat >a.sv <<'EOT'
module m1;
  int a;
endmodule
EOT
cat >b.sv <<'EOT'
typedef int my_t;
module m1;
  my_t b;
endmodule
module top;
  m1 u ();
  initial $display("done");
endmodule
EOT

nvc -a a.sv b.sv
nvc -e top -r > out 2>&1
grep done out
