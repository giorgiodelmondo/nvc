// Handles, static members and members which are arrays
module class1;
  class point;
    int                x;
    static int         count = 7;
    static int         shared[2];
    int                k = 5;
    int                arr[4];
    logic [7:0]        m[2][3];
    static logic [99:0] w[2];
    string             s;

    function int unused();
      return x;
    endfunction
  endclass

  class pair;
    point first;
    int   y;
  endclass

  point a, b, c, d = new;
  pair  p;
  int   x[4];
  bit   s;

  function automatic point make(int v);
    point r;
    r = new;
    r.x = v;
    return r;
  endfunction

  function automatic int get(point h);
    return h.x;
  endfunction

  task automatic set(point h, int v);
    #1 h.x = v;
  endtask

  initial begin
    point loc;
    automatic point init = new;

    // Test for null
    if (loc) $fatal(1, "loc is not null");
    if (!loc) ; else $fatal(1, "loc is not null");
    if (loc != null || null != loc) $fatal(1, "loc is not null");
    if (d.k !== 5 || init.k !== 5) $fatal(1, "member with initial value");

    // Static members
    if (a.count !== 7) $fatal(1, "static without an object");
    a = new;
    b = new;
    a.count = 3;
    a.shared[1] = 70000;
    a.w[1] = '1;
    b.count++;
    if (d.count !== 4) $fatal(1, "count is %0d", d.count);
    if (b.shared[1] !== 70000 || b.shared[0] !== 0) $fatal(1, "shared");
    if (&b.w[1] !== 1 || b.w[0] !== 'x) $fatal(1, "wide static");

    // Handles
    loc = make(4);
    #1 c = loc;
    if (c.x !== 4 || get(loc) !== 4) $fatal(1, "result of function");
    set(loc, 9);
    if (c.x !== 9) $fatal(1, "argument of task");
    if (!(loc && a)) $fatal(1, "logical and");
    if (!a || !(c == loc) || c === a) $fatal(1, "compare");
    s = 1;
    c = s ? a : b;
    if (c != a) $fatal(1, "conditional operator");
    c = s ? null : b;
    if (c != null) $fatal(1, "conditional operator with null");

    // Object in another object
    p = new;
    p.first = new;
    p.first.x = 3;
    c = p.first;
    c.x += 2;
    if (p.first.x !== 5) $fatal(1, "nested");

    // Arrays in an object
    for (int i = 0; i < 4; i++) a.arr[i] = 100000 + i;
    for (int i = 0; i < 6; i++) a.m[i / 3][i % 3] = i;
    for (int i = 0; i < 4; i++)
      if (a.arr[i] !== 100000 + i) $fatal(1, "arr[%0d] is %0d", i, a.arr[i]);
    for (int i = 0; i < 6; i++)
      if (a.m[i / 3][i % 3] !== i) $fatal(1, "m[%0d]", i);
    a.arr[1][3:0] = 4'hf;
    if (a.arr[1] !== 100015) $fatal(1, "part select");
    a.arr[7] = 1;
    if (a.arr[7] !== 0 || a.k !== 5 || a.x !== 0) $fatal(1, "out of range");
    x = a.arr;
    if (x[2] !== 100002) $fatal(1, "copy from member");
    x[0] = 5;
    b.arr = x;
    if (b.arr[0] !== 5 || b.arr[3] !== 100003) $fatal(1, "copy to member");

    $display("PASSED");
  end
endmodule
