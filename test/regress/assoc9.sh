set -xe

cat >assoc9.sv <<'EOT'
`timescale 1ns/1ns
module child(input logic clk);
  typedef enum {ON, OFF} state_t;
  int cnt[string];
  state_t next[state_t];
  initial next[OFF] = ON;
  always @(posedge clk) cnt["edges"]++;
endmodule

module assoc9;
  logic clk = 0;
  int m[int] = '{4: 1};
  string s[string];
  logic [71:0] w[logic signed [71:0]];
  int any[*];
  int aq[int][$];
  int two[2][byte];
  struct { int a; int m[int]; } st;
  child u(clk);
  initial begin
    #1 m[-1] = 2;
    s["a b"] = "x";
    w[-2] = 72'hx0;
    any[7] = 1;
    any[80'h100000000000000000] = 2;
    aq[2] = '{1, 2};
    two[1][-3] = 6;
  end
  initial repeat (6) #5 clk = ~clk;
endmodule
EOT

cat >assoc9.tcl <<'EOT'
proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc check_values {} {
    expect {examine /m} {'{-1:2,4:1}}
    expect {examine -hex /m} {'{-1:0x2,4:0x1}}
    expect {examine /s} {'{"a b":"x"}}
    expect {examine /w} "'{-2:[string repeat x 68]0000}"
    expect {examine /any} {'{7:1,295147905179352825856:2}}
    expect {examine /aq} {'{2:'{1,2}}}
    expect {examine /two} {'{'{},'{-3:6}}}
    expect {examine /u/cnt} {'{"edges":3}}
    expect {examine /u/next} {'{1:0}}
}

expect {examine /m} {'{4:1}}
expect {examine /s} {'{}}
run
check_values
expect {dict get [describe /m] type} {int [int]}
expect {dict get [describe /any] type} {int [*]}
expect {dict get [describe /aq] type} {int [int] [$]}
expect {dict get [describe /two] type} {int [0:1] [byte]}
expect {regexp {"name":"s","path":"/s","kind":"variable","type":"string \[string\]"} \
            [describe -json /s]} 1
expect {regexp -all {"kind":"variable"} [find objects -json -value /]} 7
expect {regexp {"path":"/m".*"value":"'\{-1:2,4:1\}"} \
            [find objects -json -value /]} 1
expect {regexp -all {"name":} [find objects -json -value -r *]} 11
expect {regexp {'\{2:'\{1,2\}\}} [examine -all -json /]} 1
expect {regexp {"v":1} [processes -json]} 1

# The objects are created again
restart
expect {examine /m} {'{4:1}}
expect {examine /s} {'{}}
run
check_values
EOT

nvc -a assoc9.sv -e assoc9
nvc --do assoc9 assoc9.tcl
