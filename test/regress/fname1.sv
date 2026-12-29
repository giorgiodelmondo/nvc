// The name of a subroutine in another instance is not a value
module fname1_sub;
  function int f(); return 3; endfunction
  function void vf(); endfunction
  task tk; endtask
endmodule

module fname1;
  fname1_sub u();
  int x;
  wire [31:0] w = u.f + 1;
  initial x = u.f;
  initial u.f = 2;
  initial x = u.tk;
  initial x = u.vf;
  always @(u.f) x = 1;
  initial begin
    u.tk;
    u.vf;
    x = u.f();
  end
endmodule
