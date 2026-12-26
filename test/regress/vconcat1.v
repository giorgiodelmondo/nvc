// The result of a concatenation is always unsigned
module vconcat1;
  reg [15:0]        r;
  reg signed [7:0]  s;
  integer           errors;

  task check(input integer line, input [15:0] got, input [15:0] want);
    if (got !== want) begin
      $display("line %0d: got %h but expected %h", line, got, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    errors = 0;
    s = -1;

    r = {8'sb10000000};
    check(`__LINE__, r, 16'h0080);
    r = {3'sb101} + 8'sd1;
    check(`__LINE__, r, 16'h0006);
    r = {s};
    check(`__LINE__, r, 16'h00ff);
    check(`__LINE__, {8'sh02} > {8'shfd}, 0);
    check(`__LINE__, 8'sh02 > 8'shfd, 1);
    check(`__LINE__, s < {8'sd1}, 0);
    r = {{8'shff}};
    check(`__LINE__, r, 16'h00ff);
    r = {8'hff};
    check(`__LINE__, r, 16'h00ff);
    r = {2{4'sh8}};
    check(`__LINE__, r, 16'h0088);

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
