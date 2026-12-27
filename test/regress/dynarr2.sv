module dynarr2;
  int d[];
  int n;

  class point;
    int x, y;
  endclass

  point p;

  initial begin
    $display("%0d", d.size());
    d = new[4];
    n = d.size + 1;
    $display("%0d %0d", d.size(), n);
    d.delete();
    $display("%0d", d.size());
    d = new[2];
    d.delete;
    $display("%0d", d.size());

    p = new;
    p.x = 5;
    p.y = p.x + 1;
    $display("%0d %0d", p.x, p.y);
  end
endmodule
