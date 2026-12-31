// An array of gates which drives a concatenation
module gateconcat1;
    reg  [3:0] a = 4'b0101, e = 4'b0011;
    wire [1:0] p, q;
    wire       r, s, t;

    bufif1 b[3:0]({p, q}, a, e);
    not    n[2:0]({r, {s, t}}, a[2:0]);

    initial #1 begin
        if (p !== 2'bzz || q !== 2'b01) $fatal(1, "%b %b", p, q);
        if ({r, s, t} !== 3'b010) $fatal(1, "%b", {r, s, t});
        e = 4'b1100;
        a = 4'b1000;
        #1;
        if (p !== 2'b10 || q !== 2'bzz) $fatal(1, "%b %b", p, q);
        if ({r, s, t} !== 3'b111) $fatal(1, "%b", {r, s, t});
        $display("PASSED");
    end
endmodule
