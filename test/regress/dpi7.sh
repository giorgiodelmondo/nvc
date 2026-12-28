set -xe

cat >dpi7.sv <<'EOT'
`timescale 1ns/1ns
package dpi7_pack;
  import "DPI-C" function int dpi4_next();
  int start = dpi4_next();
endpackage

module dpi7_sub(input int a, output int y);
  import "DPI-C" function int dpi1_add(int a, int b);
  assign y = dpi1_add(a, 1);
endmodule

module dpi7;
  import dpi7_pack::*;
  import "DPI-C" function chandle dpi1_chandle(chandle a, output chandle b, inout chandle c);
  import "DPI-C" function void dpi3_index(inout int a[]);
  import "DPI-C" context function string dpi4_scope();
  int a = 1, y, n, d[], arr[2];
  chandle h, g, ch[2];
  struct { chandle c; int n; } st;
  string s;
  dpi7_sub u(a, y);
  initial begin
    n = start;
    st.n = 4;
    #1 a = 41;
    s = dpi4_scope();
    d = '{1, 2};
    dpi3_index(d);
    dpi3_index(arr);
    #1 void'(dpi1_chandle(null, g, h));
    st.c = h;
    #1;
  end
endmodule
EOT

cat >dpi7.tcl <<'EOT'
proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc expect_match {script pattern} {
    set actual [uplevel 1 $script]
    if {![string match $pattern $actual]} {
        return -code error "$script returned '$actual'"
    }
}

proc bin {n} { format %032b $n }

set zero [string repeat 0 64]

for {set i 1} {$i <= 3} {incr i} {
    # The C code is not loaded again
    expect {examine /h} $zero
    run 2 ns
    expect {examine /n} [bin $i]
    expect {examine /y} [bin 42]
    expect {examine /s} dpi7
    expect {examine /d} {'{1,102}}
    run
    expect_match {examine /h} *1*
    expect {examine /g} $zero
    expect_match {find objects -json -value /} {{"v":1*"type":"chandle"*}}
    expect_match {find objects -json -value -r *} {{"v":1*"name":"h"*"type":"chandle"*}}
    expect_match {examine -all -json /} {{"v":1*}}
    expect_match {find regions -json -r *} {{"v":1*}}
    expect_match {describe -json /h} {{"v":1*"type":"chandle"*}}
    expect_match {describe -json /ch} {{"v":1*"type":"chandle *0:1*"*}}
    expect_match {describe -json /st} {{"v":1*"type":"struct"*}}
    if {$i < 3} restart
}
EOT

LIB=$(echo $(dirname $(command -v nvc))/../lib/dpi_test.so*)

nvc -a dpi7.sv -e dpi7
nvc --dpi-lib=$LIB --do dpi7 dpi7.tcl

# The functions may also be in a plugin
nvc -r --dpi-lib=$LIB dpi7
nvc --load=$LIB -r dpi7

# The extension of the file is optional
cp $LIB dpi7_copy.so
nvc -r --dpi-lib=./dpi7_copy dpi7

! nvc -r --dpi-lib=missing dpi7 2>err1.log
grep "cannot find library missing" err1.log

! nvc -r --dpi-lib=dpi7.sv dpi7 2>err2.log
grep "cannot load library" err2.log

! nvc --do dpi7 dpi7.tcl 2>err3.log
grep "imported C function dpi4_next was not found" err3.log
grep "use the --dpi-lib option" err3.log
