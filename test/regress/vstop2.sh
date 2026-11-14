set -xe

# In the interactive shell $stop waits at the prompt and run resumes
nvc -a $TESTDIR/regress/vstop2.v -e vstop2 -i > out.txt 2>&1 <<EOT
run -json
puts "count=[examine /count] now=\$now"
run -json
puts "count=[examine /count] now=\$now"
EOT

grep -F '"status":"stopped","stop":{"reason":"stop","process":"/initial#' out.txt
grep -F 'count=00000000000000000000000000000001 now=10' out.txt
grep -F 'count=00000000000000000000000000000011 now=20' out.txt
grep -F '"status":"finished"' out.txt
