set -xe

# Strings in the interactive shell

cat >vstr4.sv <<'END'
`timescale 1ns / 1ns
module vstr4;
  string s = "abc", t;
  string a [0:1];
  always @(s) t = {s, "!"};
  initial begin
    a[1] = "two words";
    #5 s = "later";
  end
  initial begin : p
    static string u = "local";
    #1 u = "changed";
    #20;
  end
endmodule
END

cat >vstr4.tcl <<'END'
proc expect {script expected} {
    if {[catch {uplevel 1 $script} actual]} {
        set actual "error: $actual"
    }
    if {$actual ne $expected} {
        error "$script returned '$actual' (expected '$expected')"
    }
}

run 1 ns
expect {examine /s} {abc}
expect {examine /a} {"" "two words"}
expect {examine /a\[1\]} {two words}
run 5 ns
expect {examine /s} {later}
expect {examine /t} {later!}
force /s "other text"
run 1 ns
expect {examine /s /t} {{other text} {other text!}}
puts done
END

nvc -a vstr4.sv -e vstr4 --do vstr4.tcl | tr -d '\r' >out
cat out
grep "^done" out
