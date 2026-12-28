set -xe

cat >dynarr7.sv <<'EOT'
`timescale 1ns/1ns
module dynarr7;
  typedef enum {A, B, C} abc;
  int q[$] = '{1, -2};
  logic [3:0] d[];
  string s[$];
  real r[$];
  int qq[2][$][];
  logic [69:0] w[$][2];
  struct { int a[$]; } st;
  abc e[$] = '{B, C};
  typedef struct { logic [3:0] k; string s; real x; logic [79:0] w; byte b; } rec_t;
  rec_t rq[$];
  int n;
  always_comb n = q.size();
  initial begin
    int lq[$];
    #1 d = '{4'bx1z0, 5};
    s = '{"x", "yy"};
    r = '{1.5};
    qq[1].push_back('{3, 4});
    w.push_back('{70'h1, 70'h3f_ffff_ffff_ffff_fffe});
    lq = q;
    rq.push_back('{4'bx01z, "hey", -1.5, 80'h5, -3});
    #1 q.push_back(7);
    #100;
  end
endmodule
EOT

cat >dynarr7.tcl <<'EOT'
proc expect {script expected} {
    set actual [uplevel 1 $script]
    if {$actual ne $expected} {
        return -code error "$script returned '$actual' (expected '$expected')"
    }
}

proc expect_error {script expected} {
    if {![catch {uplevel 1 $script} actual]} {
        return -code error "$script succeeded"
    } elseif {$actual ne $expected} {
        return -code error "$script failed with '$actual'"
    }
}

expect {examine /d} {'{}}
run 3 ns
expect {examine /q} {'{1,-2,7}}
expect {examine -hex /q} {'{0x1,0xfffffffe,0x7}}
expect {examine /d} {'{x1z0,5}}
expect {examine -bin /d} {'{x1z0,0101}}
expect {examine /s} {'{"x","yy"}}
expect {examine /r} {'{1.5}}
expect {examine /qq} {'{'{},'{'{3,4}}}}
expect {examine /e} {'{1,2}}
expect {examine /rq} "'{'{k:x01z,s:\"hey\",x:-1.5,w:[string repeat 0 77]101,b:-3}}"
expect {examine /w} "'{'{[string repeat 0 69]1,[string repeat 1 69]0}}"
expect {examine /n} "[string repeat 0 30]11"
expect {examine [find objects -r */lq]} {'{1,-2}}
expect {find signals -r *} /n
expect {dict get [describe /q] type} {int [$]}
expect {regexp -all {"kind":"variable"} [find objects -json -value /]} 10
expect {regexp {"name":"q","path":"/q","kind":"variable","type":"int \[\$\]"} \
            [find objects -json -value /]} 1
expect {regexp -all {"name":} [find objects -json -value -r *]} 11
expect_error {examine /st} {cannot display '/st'}
expect_error {examine {/q[0]}} {cannot select an element of '/q'}
expect_error {force /q 1} {'/q' is not a signal}

# The objects are created again
restart
expect {examine /q} {'{1,-2}}
run 3 ns
expect {examine /q} {'{1,-2,7}}
EOT

nvc -a dynarr7.sv -e dynarr7 -r --wave=dynarr7.vcd --format=vcd --dump-arrays
nvc --do dynarr7 dynarr7.tcl
