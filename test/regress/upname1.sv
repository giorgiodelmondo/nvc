// Names searched upwards in the enclosing instances: see 1800-2023
// sections 23.8 and 23.8.1
module leaf(output logic [7:0] o);
  assign o = mid.k;                // Nearest instance of the module
  int z;
  initial begin
    #1 hit(3);                     // Task of the top level
    z = twice(4);                  // Function of the nearest instance
    $display("%0d %0d", z, mid.g.x);
    mid.k = 9;
    mid.g.x = 3;
    #1 show;
  end
endmodule

module mid(output logic [7:0] o);
  parameter X = 1;
  logic [7:0] k = 5;
  if (1) begin : g
    int x = X;
    leaf u(.o(o));
  end
  function int twice(int a);
    return a * 2;
  endfunction
endmodule

module upname1;
  wire [7:0] o;
  int n = 0;

  task hit(input int d);
    n = n + d;
  endtask

  task show;
    $display("show %0d", n);
  endtask

  function int twice(int a);
    return a * 100;
  endfunction

  mid #(6) m1(.o(o));
  mid #(7) m2(.o());

  initial #5 $display("%0d %0d %0d %0d", o, n, m1.g.x, m2.g.x);
endmodule
