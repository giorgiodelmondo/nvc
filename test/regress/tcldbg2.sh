set -xe

# The interactive shell reads commands while a process is stopped
nvc -a $TESTDIR/regress/tcldbg1.vhd -e tcldbg1 -i <<EOT
breakpoint add tcldbg1.vhd:30
run -json
stack -json
step -over -json
run -json
breakpoint delete all
run -json
EOT
