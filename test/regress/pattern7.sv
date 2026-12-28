// Assignment patterns for arrays in an interface with parameters
interface pattern7_if #(parameter type T = logic, parameter N = 2);
  T   q[N];
  T   one;
  int m[2][N];
endinterface

module pattern7;
  typedef struct packed { logic [3:0] a; logic [7:0] b; } st_t;

  pattern7_if #(.T(logic [7:0])) b();
  pattern7_if #(.T(st_t), .N(3)) c();
  int fails = 0;

  task check(input int line, bit ok);
    if (!ok) begin
      $display("line %0d failed", line);
      fails++;
    end
  endtask

  initial begin
    b.q = '{8'd1, 8'd2};
    check(`__LINE__, b.q[0] === 1 && b.q[1] === 2);
    c.one = '{a: 4'd3, b: 8'd9};
    check(`__LINE__, c.one === 12'h309);
    c.q = '{'{4'd1, 8'd2}, '{4'd3, 8'd4}, '{a: 5, b: 6}};
    check(`__LINE__, c.q[0] === 12'h102 && c.q[1] === 12'h304
          && c.q[2] === 12'h506);
    c.m = '{'{1, 2, 3}, '{4, 5, 6}};
    check(`__LINE__, c.m[0][2] == 3 && c.m[1][0] == 4 && c.m[1][2] == 6);
    b.q <= '{default: 8'd7};
    #1 check(`__LINE__, b.q[0] === 7 && b.q[1] === 7);
    if (fails == 0) $display("PASSED");
  end
endmodule
