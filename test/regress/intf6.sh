set -xe

# Uses of interfaces which are not valid or not supported

cat >bus.sv <<'END'
interface bus(input logic clk);
  logic r, g;
  struct packed { logic [3:0] a, b; } p;
  function void f(); endfunction
  modport m(input clk, g, p, output r);
  modport s(input clk, r, output g, import f);
endinterface
interface other; logic r; endinterface
module drv(output logic o); assign o = 1; endmodule
module plain; endmodule
END

check () {
  # check MESSAGE PORT BODY TOP: elaborate TOP with a module U
  cat >test.sv <<END
module u($2);
  $3
endmodule
module top;
  logic c;
  bus b(c);
  $4
endmodule
END

  if nvc -a bus.sv test.sv -e top >out 2>&1; then
    cat out
    exit 1
  fi

  cat out
  grep -F "$1" out
}

# Modports
check "'g' cannot be assigned as it is an input of modport 'm'" \
      "bus.m b" "initial b.g = 1;" "u x(b);"
check "'p' cannot be assigned as it is an input of modport 'm'" \
      "bus.m b" "always_comb b.p.a = 1;" "u x(b);"
check "'g' cannot be assigned as it is an input of modport 'm'" \
      "bus b" "assign {b.r, b.g} = 1;" "u x(b.m);"
check "'g' cannot be assigned as it is an input of modport 'm'" \
      "bus.m b" "drv d(b.g);" "u x(b);"
check "'p' cannot be used here as it is not in modport 's' of interface 'bus'" \
      "bus.s b" 'initial $display("%b", b.p);' "u x(b);"
check "'f' cannot be used here as it is not in modport 'm' of interface 'bus'" \
      "bus.m b" "initial b.f();" "u x(b);"
check "interface 'bus' has no modport 'zz'" "bus.zz b" "" "u x(b);"
check "interface 'bus' has no modport 'zz'" "bus b" "" "u x(b.zz);"
check "port 'b' has modport 'm' but the connection has modport 's'" \
      "bus.m b" "" "u x(b.s);"

# Connections
check "interface port 'b' of module 'u' is not connected" "bus b" "" "u x();"
check "interface port 'b' of module 'u' is not connected" \
      "bus b" "" "u x(.b());"
check "port 'b' is of interface 'bus' but the connection is an instance of 'other'" \
      "bus b" "" "other o(); u x(o);"
check "port 'b' must be connected to an instance of an interface" \
      "bus b" "" "u x(c);"
check "port 'b' must be connected to an instance of an interface" \
      "bus b" "" "plain q(); u x(q);"
check "port 'b' must be connected to an instance of an interface" \
      "bus b" "" "bus a[3](c); u x(a[5]);"
check "port 'b' needs 1 interface instance but the connection has 3" \
      "bus b" "" "bus a[3](c); u x(a);"
check "port 'b' needs 2 interface instances but the connection has 3" \
      "bus b[2]" "" "bus a[3](c); u x(a);"

# Names
check "name 'zz' not found in 'b'" "bus b" 'initial $display("%b", b.zz);' \
      "u x(b);"
check "'b' is an instance and cannot be used in an expression" "bus b" "" \
      'initial $display("%b", b);'

# Declarations
check "a modport can only be declared in an interface" "input a" \
      "modport m(input a);" ""
check "a generic interface port can only be declared in the list of ports" \
      "b" "interface b;" ""
check "sorry, virtual interfaces are not supported" "input a" "" \
      "virtual bus v;"
check "sorry, clocking block 'cb' can only be used in a concurrent assertion" \
      "input a" "clocking cb @(posedge a); endclocking initial @(cb);" ""

# A module with an interface port cannot be the top level
cat >bad.sv <<'END'
module bad(bus b);
endmodule
END

if nvc -a bus.sv bad.sv -e bad >out 2>&1; then
  exit 1
fi

cat out
grep -F "interface port 'b' of module 'bad' is not connected" out

# The units can be analysed separately in any order
cat >use.sv <<'END'
module use1(bus.m b);
  initial begin b.r = 1; #1 $display("p %h g %b", b.p, b.g); end
endmodule
module use0;
  logic c;
  bus b(c);
  use1 u(b);
  initial begin b.p = 8'h12; b.p.a = 4; b.g = b.r; end
endmodule
END

nvc --work=lib1:lib1 -a bus.sv
nvc --work=lib1:lib1 -a use.sv -e use0 -r use0 | tee out1
nvc --work=lib2:lib2 -a use.sv
nvc --work=lib2:lib2 -a bus.sv -e use0 -r use0 | tee out2

grep "p 42 g " out1
grep "p 42 g " out2

# The parameters of a module cannot be used in the size of a declaration
# or in the value of another parameter as this is not elaborated yet
cat >size.sv <<'END'
module sub; parameter W = 3; endmodule
module size1; sub s(); logic [s.W-1:0] v; endmodule
module size2; sub s(); sub #(s.W + 1) t(); endmodule
module size3;
  bus b(1'b0);
  logic v = b.r;
endmodule
END

nvc -a bus.sv size.sv
for t in size1 size2; do
  if nvc -e $t >out 2>&1; then
    exit 1
  fi

  cat out
  grep -F "the value of 'W' is not known when this declaration is elaborated" out
done

if nvc -e size3 -r size3 >out 2>&1; then
  exit 1
fi

cat out
grep -F "'r' cannot be used here as this instance has not yet been elaborated" out
