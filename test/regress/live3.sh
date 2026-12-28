set -xe

# Records of the live stream: numbers, reals, strings, values which are
# larger than the buffer, and data written while the simulation runs
nvc -a $TESTDIR/regress/live3.v -e live3 -r --format=live --wave=live3.lvw \
    >out.txt
grep PASSED out.txt

awk '/^E/ { defs = 1; next }
     /^V/ { width[$2] = $4; name[$2] = $6 }
     defs && /^#/ { time = substr($1, 2) + 0 }
     defs && $2 == "L" && length($3) != width[$1] { exit 1 }
     defs && name[$1] ~ /^wide/ {
        gsub(/0+/, "0", $3); gsub(/1+/, "1", $3)
        print time / 1000000, "wide", $3
     }
     defs && $2 == "R" { print time / 1000000, "real", $3 }
     defs && name[$1] == "n" { last = $3 }
     END { print "last", last }' live3.lvw >actual.txt

cat >expect.txt <<'EOT'
0 real 0
0 wide 0
1 real 0.10000000000000001
2 real -1e-300
3 real 123456789
4 wide 1
5 wide 1x
last 00000000000000000001001110001000
EOT
diff -u expect.txt actual.txt

nvc -a $TESTDIR/regress/live3a.vhd -e live3a -r --format=live \
    --wave=live3a.lvw
sed -n '/^E/,$p' live3a.lvw >actual.txt
diff -u $TESTDIR/regress/gold/live3a.lvw actual.txt
