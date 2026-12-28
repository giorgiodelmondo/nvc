module chandle1;
  typedef chandle handle_t;
  typedef struct { int n; chandle h; string s; } item_t;
  import "DPI-C" function chandle dpi1_chandle(chandle a, output chandle b, inout chandle c);

  class node;
    chandle h;
  endclass

  handle_t h, g = null;
  chandle arr[2:0][2], q[$], d[];
  item_t i1, i2;
  node obj;
  mailbox #(chandle) m = new;

  function automatic chandle choose(input bit first, input chandle a = null, b = null);
    return first ? a : b;
  endfunction

  function automatic void clear(ref chandle r);
    r = null;
  endfunction

  initial begin
    automatic chandle local1 = h;
    $display("%b %b %b", h == null, g === null, local1 == h);
    void'(dpi1_chandle(null, g, h));
    if (h) $display("not null");
    if (!g) $display("null");
    if (h && h != g) $display("different");
    $display("%b %b", choose(1, h) == h, choose(0, h) == null);
    arr[1][0] = h;
    foreach (arr[i, j])
      $write("%b", arr[i][j] == h);
    $display;
    i1 = '{5, h, "abc"};
    i2 = i1;
    $display("%b %b", i2.h == h, i2.h === arr[1][0]);
    q.push_back(null);
    q.push_back(i2.h);
    d = new[3];
    d[2] = q[1];
    $display("%0d %b %b %b", q.size(), q[0] == null, q[1] == h, d[2] == h);
    obj = new;
    $display("%b", obj.h == null);
    obj.h = h;
    m.put(obj.h);
    m.get(g);
    $display("%b", g == h);
    clear(g);
    $display("%b", g == null);
    g <= #1 h;
    #2 $display("%b %s", g == h, $typename(h));
    h = null;
    $display("%0d %p", h, h);
  end
endmodule
