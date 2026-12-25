set -xe

nvc -a $TESTDIR/regress/plusargs1.v -e plusargs1

cat > test.tcl <<EOF
run
restart
run
EOF

nvc --do plusargs1 +N=42 test.tcl +VERB > out.txt
cat out.txt
[ $(grep -c verbose out.txt) = 2 ]
[ $(grep -c "^42" out.txt) = 2 ]

printf 'run\nrestart\nrun\nexit\n' | nvc -i plusargs1 +VERB +N=42 > out.txt
cat out.txt
[ $(grep -c verbose out.txt) = 2 ]
[ $(grep -c "^42" out.txt) = 2 ]
