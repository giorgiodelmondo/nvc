// Width of a slice of a packed array whose elements are vectors
module packslice1;
  logic [2:0][1:0] v = 6'b01_10_11;
  logic [1:0][2:0][1:0] q = 12'habc;
  logic [2:0] i = 1;
  integer errors = 0;

  initial begin
    #1;
    if ($bits(v[2:1]) !== 4) errors++;
    if ($bits({v[0], v[2:1]}) !== 6) errors++;
    if ({v[0], v[2:1]} !== 6'b110110) errors++;
    if ({1'b1, q[1][2:1]} !== 5'b11010) errors++;
    if ({1'b1, v[i +: 2]} !== 5'b10110) errors++;
    if (~v[1:0] !== 4'b0100) errors++;
    if (errors == 0) $display("PASSED");
    else $display("FAILED %0d", errors);
  end
endmodule
