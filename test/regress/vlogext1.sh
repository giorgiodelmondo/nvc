set -e

# The language of a file whose extension is not that of a source file is found
# from what it contains

nvc --version >/dev/null
printf '/* a cell */ \n`timescale 1ns/1ps\nmodule c1(output o); assign o = 1; endmodule\n' >c1.vlib
printf '// comment\nmodule c2(output o); reg do = 1; assign o = do; endmodule\n' >c2.vh
printf 'module c3(output logic o); assign o = 1; endmodule\n' >c3.svh
printf -- '-- comment\nentity e4 is end entity;\narchitecture a of e4 is begin end architecture;\n' >e4.src
printf 'primitive c5(o, a); output o; input a; table 0 : 1; 1 : 0; endtable endprimitive\n' >c5.lib
cat >top.sv <<EOF
module top;
  wire a, b, c, d;
  c1 u1(a); c2 u2(b); c3 u3(c); c5 u5(d, 1'b0);
  initial begin #1; if (a && b && c && d) \$display("PASSED"); end
endmodule
EOF

nvc -a c1.vlib c2.vh c3.svh c5.lib e4.src top.sv -e e4 -r e4
nvc -e top -r top | grep PASSED
