set -e

unset NVC_COLORS

cat >script.tcl <<'EOF'
run 1 ns
puts "script 1"
run 1 ns
puts -nonewline "script "
puts 2
force /count 0010
force
noforce /count
when {/count == 4} {puts "when $now"}
breakpoint add -command {puts "break [examine /count]"; run} tclorder1.v:6
run 2 ns
echo script 3
breakpoint delete all
puts [examine -json /count]
run 1 ns
puts "script 4"
exec echo program >@stdout
run 1 ns
puts stderr "script stderr"
run 1 ns
puts [run -json 1 ns]
fconfigure stdout -buffering full
puts "script 5"
run 1 ns
chan configure stdout -buffering line
puts "script 6"
flush stdout
EOF

nvc -a $TESTDIR/regress/tclorder1.v -e tclorder1 --do script.tcl >out.txt 2>&1
echo exit >>script.tcl
nvc -e tclorder1 -i <script.tcl >inter.txt 2>&1

check () {
    tr -d '\001\002\r' <$1 \
        | sed -e '/^\*\* Debug:/d' -e 's|at /.*/|at |' -e 's|at [A-Z]:.*/|at |' \
        | diff -u $TESTDIR/regress/gold/$2 -
}

check out.txt tclorder1.txt

# The shell repeats each command after the prompt
sed -n '/%/,$p' inter.txt >inter2.txt
check inter2.txt tclorder1i.txt

# No byte 0xff is written for the end of the input
echo 'puts last' | nvc -e tclorder1 -i >eof.txt
if LC_ALL=C grep -a "$(printf '\377')" eof.txt; then
    exit 1
fi

# Every line is visible at once when the script asks for that
cat >live.tcl <<'EOF'
puts first
puts [file size live.txt]
flush stdout
puts [file size live.txt]
fconfigure stdout -buffering line
puts second
puts [file size live.txt]
EOF
nvc -e tclorder1 --do live.tcl >live.txt
tr -d '\r' <live.txt >live2.txt
[ "$(sed -n 2p live2.txt)" -eq 0 ]
[ "$(sed -n 3p live2.txt)" -ge 8 ]
[ "$(sed -n 5p live2.txt)" -gt "$(sed -n 3p live2.txt)" ]
