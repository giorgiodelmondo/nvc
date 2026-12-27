module blkname1 #(parameter N = 1);
  logic a, b;
  wire  w;
  function int f1(); return 1; endfunction
  if (N) begin : a end                   // Error
  for (genvar i = 0; i < 2; i++) begin : g end
  int g;                                 // Error
  if (N) begin : h end else begin : h end   // OK
  case (N)
    1: begin : k end
    default: begin : k end               // OK
  endcase
  if (!N) begin : h end                  // Error
  if (N) begin end
  if (N) begin end                       // OK, no names
  initial begin : p int a; end           // OK
  initial begin : p end                  // Error
  initial fork : w join                  // Error
  initial begin
    begin : a end                        // OK, another scope
    begin : q int q1; end
    begin : q end                        // Error
  end
  if (N) begin : z logic z1; initial begin : z1 end end   // Error
endmodule
