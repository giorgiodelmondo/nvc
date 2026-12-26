module types2;
  typedef logic [7:0] mem_t [0:3];
  typedef int int_t;
  typedef struct { logic a; } u_t;
  int q [$];
  int aa [string];
  int_t [1:0] x1;
  u_t [1:0] x2;
  mem_t [1:0] x3;
  struct packed { logic v [2]; } x4;
  logic [3:0] v, w [2];
  function mem_t f(input int x); endfunction
  initial begin
    w[1].z = 1;
  end
endmodule
