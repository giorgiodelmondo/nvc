set -xe

# Streaming concatenations which are not valid or not supported

cat >bad1.sv <<'END'
module bad1;
  reg [7:0]  b;
  reg [15:0] h;
  reg [31:0] a;
  real       r;
  initial begin
    b = {<<4{h}};
    {<<4{a}} = h;
    a = {<<4{h}} + 1;
    a = {<<0{h}};
    a = {<<4{r}};
    a = {{<<4{h}}, b};
    a = 1;
  end
endmodule
END

if nvc -a bad1.sv >out1 2>&1; then
  exit 1
fi

cat out1

for line in 9 10 11 12; do
  grep -A1 "Error" out1 | grep -q "bad1.sv:$line\$" || {
    echo "no error for line $line"
    exit 1
  }
done

for expr in "b = {<<4{h}};" "{<<4{a}} = h;"; do
  cat >bad2.sv <<END
module bad2;
  reg [7:0]  b;
  reg [15:0] h;
  reg [31:0] a;
  initial begin
    $expr
  end
endmodule
END
  if nvc -a bad2.sv -e bad2 -r bad2 >out2 2>&1; then
    exit 1
  fi
  cat out2
  grep "bad2.sv:6" out2
done
