program vstruct2;
  typedef struct packed { logic [3:0] a, b; } pair_t;

  class node;
    int    x;
    pair_t p;
  endclass

  node n;

  initial begin
    // Members of a class are separate objects
    n = new;
    n.x = 5;
    n.p = 8'h12;
    n.p.a = 4'h3;

    if (n.x != 5 || n.p != 8'h32)
      $display("FAILED %0d %h", n.x, n.p);
    else
      $display("PASSED");
  end
endprogram
