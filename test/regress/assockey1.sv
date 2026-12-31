// The index of an associative array is evaluated with the size of the type
module assockey1;
    typedef struct { int m; } s_t;

    byte unsigned    a[bit [7:0]];
    int              s[int];
    logic [3:0]      n = 4'hf;
    logic [7:0]      x = 8'hx;
    logic [3:0][7:0] q[$] = '{32'h11223344, 32'h55667788};
    logic [15:0]     w[$] = '{16'habcd};
    s_t              r[$] = '{'{5}, '{6}};

    initial begin
        a[4'hf + 4'h1] = 16;
        if (!a.exists(8'h10) || a.exists(8'h00)) $fatal(1, "exists");
        a[n + 1'b1] = 3;
        if (a.size() != 1 || a[16] != 3) $fatal(1, "a[16] = %0d", a[16]);
        s['1] = 5;
        if (s[-1] != 5) $fatal(1, "s[-1] = %0d", s[-1]);

        // Parts of the element returned by a method
        if (q.pop_front()[2] !== 8'h22) $fatal(1, "pop_front 1");
        if (q.pop_front()[1][7:4] !== 4'h7) $fatal(1, "pop_front 2");
        if (w.pop_back()[4] !== 1'b0) $fatal(1, "pop_back");
        case (r.pop_front().m)
            5: ;
            default: $fatal(1, "case");
        endcase
        if (r.size() != 1 || q.size() != 0) $fatal(1, "size");
        $display("PASSED");
    end
endmodule
