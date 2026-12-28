set -xe

# Use the shell with a design that has local variables over 64 bits

cat >wide10.sv <<'EOT'
`timescale 1ns/1ns
module wide10;
  logic         clk = 0;
  logic [127:0] r = 0;
  initial forever #5 clk = ~clk;
  always @(posedge clk) begin : b
    static logic [127:0] sum = 128'd1;
    logic [99:0]         part;
    bit [70:0]           two;
    sum = (sum << 4) + 1;
    part = {sum[89:0], 10'bx};
    two[70:66] = sum[4:0];
    r <= sum;
  end
endmodule
EOT
nvc -a wide10.sv -e wide10

cat >wide10.tcl <<'EOT'
proc check {cmd expect} {
    set got [uplevel #0 $cmd]
    if {$got ne $expect} { error "$cmd: '$got' instead of '$expect'" }
}
foreach pass {1 2} {
    foreach value {00010001 000100010001 0001000100010001} {
        run 10 ns
        check {examine /r} [string range [string repeat 0 128]$value end-127 end]
        foreach cmd {{find objects -json -value /} {find objects -json -value -r *}
            {examine -all -json /}} {
            if {[string length [eval $cmd]] < 20} { error $cmd }
        }
    }
    restart
}
puts "all passed"
EOT
nvc --do wide10 wide10.tcl | tee run.log
grep 'all passed' run.log
