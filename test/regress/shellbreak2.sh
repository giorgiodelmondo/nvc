set -xe

# SIGINT outside of a run raises an error in the script that is running
# and in the interactive shell gives a new prompt

wait_for() {
  for i in $(seq 300); do
    [ $(grep -cF "$1" out.txt) -ge $2 ] && return 0
    sleep 0.1
  done
  return 1
}

cat >break.tcl <<'EOF'
foreach script {
    {after 60000}
    {while {1} {}}
    {after 60000 {set ::done 1}; vwait ::done}
    {exec sleep 2}
} {
    puts "ready"
    flush stdout
    puts "[catch $script result] $result"
}
puts "ready"
flush stdout
after 60000
puts "not here"
EOF

: > out.txt
nvc --do break.tcl > out.txt 2>&1 &
pid=$!

for i in 1 2 3 4 5; do
  wait_for ready $i
  sleep 0.5
  kill -INT $pid
done

wait $pid && exit 1
[ $? -eq 1 ]

cat out.txt
[ $(grep -c '^1 interrupted' out.txt) -eq 4 ]
grep 'Error.* interrupted' out.txt
! grep "not here" out.txt

mkfifo cmds
: > out.txt
nvc -i < cmds > out.txt 2>&1 &
pid=$!
exec 3> cmds

echo 'puts [string repeat a 3]; flush stdout; while {1} {}' >&3
wait_for aaa 1
sleep 0.5
kill -INT $pid
wait_for interrupted 1
kill -INT $pid          # At the prompt
sleep 0.5
echo 'puts [string repeat b 3]' >&3
wait_for bbb 1
echo 'exit' >&3
exec 3>&-
wait $pid
rm cmds                 # run_regr removes regular files only

cat out.txt
[ $(grep -c interrupted out.txt) -eq 1 ]
