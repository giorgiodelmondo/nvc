module m1 #(parameter int D [4] = '{1, 2, 3, 4}, parameter int S = 1) ();
endmodule

module param1;
  localparam int T [3] = '{1, 2, 3};
  localparam string N [4] = '{4{"x"}};
  m1 #(.D('{1, 2, 3})) u1 ();          // Error
  m1 #(.D(5)) u2 ();                   // Error
  m1 #(.S(T)) u3 ();                   // Error
  m1 #(.D(T)) u4 ();                   // Error
  m1 #(.D('{0: 1, 1: 2, 3: 4})) u5 (); // Error
  m1 #(.D('{7: 1, default: 2})) u6 (); // Error
  m1 #(.D(N)) u7 ();                   // Error
  m1 #(.D('{default: 0})) u9 ();
endmodule
