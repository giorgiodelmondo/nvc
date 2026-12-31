// Extension of based literals
module basednum1;
    logic [7:0]  a = 8'b?, b = 8'h?, c = 8'bx, d = 8'b0?;
    logic [63:0] e = 'h123456789abcdef0;
    logic [39:0] f = 'hff_ffff_ffff;

    initial begin
        if (a !== 8'bzzzzzzzz) $fatal(1, "a = %b", a);
        if (b !== 8'bzzzzzzzz) $fatal(1, "b = %b", b);
        if (c !== 8'bxxxxxxxx) $fatal(1, "c = %b", c);
        if (d !== 8'b0000000z) $fatal(1, "d = %b", d);
        if (e !== 64'h12345678_9abcdef0) $fatal(1, "e = %h", e);
        if (f !== 40'hffffffffff) $fatal(1, "f = %h", f);
        $display("PASSED");
    end
endmodule
