module sub (input logic a);
endmodule

module bind1;
  bind sub sub u1 (.a(x.y[1]));         // OK
  bind bind1.u[2].v sub u2 ();          // OK
  bind sub : bind1.b, c sub #(1) u3 (); // OK
  if (1) begin
    bind sub sub u4 ();                 // Error
  end
  bind sub sub;                         // Error
endmodule

bind sub sub u5 (.a(1));                // OK
bind $root.bind1.u6 sub u6 ();          // OK
