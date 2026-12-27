set -xe

cat >recurse9.sv <<'END'
// Module which contains itself
module leaf (input logic a);
  leaf u (.a(a));
endmodule

module recurse9;
  leaf u (.a(1'b0));
endmodule
END

nvc -a recurse9.sv

if nvc -e recurse9 >out.txt 2>&1; then
  echo "missing error for endless recursion"
  exit 1
fi

cat out.txt
