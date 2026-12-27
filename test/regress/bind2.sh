set -xe

# The directives are in another file than the target

cat >dut.sv <<'END'
module dut (input logic a);
  logic q;
  assign q = !a;
endmodule

module other (input logic a);
endmodule

module unused (input logic a);
endmodule
END

cat >chk.sv <<'END'
module chk (input logic a);
  initial #1 $display("chk %m %b", a);
endmodule
END

cat >bnd.sv <<'END'
bind dut chk c1 (.a(a));

// Not in the design
bind unused chk c2 (.a(a));

module sep;
endmodule

bind dut chk c3 (.a(q));
END

cat >top.sv <<'END'
module top;
  dut u (.a(1'b1));
  other o (.a(1'b0));
endmodule
END

cat >gold.txt <<'END'
chk top.u.c1 1
chk top.u.c3 0
END

nvc -a bnd.sv chk.sv dut.sv top.sv -e top -r top >out.txt
sort out.txt | diff -u gold.txt -

# The same file with another name is used once
nvc -a $PWD/bnd.sv -e top -r top >out.txt
sort out.txt | diff -u gold.txt -

# Directives that were removed from the file
cat >bnd2.sv <<'END'
bind dut chk c1 (.a(a));
module sep2;
endmodule
bind dut chk c3 (.a(q));
END
nvc --work=lib2 -a bnd2.sv chk.sv dut.sv top.sv -e top

echo "bind dut chk c1 (.a(a));" >bnd2.sv
nvc --work=lib2 -a bnd2.sv -e top -r top >out.txt
grep "chk top.u.c1 1" out.txt
if grep "c3" out.txt; then exit 1; fi

echo "// Nothing" >bnd2.sv
nvc --work=lib2 -a bnd2.sv -e top -r top >out.txt
if grep "chk" out.txt; then exit 1; fi

check_error () {
  echo "$2" >err.sv
  nvc --work=$1 -a chk.sv dut.sv top.sv err.sv
  if nvc --work=$1 -e top >out.txt 2>&1; then
    echo "missing error for $2"
    exit 1
  fi
  cat out.txt
  grep "$3" out.txt
}

check_error err1 "bind nothere chk c (.a(a));" "module 'nothere' not found"
check_error err2 "bind top.u9 chk c (.a(a));" \
            "target instance 'top.u9' of bind directive not found"
check_error err3 "bind dut : top.o chk c (.a(a));" \
            "'top.o' is an instance of module 'other' and not 'dut'"
check_error err4 "bind dut chk q (.a(a));" "duplicate declaration of 'q'"
check_error err5 "bind dut chk c (.a(a +));" "unexpected ) while parsing"
check_error err6 "bind dut nochk c (.a(a));" "module 'nochk' not found"

echo "bind dut chk c (.a(nosuch));" >warn.sv
nvc --work=warn1 -a chk.sv dut.sv top.sv warn.sv -e top >out.txt 2>&1
grep "'nosuch' is not declared in module 'dut'" out.txt
