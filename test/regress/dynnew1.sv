// All the elements of a new dynamic array given with a default
module dynnew1;
  logic [7:0] a []; string s []; logic [3:0] n []; int d [][]; real r [];
  int size = 3;
  initial begin
    a = new[size]('{default: {4{2'b10}}});
    s = new[2]('{default: "xy"});
    n = new[4]('{default: 'z});
    r = new[2]('{default: 1.5});
    $display("%p %p %p %p", a, s, n, r);
    a = new[0]('{default: 8'd1});
    $display("%0d", a.size());
    d = new[2]('{default: '{1, 2}});
    d[0][1] = 7;
    $display("%p", d);
  end
endmodule
