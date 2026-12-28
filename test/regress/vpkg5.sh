set -xe

# Variables of packages in the shell and with several files and libraries

cat >p1.sv <<'EOT'
package p;
  int cnt = 1;
endpackage
module m1;
  initial #1 begin p::cnt++; $display("m1 %0d", p::cnt); end
endmodule
EOT

cat >p2.sv <<'EOT'
int u = 7;
package p;
  int cnt = 100;
  function int up(int k);
    cnt += k;
    return cnt;
  endfunction
endpackage
module other;
  initial #3 $display("other %0d %0d", p::cnt, $unit::u);
endmodule
module m2;
  m1 u1 ();
  initial #2 $display("m2 %0d", p::up(1));
endmodule
EOT

nvc --work=lib1 -a p1.sv
nvc --work=lib2 -a p2.sv

cat >run.tcl <<'EOT'
puts [lsort [find signals -r *]]
puts "[examine /p/cnt] [examine /p_lib1/cnt]"
run
puts "[examine /p/cnt]"
restart
puts "[examine /p/cnt]"
force /p/cnt 101
run
EOT
nvc --work=lib2 --map=lib1:lib1 -e m2 --do run.tcl > out 2>&1 || (cat out; false)
cat out
grep "/p/cnt /p_lib1/cnt" out
[ "$(grep -c 'm1 2' out)" = 2 ]
grep "m2 101" out
grep "^0*1100101$" out
grep "^0*1100100$" out
grep "m2 5" out

nvc --work=lib2 --map=lib1:lib1 -e m2

# Each package is one scope of the waveform
nvc --work=lib2 --map=lib1:lib1 -r --wave=m2.vcd --format=vcd m2
grep "scope module p " m2.vcd
grep "scope module p_lib1 " m2.vcd

# Two units at the top use the same variable
nvc --work=lib2 --map=lib1:lib1 -e m2 other -r > out 2>&1
grep "other 101 7" out

# One compilation unit for all files
cat >f1.sv <<'EOT'
module m3;
  int a;
endmodule
EOT
cat >f2.sv <<'EOT'
int k = 3;
module m3;
  initial $display("m3 %0d", $unit::k);
endmodule
EOT
cat >f3.sv <<'EOT'
module m4;
  m3 u ();
  initial #1 $display("m4 %0d", k);
endmodule
EOT
nvc -a --single-unit f1.sv f2.sv f3.sv
nvc -e m4
nvc -r m4 > out 2>&1
grep "m3 3" out
grep "m4 3" out

# Breakpoint in a function of a package
printf 'breakpoint add p2.sv:5\nrun\nputs [stack]\n' \
  | nvc --work=lib2 --map=lib1:lib1 -e m2 -i > out 2>&1
cat out
grep "LIB2.P.up" out

# Errors
cat >e1.sv <<'EOT'
package pe;
  int e = h();
  function int h();
    return e + 1;
  endfunction
endpackage
module m5;
  initial $display("%0d", pe::e);
endmodule
EOT
nvc -a e1.sv
! nvc -e m5 > out 2>&1
grep "the initial value of 'e' depends on the variable itself" out

cat >e2.sv <<'EOT'
package pn;
  wire w;
endpackage
EOT
! nvc -a e2.sv > out 2>&1
grep "net 'w' cannot be declared in a package" out
