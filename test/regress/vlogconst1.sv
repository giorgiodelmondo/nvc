// Array parameter passed to a dynamic array, message in a constant function
module vlogconst1;
    localparam int A[3] = '{4, 5, 6};

    function automatic int sum(int v[]);
        int r = 0;
        foreach (v[i]) r += v[i];
        return r;
    endfunction

    function int check(int n);
        $info("%m n=%0d", n);
        return n + 1;
    endfunction

    localparam X = check(3);

    initial begin
        if (sum(A) != 15) $fatal(1, "sum");
        if (X != 4) $fatal(1, "X = %0d", X);
        $display("PASSED");
    end
endmodule
