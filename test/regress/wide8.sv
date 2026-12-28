// Vectors over 64 bits stored in local variables and used as intermediate
// results of expressions
module wide8;
  logic         clk = 0;
  logic [127:0] in = 128'h0123_4567_89ab_cdef_fedc_ba98_7654_3210;
  logic [127:0] r = '0, s = '0;
  logic [299:0] long_reg = '0;
  int           calls = 0;
  int           idx = 0;

  task check(input string what, input logic [299:0] got, input logic [299:0] want);
    if (got !== want) begin
      $display("FAILED %s: got %h want %h", what, got, want);
      $finish;
    end
  endtask

  // Variables keep their value between two runs of the procedure
  always @(posedge clk) begin : stat
    static logic [127:0] sum = 128'd1;
    static logic [129:0] last;
    logic [127:0] old, tmp;
    old = sum;
    sum = sum + in;
    tmp = sum;
    sum[7:0] = 8'h5a;          // Must not change TMP
    r <= old ^ tmp;
    s <= last[127:0];
    last = {2'b10, sum};
  end

  function automatic logic [127:0] rotate(logic [127:0] x, int n);
    logic [127:0] a, b;
    a = x;
    b = a;
    for (int i = 0; i < n; i++) begin
      a = {a[126:0], a[127]};
      if (i == 2) b = a;
    end
    return i_xor(a, b);
  endfunction

  function automatic logic [127:0] i_xor(logic [127:0] x, y);
    return x ^ y;
  endfunction

  function automatic logic [127:0] recurse(logic [127:0] x, int n);
    logic [127:0] mine;
    mine = x << 1;
    if (n > 0)
      mine = mine + recurse(~x, n - 1);
    return mine | x;
  endfunction

  function logic [127:0] count(logic [127:0] x);
    calls++;
    return x + calls;
  endfunction

  // A value in a variable across a delay and a second call
  task automatic slow(input logic [99:0] x, output logic [199:0] y);
    logic [99:0] a, b;
    a = x;
    #1 b = a + 1;
    a[99:90] = '1;
    #1 y = {a, b};
  endtask

  // Swap by means of values read before the variables are changed
  function automatic logic [255:0] swap(logic [127:0] x, logic [127:0] y);
    logic [127:0] p, q;
    p = x;
    q = y;
    {p, q} = {q, p};
    {p[63:0], q[63:0]} = {q[63:0], p[63:0]};
    return {p, q};
  endfunction

  // The source is also a target and used in several blocks
  function automatic logic [199:0] parts(logic [99:0] x, int k);
    logic [99:0] v, w;
    v = x;
    w = ~x;
    {v[k+:70], w[k+:30]} = v;
    if (v[k]) {w[k+:80], v[k+:20]} = w; else {v[k+:5], w[k+:95]} = v;
    return {v, w};
  endfunction

  function automatic logic [199:0] parts_ref(logic [99:0] x, int k);
    logic [99:0] v, w, mask;
    logic [99:0] src;
    v = x;
    w = ~x;
    mask = (100'd1 << 70) - 1;
    v = (v & ~(mask << k)) | ((x >> 30) << k);
    mask = (100'd1 << 30) - 1;
    w = (w & ~(mask << k)) | ((x & mask) << k);
    if (v[k]) begin
      src = w;
      mask = (100'd1 << 80) - 1;
      w = (w & ~(mask << k)) | ((src >> 20) << k);
      mask = (100'd1 << 20) - 1;
      v = (v & ~(mask << k)) | ((src & mask) << k);
    end
    else begin
      src = v;
      mask = (100'd1 << 5) - 1;
      v = (v & ~(mask << k)) | ((src >> 95) << k);
      mask = (100'd1 << 95) - 1;
      w = (w & ~(mask << k)) | ((src & mask) << k);
    end
    return {v, w};
  endfunction

  class store;
    logic [127:0] v;
  endclass

  store         c1, c2;
  logic [127:0] que[$];
  logic [199:0] y1, y2;
  logic [127:0] e, z, f0, f1;
  logic [299:0] big;

  initial begin
    // References for the clocked procedure
    e = 1;
    for (int i = 0; i < 300; i++) begin
      z = e + in;
      #1 clk = 1;
      #1 clk = 0;
      check("clocked", r, e ^ z);
      z[7:0] = 8'h5a;
      e = z;
      in = {in[120:0], in[127:121]} ^ i;
    end

    f0 = 128'h8000_0000_0000_0001_0000_0000_0000_0003;
    check("rotate", rotate(f0, 5),
          {f0[122:0], f0[127:123]} ^ {f0[124:0], f0[127:125]});
    check("recurse", recurse(128'd5, 2), 128'd5);

    // Only the selected side is evaluated
    for (int i = 0; i < 4; i++)
      f1 = i[0] ? count(f0) : count(~f0);
    check("calls", calls, 4);
    check("ternary", f1, f0 + 4);

    fork
      slow(100'h7, y1);
      begin #1 slow(100'h1234_5678_9abc_def0_1234, y2); end
    join
    check("slow1", y1, {10'h3ff, 90'h7, 100'h8});
    check("slow2", y2, {10'h3ff, 90'h1234_5678_9abc_def0_1234,
                        100'h1234_5678_9abc_def0_1235});

    check("swap", swap({64'h1111, 64'h2222}, {64'h3333, 64'h4444}),
          {64'h3333, 64'h2222, 64'h1111, 64'h4444});

    // The values are kept after the procedure has used the memory again
    c1 = new;
    c2 = new;
    for (int i = 0; i < 6; i++) begin : keep
      logic [127:0] w;
      w = {64'(i), 64'hffff_ffff_ffff_ffff} + 1;
      if (i == 1) c1.v = w;
      if (i == 4) c2.v = w + w;
      que.push_back(w);
      w = '1;
    end
    check("class1", c1.v, 128'd2 << 64);
    check("class2", c2.v, 128'd10 << 64);
    for (int i = 0; i < 6; i++)
      check("queue", que[i], 128'(i + 1) << 64);

    for (int i = 0; i < 6; i++) begin
      logic [99:0] x;
      x = 100'hf123456789abcdef012345678 * (i + 1);
      check("parts", parts(x, i), parts_ref(x, i));
    end

    // More memory than is allocated on the stack for one procedure
    big = '0;
    for (int i = 0; i < 3000; i++) begin
      logic [299:0] t;
      t = {big[298:0], ~big[299]} + 300'(i);
      big = t ^ (t >> 7);
      if (big[idx]) big = big - {4{75'(i)}};
      idx = (idx * 5 + i) % 300;
    end
    long_reg = big;
    check("unknown", long_reg + 1'bx, 'x);
    $display("big %h", long_reg);
    $display("PASSED");
    $finish;
  end
endmodule
