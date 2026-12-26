set -xe

# Uses of strings which are not valid or not supported

cat >bad1.sv <<'END'
module bad1;
  string s, t;
  string a [0:1];
  reg [31:0] r;
  real x;
  struct packed { string m; logic b; } p;
  wire string w;
  localparam string L = 5;
  initial begin
    r = s;
    s = r;
    s = {"a", 8'h42};
    if (s) r = 1;
    while (s) r = 1;
    s += "a";
    s = s + "a";
    r = s == 5;
    s[0] <= "a";
    s = s[0:1];
    s = string'(x);
    x = real'(s);
    s = s.putc(0, "a");
    s.putc(0);
    r = s.compare(5);
  end
endmodule
END

if nvc -a bad1.sv >out1 2>&1; then
  exit 1
fi

cat out1

for line in 6 7 8 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24; do
  grep -A1 "Error" out1 | grep -q "bad1.sv:$line\$" || {
    echo "no error for line $line"
    exit 1
  }
done

grep "use a cast to convert it" out1

cat >bad4.sv <<'END'
module bad4;
  string s, t;
  string a [0:1];
  reg [31:0] r;
  initial begin
    {s, t} = "ab";
    r = $signed(s);
    case (r) s: r = 1; endcase
    r = s inside {"a", 5};
    foreach (a[i, j]) r = 1;
    r = 1 ? s : 5;
    @(posedge s);
  end
endmodule
END

if nvc -a bad4.sv >out5 2>&1; then
  exit 1
fi

cat out5

for line in 6 7 8 9 10 11 12; do
  grep -A1 "Error" out5 | grep -q "bad4.sv:$line\$" || {
    echo "no error for line $line"
    exit 1
  }
done

cat >bad3.sv <<'END'
module bad3;
  string s;
  initial s = s.nothing();
endmodule
END

if nvc -a bad3.sv >out4 2>&1; then
  exit 1
fi
grep "'s' has no method named 'nothing'" out4

cat >bad2.sv <<'END'
module sub(input string p);
endmodule

module bad2;
  bit [31:0] v;
  sub u(.p(v));
endmodule
END

nvc -a bad2.sv
if nvc -e bad2 >out2 2>&1; then
  exit 1
fi
grep "type of port 'p' is not compatible" out2

cat >file1.sv <<'END'
module file1;
  string name = "lines.txt", line;
  int f;
  initial begin
    f = $fopen(name, "w");
    $fwrite(f, "one two\n\nthree");
    $fclose(f);
    f = $fopen(name, "r");
    while ($fgets(line, f))
      $display("%0d [%s]", line.len(), line.substr(0, 2));
    $fclose(f);
    if ($value$plusargs("NAME=%s", name))
      $display("plusarg %s", name);
  end
  final $display("end %s", name);
endmodule
END

nvc -a file1.sv
nvc -e file1
nvc -r file1 +NAME=abc | tr -d '\r' >out3
cat >expect3 <<'END'
8 [one]
1 []
5 [thr]
plusarg abc
end abc
END
diff -u expect3 out3
