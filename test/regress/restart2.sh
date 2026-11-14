set -xe

# The live stream goes on after a restart with an R record
nvc -a $TESTDIR/regress/restart2.vhd -e restart2 \
    --do --format=live --wave=restart2.lvw $TESTDIR/regress/restart2.tcl

# An FST file is written again from time zero
nvc -e restart2 -i --wave=restart2.fst <<EOT
run 15 ns
restart
run 12 ns
exit
EOT

fstdump restart2.fst > restart2.dump
diff -u $TESTDIR/regress/gold/restart2.dump restart2.dump
