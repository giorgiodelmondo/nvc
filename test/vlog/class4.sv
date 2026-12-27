class outer_c;
  int x;
endclass

module class4;
  class inner_c;
    int x;
  endclass
  class ctor_c;
    int x;
    function new(int v);                 // Error
      x = v;
    endfunction
  endclass
  inner_c a;                             // OK
  outer_c b;                             // Error
  initial begin
    a = new;
    a.x = 1;
  end
endmodule
