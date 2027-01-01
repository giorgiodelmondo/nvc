set -e

# Messages for Verilog source which is not supported or not valid

cat >portdims.sv <<'EOF'
module portdims(a, b);
   input [3:0] a;
   output [3:0] b [0:1];
   reg [3:0] b;                             // Error
endmodule
EOF

cat >killself.sv <<'EOF'
module killself;
   process p;
   function void stop();
      p.kill();
   endfunction
   initial begin
      p = process::self();
      stop();                               // Error
   end
endmodule
EOF

cat >forkcall.sv <<'EOF'
package forkcall_pkg;
   function automatic void inner();
      fork #1; join_none                    // Error
   endfunction
   function automatic void outer();
      inner();
   endfunction
endpackage
module forkcall;
   initial forkcall_pkg::outer();
endmodule
EOF

for t in killself forkcall; do
   nvc --messages=compact -a $t.sv
   ! nvc --messages=compact -e --no-save $t -r 2>$t.txt
   echo "$t"
   sed -e '/^debug:/d' -e 's/^[^ ]*[.]sv:/:/' $t.txt
done >run.txt

for t in portdims; do
   ! nvc --messages=compact -a $t.sv 2>$t.txt
   echo "$t"
   sed -e '/^debug:/d' -e 's/^[^ ]*[.]sv:/:/' $t.txt
done >out.txt

cat run.txt >>out.txt

diff -u $TESTDIR/regress/gold/syntax15.txt out.txt
