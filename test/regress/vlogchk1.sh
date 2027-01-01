set -e

# Verilog source which is not valid

check () {
  ! nvc -a $1.sv -e $1 -r $1 >$1.log 2>&1
  cat $1.log
  grep -F "$2" $1.log
  # There must be a message and not an internal error
  ! grep -E "Registers|Caught" $1.log
}

cat >uwire2.sv <<'EOF'
module uwire2;
   uwire [3:0] c;
   assign c[2:0] = 1;
   assign c[3:2] = 1;                       // Error
endmodule
EOF

check uwire2 "net 'c' is driven by a continuous assignment"

cat >ffnone.sv <<'EOF'
module ffnone;
   logic y;
   always_ff begin                          // Error
      y = 1'b0;
   end
endmodule
EOF

check ffnone "an always_ff procedure must have an event control"

cat >dupkey.sv <<'EOF'
module dupkey;
   struct packed { logic [3:0] a, b; } s;
   int v[3];
   initial begin
      s = '{a: 1, a: 2, b: 3};              // Error
      v = '{1: 1, default: 2, 1: 3};        // Error
      v = '{default: 1, default: 2};        // Error
   end
endmodule
EOF

check dupkey "assignment pattern has more than one value for the same key"
grep -F "more than one value for default" dupkey.log

cat >enumrange.sv <<'EOF'
module enumrange;
   enum bit [4:0] { A = 100 } x;            // Error
   enum bit [1:0] { B = 3, C } y;           // Error
   enum bit signed [1:0] { D = -2, E, F, G } z;   // OK
endmodule
EOF

check enumrange "value 100 of enum name 'A' does not fit in the 5 bits"
grep -F "enum name 'C' has no value" enumrange.log

cat >enumparam.sv <<'EOF'
module enumparam_sub;
   parameter W = 2;
   typedef enum logic [W-1:0] { P = 3, Q } t;
   t q;
endmodule
module enumparam;
   enumparam_sub #(3) u1 ();                // OK
   enumparam_sub #(2) u2 ();                // Error
endmodule
EOF

check enumparam "value 4 of enum name 'Q' does not fit in the 2 bits"

cat >funcname.sv <<'EOF'
module funcname;
   function integer f(input integer value);
      integer f;                            // Error
      f = value;
   endfunction
endmodule
EOF

check funcname "duplicate declaration of 'f'"

cat >mixconn.sv <<'EOF'
module mixconn_sub (input a, b, c);
endmodule
module mixconn;
   wire x, y, z;
   mixconn_sub u (.a(x), y, .c(z));         // Error
   mixconn_sub v (x, .b(y), .c(z));         // Warning
endmodule
EOF

check mixconn "an ordered port connection cannot follow a named one"
grep -F "named and ordered port connections should not be mixed" mixconn.log

cat >staticlife.sv <<'EOF'
module staticlife;
   class c;
      task static t;                        // Error
      endtask
      static task s;                        // OK
      endtask
   endclass
endmodule
EOF

check staticlife "a method of a class cannot have static lifetime"

cat >constport.sv <<'EOF'
module constport_sub (output integer x);
   assign x = 20;
endmodule
module constport;
   const integer x = 10;
   constport_sub u (.x(x));                 // Error
endmodule
EOF

check constport "'x' cannot be driven by continuous assignment from port"

cat >externsig.sv <<'EOF'
package externsig_pkg;
   class c;
      localparam W = 4;
      typedef logic [W-1:0] word_t;
      extern function int f1(int a, word_t b = 0);
      extern function void f2(int a);
      extern task t1(int a);
      extern task t2(input int a);
      extern function word_t f3(logic [7:0] x[]);
   endclass
   function int c::f1(int a, word_t b);     // OK
      return a + b;
   endfunction
   function void c::f2(byte a);             // Error
   endfunction
   task c::t1(int a, int b);                // Error
   endtask
   task c::t2(output int a);                // Error
   endtask
   function c::word_t c::f3(logic [7:0] x[]);   // OK
      return x[0];
   endfunction
endpackage
module externsig;
endmodule
EOF

check externsig "the type of an argument is not the same as in the extern declaration of 'f2'"
grep -F "number of arguments is not the same as in the extern declaration of 't1'" externsig.log
grep -F "direction of an argument is not the same as in the extern declaration of 't2'" externsig.log
! grep -E "'f1'|'f3'" externsig.log

# These are accepted with a warning

warning () {
  nvc -a $1.sv -e $1 -r $1 >$1.log 2>&1
  cat $1.log
  grep -F "$2" $1.log
}

cat >warnings.sv <<'EOF'
module warnings_sub (x, n, c);
   output x;
   input [1:0] n;
   input c;
   reg [7:0] x;                             // Warning
   wire [3:0] w;
   assign w[n] = c;                         // Warning
endmodule
module warnings;
   parameter W = 9;
   typedef enum { A, B } e_t;
   typedef enum { C, D } f_t;
   wire [7:0]  x;
   wire [15:0] r;
   e_t e[2];
   int v = 1;
   logic q1, q2, clk;
   always_ff begin
      q1 <= 1;
      @(posedge clk);                       // Warning
   end
   always_ff @(posedge clk) begin
      #1 q2 <= 1;                           // Warning
   end
   warnings_sub u (x, 2'd1, 1'b1);
   assign r = {(W-16){8'b0}};               // Warning
   wire [7:0] z = W > 16 ? {(W-16){1'b0}} : x;   // OK
   function e_t f;
      input e_t i;
      return 1;                             // Warning
   endfunction
   task t(ref int i);                       // Warning
      i = 2;
   endtask
   initial begin
      e[1] = 1;                             // Warning
      e[0] = f(C);                          // Warning
      t(v);
      if (v != 2) $fatal;
   end
endmodule
EOF

warning warnings "the declaration of port 'x' does not have the range"
grep -F "the index of a net which is the target" warnings.log
grep -F "the replication count -7 is negative" warnings.log
grep -F "an integer value should have a cast to be the result of 'f'" warnings.log
grep -F "'t' should be declared automatic" warnings.log
grep -F "an integer value should have a cast to be assigned to 'e'" warnings.log
grep -F "a value of another enumerated type should have a cast" warnings.log
grep -F "should not contain timing controls after the event control" warnings.log
grep -F "should start with an event control" warnings.log

# These are valid

cat >nowarn.sv <<'EOF'
module nowarn_sub (.p({a, b}));
   output a;
   output [1:0] b;
   assign a = 1, b = 2;
endmodule
module nowarn;
   wire [7:0] p;
   wire [2:0] c;
   assign p[$bits(c)-1:0] = 5;
   assign p[$left(c)+1] = 0;
   nowarn_sub u (.p(c));
endmodule
EOF

nvc -a nowarn.sv -e nowarn -r nowarn >nowarn.log 2>&1
cat nowarn.log
if grep -q "Warning" nowarn.log; then exit 1; fi
