// Every bit of a supply net has a value
module supply5;
    supply0 [7:0] gnd;
    supply1 [3:0] vcc;
    supply1       one;
    wire [3:0]    w;

    assign (strong1, strong0) w = 4'b0101;
    assign vcc = 4'b0000;

    initial #1 begin
        if (gnd !== 8'h00) $fatal(1, "gnd = %b", gnd);
        if (vcc !== 4'hf) $fatal(1, "vcc = %b", vcc);
        if (one !== 1'b1) $fatal(1, "one = %b", one);
        if (w !== 4'b0101) $fatal(1, "w = %b", w);
        $display("PASSED");
    end
endmodule
