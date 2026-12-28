set -xe

nvc -a $TESTDIR/regress/wavelog1.vhd -e wavelog1 \
    --do --format=live --wave=wavelog1.lvw --log=none --dump-arrays \
    $TESTDIR/regress/wavelog1.tcl

# The commands have no effect without a waveform
cat >nowave.tcl <<'EOT'
if {[log -r /*] != 0 || [log] ne {} || [log -status] ne "none"} {
    error "log without waveform"
}
EOT
nvc --do wavelog1 nowave.tcl

! nvc --do --wave=wavelog1.fst --log=some wavelog1 nowave.tcl 2>out.txt
grep "invalid argument 'some' for --log option" out.txt
