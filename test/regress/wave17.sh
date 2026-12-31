set -xe

# A port connected to a part of a signal has the value of this part

nvc -a $TESTDIR/regress/wave17.vhd -e wave17
nvc -r wave17 --wave=w.vcd --format=vcd --dump-arrays --stop-time=5ns

# Print "time scope.name value" for every change
awk '
   $1 == "$scope"   { path = path $3 "."; next }
   $1 == "$upscope" { sub(/[^.]*\.$/, "", path); next }
   $1 == "$var"     { names[$4] = names[$4] " " path $5; next }
   /^#/             { now = substr($0, 2) / 1000000; next }
   $1 == "$enddefinitions" { body = 1; next }
   body && /^[bsr]/ { n = split(names[$2], a, " ")
                      for (i = 1; i <= n; i++) print now, a[i], substr($1, 2)
                      next }
   body && /^[01]/  { n = split(names[substr($0, 2)], a, " ")
                      for (i = 1; i <= n; i++) print now, a[i], substr($0, 1, 1) }
' w.vcd | tr -d '\r' | grep '\.s\.' | sort > changes

cat > expect <<'END'
0 wave17.s.b 0
0 wave17.s.f[7:0] 00000000
0 wave17.s.i 00000000000000000000000000000000
0 wave17.s.ia[1] 00000000000000000000000000000000
0 wave17.s.ia[2] 00000000000000000000000000000000
0 wave17.s.l.m 0
0 wave17.s.l.n[1:0] 00
0 wave17.s.o[3:0] 1111
0 wave17.s.p[3:0] 0000
0 wave17.s.r 0
0 wave17.s.t 0\040HR
0 wave17.s.u[7:5] 000
0 wave17.s.w[3:0] 0000
0 wave17.s.wa[0][3:0] 0000
0 wave17.s.wa[1][3:0] 0000
1 wave17.s.b 0
1 wave17.s.f[7:0] 10100101
1 wave17.s.i 00000000000000000000000000001101
1 wave17.s.ia[1] 00000000000000000000000000001011
1 wave17.s.ia[2] 00000000000000000000000000001100
1 wave17.s.l.m 1
1 wave17.s.l.n[1:0] 00
1 wave17.s.o[3:0] 0110
1 wave17.s.p[3:0] 1001
1 wave17.s.r 2.5
1 wave17.s.t 5\040NS
1 wave17.s.u[7:5] 101
1 wave17.s.w[3:0] 0011
1 wave17.s.wa[0][3:0] 0010
1 wave17.s.wa[1][3:0] 0011
2 wave17.s.f[7:0] 10100100
3 wave17.s.f[7:0] 00100100
3 wave17.s.u[7:5] 001
END
grep -v -e '^1 wave17.s.b 0$' -e '^1 wave17.s.l.n' expect | sort > expect2
diff expect2 changes

# Every element of an array of real numbers and times
grep '^r1.5 ' w.vcd
grep '^r2.5 ' w.vcd
grep 's1.040NS ' w.vcd

# The same in an FST file
nvc -r wave17 --wave=w.fst --dump-arrays --stop-time=5ns
