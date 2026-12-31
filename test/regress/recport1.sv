// Input ports left open in a module which contains itself
module drive(input wire [6:0] cnt, output logic [6:0] o);
    assign o = cnt * 7'd11;
endmodule

module rec #(parameter int N = 2) (input logic [6:0] c, input logic [6:0] d);
    if (N > 0) begin : g
        rec #(.N(N - 1)) sub(.c(c + 7'd1), .d());
    end
    drive u_drive(.cnt(c), .o(d));
endmodule

module recport1;
    rec u(.c(7'd3), .d());

    initial #1 begin
        if (u.d !== 33) $fatal(1, "%0d", u.d);
        if (u.g.sub.d !== 44) $fatal(1, "%0d", u.g.sub.d);
        if (u.g.sub.g.sub.d !== 55) $fatal(1, "%0d", u.g.sub.g.sub.d);
        $display("PASSED");
    end
endmodule
