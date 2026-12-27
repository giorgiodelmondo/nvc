// Functions and tasks called from generate blocks inside their scope
module sub (input logic [7:0] k);
  logic [7:0] m = 8'd3;
  int cnt = 0;

  function automatic logic [7:0] f(input logic [7:0] x);
    return m + x + k;
  endfunction

  function automatic logic [7:0] f2(input logic [7:0] x);
    return f(x) + 8'd1;
  endfunction

  task automatic count(input int d);
    #1 cnt = cnt + d;
  endtask

  function automatic void add(ref logic [7:0] z);
    z = z + m;
  endfunction

  if (1) begin : g
    logic [7:0] loc = 8'd20;

    function automatic logic [7:0] h(input logic [7:0] x);
      return loc + x + f2(x);
    endfunction

    for (genvar i = 0; i < 2; i++) begin : q
      logic [7:0] r, s, p = 8'd1;
      always_comb r = h(8'(i));
      always_comb s = f2(8'(i));
      initial begin
        #1 count(i + 1);
        add(p);
      end
      if (i == 1) begin : deep
        logic [7:0] t;
        always_comb t = h(8'd2) + f(8'd1);
      end
    end
  end
endmodule

module gencall1;
  sub a (8'd1);
  sub b (8'd2);

  initial begin
    #4;
    assert (a.g.q[0].r === 8'd25);
    assert (a.g.q[1].r === 8'd27);
    assert (b.g.q[0].r === 8'd26);
    assert (b.g.q[1].r === 8'd28);
    assert (a.g.q[0].s === 8'd5);
    assert (b.g.q[1].s === 8'd7);
    assert (a.g.q[1].deep.t === 8'd34);
    assert (b.g.q[1].deep.t === 8'd36);
    assert (a.cnt == 3);
    assert (b.cnt == 3);
    assert (a.g.q[1].p === 8'd4);
    a.m = 8'd4;
    #1 assert (a.g.q[1].s === 8'd7);
    $display("PASSED"); $finish;
  end
endmodule
