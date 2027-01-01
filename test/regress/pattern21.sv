// Assignment patterns for parameters without a data type
module pattern21 #(parameter [7:0] B = '{0: 1'b1, 6: 1'b1, default: 1'b0}) ();
  localparam [0:3] A = '{1, 0, 1, 1};
  localparam signed [3:0][1:0] C = '{1, 2, 3, 0};

  initial begin
    if (A !== 4'b1011) $fatal(1, "got %b", A);
    if (A[0] !== 1'b1 || A[1] !== 1'b0) $fatal(1, "got %b %b", A[0], A[1]);
    if (B !== 8'b01000001) $fatal(1, "got %b", B);
    if (C !== 8'b01101100) $fatal(1, "got %b", C);
    if (!(C < 0) && C[3] !== 2'b01) $fatal(1, "got %b", C[3]);

    $display("PASSED");
  end
endmodule
