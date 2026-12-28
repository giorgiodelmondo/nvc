set -xe

# Only the last trigger of the chain created for the signals in an event
# control is woken by an event on one of them
cat >trigger2.v <<'EOT'
module trigger2;
   reg a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0, h = 0, r;
   always @* r = a ^ b ^ c ^ d ^ e ^ f ^ g ^ h;
   initial begin
      #1 a = 1;
      #1 b = 1;
      #1 h = 1;
      #1 $display("r=%b", r);
   end
endmodule
EOT

nvc -a trigger2.v -e trigger2 -r --trace >out.txt 2>&1
grep "r=1" out.txt
[ $(grep -c "wakeup trigger" out.txt) = 3 ]
