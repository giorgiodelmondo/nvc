set -xe

# A real variable which is not read from a valid number does not keep the
# old value

cat > plusargs3.v <<'EOF'
module plusargs3;
  real r;
  initial begin
    r = 1.5;
    if ($value$plusargs("good=%f", r)) $display("good %0.2f", r);
    r = 1.5;
    if ($value$plusargs("bad=%f", r)) $display("bad %0.2f", r);
    if (!$value$plusargs("none=%f", r)) $display("none %0.2f", r);
  end
endmodule
EOF

nvc -a plusargs3.v -e plusargs3 -r plusargs3 +good=-2.25 +bad=4.5x > out.txt 2> err.txt

grep "good -2.25" out.txt
grep "bad 0.00" out.txt
grep "none 0.00" out.txt
grep 'invalid value 4.5x for $value$plusargs' err.txt
