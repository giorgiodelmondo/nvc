set -xe

# Members that a structure does not have in blocks and instances which are
# only known when the design is elaborated

cat >member12.sv <<'END'
// The missing members are an error when their blocks are used
module sub #(parameter bit F = 0, parameter int N = 1)
   (input struct packed { logic [3:0] a, b; } s, output logic [3:0] o);
  if (F) begin : full
    assign o = s.zz;
  end
  else begin : part
    assign o = s.a + s.b;
  end

  case (N)
    1: begin : one
      wire q = ^s.b;
    end
    default: begin : other
      wire q = s.d[1];
    end
  endcase
endmodule

module member12;
  wire [3:0] o1, o2;
  sub #(1, 1) u1(8'h23, o1);
  sub #(0, 2) u2(8'h23, o2);
endmodule
END

cat >hier.sv <<'END'
// Wrong members in hierarchical names
module leaf;
  struct { logic [7:0] data; struct { bit q; } one[2]; } r;
endmodule

module hier;
  leaf u();
  wire [7:0] w = hier.u.r.date;
  wire v = hier.u.r.one[1].p;
endmodule
END

nvc -a member12.sv
! nvc -e member12 2>err1.txt
cat err1.txt
grep "struct has no field named 'zz'" err1.txt
grep "while elaborating member12.u1.full" err1.txt
grep "struct has no field named 'd'" err1.txt
grep "while elaborating member12.u2.other" err1.txt

nvc -a hier.sv
! nvc -e hier 2>err2.txt
cat err2.txt
grep "'date' is not a member of a structure in that instance" err2.txt
grep "'p' is not a member of a structure in that instance" err2.txt
