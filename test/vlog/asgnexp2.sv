module asgnexp2;
  int a, b, u [2], d [2];
  logic [7:0] q;
  wire w1 = (a = 1);             // Error
  wire w2;
  assign w2 = (a += 1);          // Error
  initial begin
    b = (w2 = 1);                // Error
    b = (u = d);                 // Error
    b = ({>>{q}} = 8'h1);        // Error
    b = (a = "abc");             // OK
    a = ((b = 1) + (b -= 1));    // OK
    if ((a = b) || (a |= b)) ;   // OK
  end
endmodule
