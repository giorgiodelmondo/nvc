set -xe

# After a $stop in a run started without source line breakpoints the
# statement steps are refused and a new line breakpoint waits for the
# next run
nvc -a $TESTDIR/regress/vstop2.v -e vstop2 -i > out.txt 2>&1 <<EOT
run -json
step -over -json
breakpoint add vstop2.v:7
run -json
EOT

grep -F '"status":"stopped","stop":{"reason":"stop"' out.txt
grep -F 'cannot step from a $stop' out.txt
grep -F 'breakpoint 1 takes effect from the next run' out.txt
grep -F '"status":"finished"' out.txt
