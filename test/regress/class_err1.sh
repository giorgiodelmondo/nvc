set -xe

# Virtual interfaces in a class are an error and not a crash

check() {
   printf 'interface bus; logic d; endinterface\nmodule t;\n%s\nendmodule\n' \
      "$1" > t.sv
   nvc -a t.sv > out 2>&1 && exit 1
   cat out
   [ $(grep -c "sorry, virtual interfaces are not supported" out) -eq 1 ]
   if grep "Caught\|Fatal\|unexpected" out; then exit 1; fi
}

check 'class c; int v; function new(virtual bus x); v = 1; endfunction
endclass'
check 'class c; int v; function new(input virtual interface bus x, int y);
v = y; endfunction endclass'
check 'class c; virtual bus v; int n; endclass'
check 'class c; virtual interface bus #(.N((2))) v; int n; endclass'
check 'function void f(virtual bus.master x); endfunction'
check 'virtual bus v;'

# An argument without a name
cat > t2.sv <<'END'
module t;
  class c;
    function new(1); endfunction
  endclass
endmodule
END
nvc -a t2.sv > out 2>&1 && exit 1
if grep "Caught\|Fatal" out; then exit 1; fi

# A virtual class can be declared in a module
cat > t3.sv <<'END'
module t3;
  virtual class b;
    int n;
  endclass
  initial $display("PASSED");
endmodule
END
nvc -a t3.sv -e t3 -r | grep PASSED
