set -e

# Messages for names of block variables, port expressions and events

cat >hierauto.sv <<'EOF'
module hierauto;
   initial begin : b
      automatic int n = 1;
      n = 2;
   end
   initial #1 $display("%0d", hierauto.b.n);   // Error
endmodule
EOF

cat >hiernone.sv <<'EOF'
module hiernone;
   initial begin : b
      int n;
      n = 2;
   end
   initial #1 $display("%0d", hiernone.b.m);   // Error
endmodule
EOF

cat >portnone.sv <<'EOF'
module portnone(.p({a, b}), c[1:0]);           // Error
   input a;
   input [1:0] c;
endmodule
EOF

cat >paramvar.sv <<'EOF'
module paramvar1 #(parameter P = 1) (output o);
   assign o = P;
endmodule
module paramvar;
   int d;
   wire o;
   paramvar1 #(d) u(o);                        // Error
endmodule
EOF

cat >autoevent.sv <<'EOF'
module autoevent;
   task automatic t;
      event e;                                 // Warning
      fork #1 -> e; @e; join
   endtask
   initial t;
endmodule
EOF

cat >portdup.sv <<'EOF'
module portdup1(.p(a), .p(b));                 // Error
   input a, b;
endmodule
module portdup2(a, .a(b));                     // Error
   input a, b;
endmodule
module portdup3(.a({b}), a);                   // Error
   input a, b;
endmodule
module portdup4(.p(a), a, a, .q(b), {c}, {c}); // OK
   input a, b, c;
endmodule
module portdir(logic [3:0] a, b);              // Warning
endmodule
EOF

cat >unithide.sv <<'EOF'
int value = 1;
module unithide1(input int value);
endmodule
module unithide;
   parameter type value = logic;
   unithide1 u(.*);                            // Error
endmodule
EOF

for t in hierauto hiernone paramvar unithide; do
   nvc --messages=compact -a $t.sv
   ! nvc --messages=compact -e $t 2>$t.txt
done
! nvc --messages=compact -a portnone.sv 2>portnone.txt
! nvc --messages=compact -a portdup.sv 2>portdup.txt
nvc --messages=compact -a autoevent.sv -e autoevent -r 2>autoevent.txt

cat hierauto.txt hiernone.txt paramvar.txt unithide.txt portnone.txt \
    portdup.txt autoevent.txt \
    | sed -e '/^debug:/d' -e 's/^[^ ]*[.]sv:/:/' >out.txt
diff -u $TESTDIR/regress/gold/syntax14.txt out.txt
