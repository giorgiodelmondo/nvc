set -xe

# Connections of instance arrays, methods of enumerations and selects of
# array parameters which are not valid or not supported

cat >bad1.sv <<'END'
module leaf (input [1:0] a, output [1:0] y);
  assign y = a;
endmodule

module bad1;
  wire [4:0] y;
  leaf l [1:0] (.a(4'b0), .y(y));
endmodule

module bad2;
  wire [1:0] y [3];
  leaf l [1:0] (.a(2'b0), .y(y));
endmodule
END

cat >bad3.sv <<'END'
module bad3;
  reg n = 1;
  leaf l [n:0] (.a(2'b0), .y());
endmodule
END

cat >bad4.sv <<'END'
module bad4;
  leaf l [1:0][1:0] (.a(2'b0), .y());
endmodule
END

cat >bad5.sv <<'END'
module bad5;
  typedef enum { A, B } e_t;
  e_t e;
  initial begin
    $display("%0d", e.num(1));
    e = e.next(1, 2);
  end
endmodule
END

cat >bad6.sv <<'END'
module bad6;
  typedef enum { A, B } e_t;
  e_t e;
  int i = 1;
  initial e = e.next(i);
endmodule
END

cat >bad7.sv <<'END'
module bad7;
  localparam logic [7:0] T [4] = '{1, 2, 3};
endmodule
END

cat >bad8.sv <<'END'
module bad8;
  typedef enum { A, B } e_t;
  e_t e;
  logic v;
  initial $display("%s", e.foo());
  initial $display("%s", v.name());
endmodule
END

nvc -a bad1.sv
! nvc -e bad1 2>err1.txt
! nvc -e bad2 2>err2.txt
! nvc -a bad3.sv 2>err3.txt
! nvc -a bad4.sv 2>err4.txt
! nvc -a bad5.sv 2>err5.txt
nvc -a bad6.sv
! nvc -e bad6 -r bad6 2>err6.txt
! nvc -a bad7.sv 2>err7.txt
! nvc -a bad8.sv 2>err8.txt
cat err?.txt

grep "array of 2 instances has width 5 but must have width 2 or 4" err1.txt
grep "array connected to port 'y' does not have 2 elements" err2.txt
grep "cannot reference variable 'n' in constant expression" err3.txt
grep "instance arrays with more than one dimension" err4.txt
grep "too many arguments for method 'num'" err5.txt
grep "too many arguments for method 'next'" err5.txt
grep "argument of 'next' must be a constant" err6.txt
grep "expected 4 elements for array parameter 'T' but have 3" err7.txt
grep "'e' has no method named 'foo'" err8.txt
grep "'v' has no method named 'name'" err8.txt
