// Array query functions for dynamic arrays
module dynarr1;
    typedef logic [11:0] word_t;

    int       d [];
    bit [7:0] b [];
    word_t    w [];
    string    s [];
    real      r [];
    int       n = 5, k;

    localparam int DIMS = $dimensions(b);

    type(d) copy;

    task show;
        $display("%0d %0d %0d %0d %0d %0d", $size(d), $left(d), $right(d),
                 $low(d), $high(d), $increment(d));
    endtask

    initial begin
        show;                   // Empty
        d = new [3];
        show;
        k = $size(d) + 1;
        d = new [n];
        #1 show;
        d = new [0];
        #1 show;
        b = new [k];
        w = new [2];
        copy = new [7];
        $display("%0d %0d %0d", $bits(d), $bits(b), $bits(w));
        $display("%0d %0d %0d", $size(b, 1), $size(b, 2), $left(w, 2));
        s = new [3];
        r = new [4];
        #1 $display("%0d %0d %0d", $size(s), $size(r), $bits(r));
        $display("%0d %0d", DIMS, $unpacked_dimensions(b));
        $display("%0d %0d %b", $size(copy), k, type(d) == type(copy));
        for (int i = 0; i < $size(b); i++)
            $write("%0d ", i);
        $display;
        if ($size(d) == 0 && $high(b) == 3)
            $display("PASSED");
    end
endmodule
