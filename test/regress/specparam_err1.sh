set -xe

cat >a.v <<'END'
module a;
  specify
    specparam p = q;
    specparam q = r + 1;
    specparam r = p;
  endspecify
  initial $display("%d", p);
endmodule
END

! nvc -a a.v 2>out.txt
grep "Error: no visible declaration for 'r'" out.txt

# Those of the module must be declared first
cat >b.v <<'END'
module b;
  wire [3:0] w;
  assign w = d;
  specparam d = 1;
endmodule
END

! nvc -a b.v 2>out.txt
grep "Error: no visible declaration for 'd'" out.txt
