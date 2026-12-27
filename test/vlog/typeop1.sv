module typeop1;
    logic [7:0] a;
    type(a) b;                              // OK
    int c [2];
    initial begin
        if (type(a) == type(b)) ;           // OK
        if (type(a) == 1) ;                 // Error
        b = type(c)'(a);                    // Error
    end
    type(nope) d;                           // Error
endmodule
