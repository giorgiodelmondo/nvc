// Types which depend on parameters
module sub #(parameter type T = int, parameter int W = 4,
             parameter type(W) V = 2) (input T x);
    type(x)       y;
    type(x[0])    z;
    logic [W-1:0] a;
    type(a)       b;
    type(a + x)   c;
    localparam type U = type(y);
    localparam bit M = type(T) == type(logic [W-1:0]);
    localparam     S = $bits(logic [W-1:0]) == 6;
    U u;

    if (type(T) == type(int)) begin : g
        initial #1 $display("int %0d", $bits(y));
    end
    else if ($bits(logic [W-1:0]) == 6) begin : g
        initial #1 $display("six %0d", $bits(y));
    end
    else begin : g
        initial #1 $display("other %0d", $bits(y));
    end

    case (type(T))
        type(int):
            initial #2 $display("case int");
        type(logic [W-1:0]), type(logic [15:0]):
            initial #2 $display("case vector");
        default:
            initial #2 $display("case default");
    endcase

    initial begin
        #(W) u = x;
        y = x;
        $display("%m %0d %0d %0d %0d %0d %b %b %0d", $bits(z), $bits(b),
                 $bits(c), $bits(U), u, M, S, V);
        case (type(T))
            type(int): $display("int");
            type(logic [W-1:0]): $display("same");
            default: $display("default");
        endcase
    end
endmodule

module typeop2;
    logic [2:0]  p = 5;
    logic [15:0] q = 77;
    int          i = 3;

    sub s0 (i);
    sub #(logic [2:0], 3) s1 (p);
    sub #(.T(type(q)), .W(6)) s2 (q);
endmodule
