module assoc2;
  int   m[string], u[*], q[$];
  real  k;
  logic j[real];                  // Error
  int   i;
  initial begin
    m.push_back(1);               // Error
    i = u.first(i);               // Error
    m.sort();                     // Error
    i = m.exists();               // Error
    i = m.exists("a", "b");       // Error
    m = '{1, 2};                  // Error
    i = m.foo();                  // Error
    i = u.sum() with (item.index);  // Error
    m[$] = 3;                     // Error
    i = q.exists(1);              // Error
    void'(q.size() + 1);          // Error
  end
endmodule

module sub(input int m[string]);  // Error
endmodule
