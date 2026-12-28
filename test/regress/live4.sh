set -xe

# An error while the waveform is written is reported once
[ -c /dev/full ] || exit 0

cat >live4.v <<'EOT'
module live4;
   integer n = 0;
   initial begin
      repeat (5000) #1 n = n + 1;
      $display("n=%0d", n);
   end
endmodule
EOT

nvc -a live4.v -e live4 -r --format=live --wave=/dev/full >out.txt 2>&1 || true
cat out.txt
[ $(grep -c "waveform in /dev/full is not complete" out.txt) = 1 ]
grep "n=5000" out.txt
