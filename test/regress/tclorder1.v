`timescale 1 ns / 1 ns
module tclorder1;
  reg [3:0] count = 0;
  always #1 begin
    $display("design %0d", count);
    count = count + 1;              // 6
    if (count == 5)
      $write("partial ");
    if (count == 7)
      $fdisplay(32'h80000002, "design stderr");
    if (count == 9)
      $warning("nine");
  end
endmodule
