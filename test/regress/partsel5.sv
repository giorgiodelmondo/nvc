// Part selects of vectors with a single bit
module partsel5; logic [3:3] lone=1; logic [0:0] z=1; logic [3:2] d=2; integer i=3,j=2; logic [3:3][1:0] pk = 2'b10;
initial begin $display("%b %b %b %b", lone[i-:2], lone[j+:2], lone[3-:2], lone[2+:2]);
 $display("1x 1x 1x 1x"); $display("%b %b 1x 1", z[0-:2], lone[3+:1]);
 lone=0; lone[3-:2]=2'b10; $display("%b 1",lone); lone=0; lone[2+:2]=2'b10; $display("%b 1",lone); lone=0; lone[i-:2]=2'b10; $display("%b 1",lone);
end endmodule
