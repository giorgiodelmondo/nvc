// Patterns for objects of an interface with the type of a parameter
interface bus #(parameter type T = logic);
  T d, q;
  T a [2];
  function automatic logic [15:0] twice(T x);
    return {x, x};
  endfunction
  task put(input T x);
    q = x;
  endtask
endinterface
module ifpat1;
  typedef struct packed { logic [3:0] a, b; } s_t;
  typedef struct packed { s_t hi, lo; } p_t;
  bus #(s_t) p ();
  bus #(p_t) n ();
  logic c = 0;
  initial begin
    p.d = '{4'd3, 4'd4};
    p.q <= '{b: 4'd1, a: 4'd2};
    n.d = '{'{1, 2}, '{3, 4}};
    p.a[1] = '{default: 4'd7};
    #1;
    if (p.d !== 8'h34 || p.q !== 8'h21) $fatal(1, "%h %h", p.d, p.q);
    if (n.d !== 16'h1234 || p.a[1] !== 8'h77) $fatal(1, "%h %h", n.d, p.a[1]);
    p.d = c ? '{4'd1, 4'd1} : '{4'd5, 4'd6};
    if (p.d !== 8'h56) $fatal(1, "%h", p.d);
    p.put('{4'd8, 4'd9});
    if (p.q !== 8'h89) $fatal(1, "%h", p.q);
    if (p.twice('{4'd8, 4'd9}) !== 16'h8989) $fatal(1, "twice");
    $display("PASSED");
  end
endmodule
