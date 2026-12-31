// Initial values which depend on objects inside an instance
interface bus_if #(parameter W = 4);
    typedef struct { int bar, baz; } foo_t;
    foo_t cfg = '{1, 2};
endinterface

module child #(parameter P = 7) (output [7:0] o);
    int k = 5;
endmodule

module instinit1;
    wire [7:0] open = 8'h55;
    bus_if     u_bus();
    child      u_child(.o(open));
    int        a = u_bus.cfg.baz;
    int        b = u_child.k + 1;
    int        c = u_child.P;

    initial #1 begin
        if (a !== 2) $fatal(1, "a = %0d", a);
        if (b !== 6) $fatal(1, "b = %0d", b);
        if (c !== 7) $fatal(1, "c = %0d", c);
        if (open !== 8'h55) $fatal(1, "open = %h", open);
        $display("PASSED");
    end
endmodule
