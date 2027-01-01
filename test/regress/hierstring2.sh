set -xe

cat >sub.sv <<EOF
module sub;
  int n = 5;
  function int get();
    return n;
  endfunction
endmodule
EOF

cat >top1.sv <<EOF
module top1;
  sub u ();
  string s;
  initial s = u.n;
endmodule
EOF

cat >top2.sv <<EOF
module top2;
  sub u ();
  string s;
  initial s = u.get();
endmodule
EOF

nvc -a sub.sv top1.sv top2.sv

! nvc -e top1 -r 2>err1
grep "a cast is needed to convert this value to a string" err1

! nvc -e top2 -r 2>err2
grep "a cast is needed to convert this value to a string" err2
