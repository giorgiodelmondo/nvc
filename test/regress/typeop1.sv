// The type operator
package typeop1_pkg;
    typedef struct packed { logic [3:0] a; bit b; } s_t;
    typedef enum logic [1:0] { RED, GREEN, BLUE } col_t;
endpackage

module typeop1;
    import typeop1_pkg::*;

    logic [7:0]        v;
    logic signed [4:0] w;
    int                i;
    real               r;
    string             t;
    s_t                s;
    col_t              c;
    logic [3:0]        m [0:2];
    int                n [2][3];
    wire [5:0]         net = 6'h2a;

    type(v) v2;
    type(w) w2;
    var type(v + 9'd1) v3;
    type(r) r2;
    type(t) t2;
    type(s) s2;
    type(s.a) a2;
    type(c) c2;
    type(m) m2;
    type(m[0]) m3;
    type(n) n2;
    type(n[1]) n3;
    type(v[3:1]) p2;
    type(v[0]) b2;
    type(net) net2;
    type(v == v2) one;
    typedef type(v) byte_t;
    byte_t [1:0] pair;
    localparam type(v) L = 300;
    const type(i) k = -5;

    function automatic type(v) inc(input type(v) x);
        type(x) y;
        y = x + 1;
        return y;
    endfunction

    task automatic loop;
        for (type(i) j = 0; j < 2; j++) begin
            static type(w) z = -3;
            $display("loop %0d %0d", j, z);
        end
    endtask

    initial begin
        v2 = 300; w2 = -1; v3 = '1; r2 = 1.5; t2 = "hello"; s2 = 5'h1f;
        a2 = 5'h1f; c2 = BLUE; m2 = '{1, 2, 3}; m3 = 17; n2[1][2] = 7;
        n3[2] = 8; p2 = 15; b2 = 3; net2 = '1; one = 2;
        pair = '1;
        $display("%0d %0d %h %0.1f %s", v2, w2, v3, r2, t2);
        $display("%h %h %s %0d %0d", s2, a2, c2.name(), m2[2], m3);
        $display("%0d %0d %0d", n2[1][2], n3[2], $size(n3));
        $display("%0d %0d %0d %0d %h", p2, b2, net2, one, pair);
        $display("%0d %0d %0d", L, k, inc(255));
        loop;
        $display("%0d %0d %0d", type(v)'(300), type(w)'(17),
                 $bits(type(n)));

        $display("%b %b %b", type(v) == type(logic [7:0]),
                 type(v) == type(bit [7:0]), type(v) == type(logic [0:7]));
        $display("%b %b %b", type(i) == type(int),
                 type(i) != type(integer),
                 type(i) === type(bit signed [31:0]));
        $display("%b %b %b", type(s) == type(s_t), type(c) == type(col_t),
                 type(c) !== type(c2));
        $display("%b %b %b", type(byte) == type(bit signed [7:0]),
                 type(logic) == type(reg), type(real) == type(realtime));
        $display("%b %b %b", type(m) == type(m2), type(m) == type(n),
                 type(n[0]) == type(n3));

        case (type(v))
            type(int): $display("int");
            type(byte), type(logic [7:0]): $display("logic");
            default: $display("default");
        endcase
    end
endmodule
