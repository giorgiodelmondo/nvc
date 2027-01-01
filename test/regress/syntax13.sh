set -e

# Messages for Verilog source which is not supported or not valid

cat >samename.sv <<'EOF'
package samename;
   parameter P = 1;
endpackage
module samename;                            // Error
endmodule
EOF

cat >packinst.sv <<'EOF'
package packinst1;
   parameter P = 1;
endpackage
module packinst;
   packinst1 u();                           // Error
endmodule
EOF

cat >indexkey.sv <<'EOF'
module indexkey;
   struct packed { logic [3:0] a, b; } s;
   initial s = '{0: 4'h1, default: 4'h2};   // Error
endmodule
EOF

cat >randself.sv <<'EOF'
class randself;
   rand int x;
   function int go();
      return randomize();                   // Error
   endfunction
endclass
EOF

cat >hugetype.sv <<'EOF'
module hugetype;
   logic [65535:0][65536:0] b;              // Error
endmodule
EOF

cat >hugearray.sv <<'EOF'
module hugearray;
   bit [7:0] m[65536][65536];               // Error
endmodule
EOF

cat >hugelocal.sv <<'EOF'
module hugelocal;
   initial begin
      automatic bit m[65536][65536];        // Error
      $display("%b", m[0][0]);
   end
endmodule
EOF

cat >hugeunused.sv <<'EOF'
module hugeunused #(parameter P = 0);
   if (P) logic [65535:0][65536:0] b;       // Not elaborated
   initial $display("unused");
endmodule
EOF

cat >forknull.sv <<'EOF'
module forknull;
   class C;
      int v;
   endclass
   C c;
   initial fork #(c.v); join                // Error
endmodule
EOF

! nvc --messages=compact -a samename.sv 2>samename.txt
nvc --messages=compact -a packinst.sv
! nvc --messages=compact -e packinst 2>packinst.txt
! nvc --messages=compact -e packinst1 2>packinst1.txt
! nvc --messages=compact -a indexkey.sv 2>indexkey.txt
! nvc --messages=compact -a randself.sv 2>randself.txt
for t in hugetype hugearray hugelocal; do
   nvc --messages=compact -a $t.sv
   ! nvc --messages=compact -e --no-save $t -r 2>$t.txt
done
nvc -a hugeunused.sv -e hugeunused -r 2>&1 | grep unused
nvc --messages=compact -a forknull.sv -e forknull
! nvc --messages=compact -r forknull 2>forknull.txt

cat samename.txt packinst.txt packinst1.txt indexkey.txt randself.txt \
    hugetype.txt hugearray.txt hugelocal.txt forknull.txt \
    | sed -e '/^debug:/d' -e 's/^[^ ]*[.]sv:/:/' >out.txt
diff -u $TESTDIR/regress/gold/syntax13.txt out.txt
