set -xe

# Interactive shell: SIGINT ends a run before the next time step and is
# ignored at the prompt and while a process is stopped at a source line
nvc -a $TESTDIR/regress/tclbreak1.vhd -e tclbreak1

wait_for() {
  for i in $(seq 300); do
    [ $(grep -cF "$1" out.txt) -ge $2 ] && return 0
    sleep 0.1
  done
  return 1
}

interrupt() {
  # Repeated if the run has not started yet (ignored at the prompt)
  for i in $(seq 30); do
    kill -INT $pid
    sleep 1
    [ $(grep -cF '"status":"interrupted"' out.txt) -ge $1 ] && return 0
  done
  return 1
}

mkfifo cmds
nvc -i tclbreak1 < cmds > out.txt 2>&1 &
pid=$!
exec 3> cmds

echo 'run -json' >&3
wait_for running 1
interrupt 1

kill -INT $pid          # At the prompt
sleep 1
echo 'run -json 100 ns' >&3
wait_for '"status":"paused"' 1

echo 'breakpoint add tclbreak1.vhd:14' >&3
echo 'run -json' >&3
wait_for '"status":"stopped"' 1
kill -INT $pid          # Stopped in a process
sleep 1
echo 'examine /count' >&3
echo 'breakpoint delete all' >&3
echo 'run -json' >&3    # Resumes the run, which never ends
interrupt 2

echo 'run -json 10 ns' >&3
wait_for '"status":"paused"' 2
echo 'exit' >&3
exec 3>&-
wait $pid
rm cmds                 # run_regr removes regular files only

cat out.txt
grep -E '"now":[0-9]+,"delta":[0-9]+,"status":"interrupted"' out.txt
[ $(grep -cF '"status":"interrupted"' out.txt) -eq 2 ]
