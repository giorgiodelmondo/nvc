set -e

# Verilog names and operands which cannot be used in an expression

cat >badexpr.sv <<'EOF'
module badexpr1;
   class base; endclass
   base b;
   wire out;
   logic s;
   int i;
   parameter p = 2'b01 ==? 0.0;             // Error
   and a1 (out, 1'b1, 1'b1);
   initial begin
      $display("%0d", a1);                  // Error
      i = (s ? 5 : null) == 5;              // Error
      i = (s ? b : 5) == null;              // Error
   end
endmodule
EOF

cat >genvar.sv <<'EOF'
module genvar10;
   genvar g, h;
   for (h = 0; h < 2; h = h + 1) initial ;
   for (h = 0; h < 2; h = h + 1) initial ;   // OK
   for (g = 0; g < 2; g = g + 1)
      for (g = 3; g < 4; g = g + 1)         // Error
         initial $display("%0d", g);
endmodule
EOF

! nvc --messages=compact -a badexpr.sv 2>badexpr.txt
! nvc --messages=compact -a genvar.sv 2>genvar.txt

cat badexpr.txt genvar.txt | sed -e 's/^[^ ]*[.]sv:/:/' >out.txt
diff -u $TESTDIR/regress/gold/syntax11.txt out.txt
