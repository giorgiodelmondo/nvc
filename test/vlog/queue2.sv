module queue2;
  mailbox #(int) m;
  int            i;
  initial begin
    m.foo();                  // Error
    i = new;                  // Error
    m.num();                  // Warning
  end
endmodule
