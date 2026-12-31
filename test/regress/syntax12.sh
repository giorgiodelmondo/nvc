set -e

# Errors found when Verilog source is analysed

cat >enumbase.sv <<'EOF'
module enumbase;
   typedef logic T1[];
   typedef logic T2[4];
   typedef logic T3[$];
   enum T1 { A } a;                          // Error
   enum T2 { B } b;                          // Error
   enum T3 { C } c;                          // Error
endmodule
EOF

cat >nbassign.sv <<'EOF'
module nbassign;
   task automatic put(output logic [3:0] a);
      a <= 1;                                // Error
   endtask
endmodule
EOF

cat >distask.sv <<'EOF'
package pack;
   task run;
      forever #1;
   endtask
endpackage

module distask;
   initial disable run;                      // Error
endmodule
EOF

! nvc --messages=compact -a enumbase.sv 2>enumbase.txt
! nvc --messages=compact -a nbassign.sv 2>nbassign.txt
! nvc --messages=compact -a distask.sv 2>distask.txt

cat enumbase.txt nbassign.txt distask.txt | sed -e 's/^[^ ]*[.]sv:/:/' >out.txt
diff -u $TESTDIR/regress/gold/syntax12.txt out.txt
