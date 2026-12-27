module sub (input logic x);
endmodule

program program1 (input logic a, output logic b);
    wire w;
    assign b = a;               // OK
    always @(a) $display("a");  // Error
    and (w, a, b);              // Error
    sub u (a);                  // Error
    initial $display("a");      // OK
    final $display("b");        // OK
endprogram : other              // Error
