// Deferred immediate assertions
module defer1;
    logic       a = 0, clk = 0;
    wire        y = ~a;
    logic [3:0] v = 0;
    int         n = 0, k = 0;
    logic       e = 0;

    function automatic void report(input string s, input int x);
        $display("%0d %s %0d", $time, s, x);
    endfunction

    // The values are different until y is updated
    always_comb begin
        if ($time > 0) begin
            assert #0 (a != y) report("observed ok", a);
            else $display("glitch");
            assert final (a != y) report("final ok", a);
            else $display("glitch");
        end
    end

    // Has the value of the arguments when the assertion was evaluated
    always @(posedge clk) begin
        k = 1;
        assert #0 (k == 2) else $display("k=%0d", k);
        k = 9;
        for (int i = 0; i < 3; i++)
            assert #0 (i == 1) $display("pass %0d", i);
            else $display("fail %0d", i);
        assume #0 (v == 1) else report("assume", v + 1);
        cover #0 (v == 0) report("cover", v);
        cover final (v == 1) report("not reached", v);
        cover (v == 0) $display("immediate");
        v <= v + 1;
        #0 $display("after zero delay");
    end

    // Only the last evaluation is reported
    assert #0 (n < 3) else report("n", n);
    label: assert final (n < 4) else report("final n", n);

    initial begin
        #5 a = 1;
        #5 a = 0;
        #1 clk = 1;
        #1 n = 5;
        #1 n = 1; n = 7; #0 n = 6; #0 n = 2;
        #1 n = 4;
        #1 begin : block
            assert #0 (0) else $display("block");
            assert final (0) else $display("last");
        end
        $display("end");
        fork
            assert #0 (0) else $display("child");
        join
        wait fork;
        #1 assert #0 (0) else $display("cancelled");
        assert final (0) else $display("cancelled");
        e <= 1;
        @(e) assert #0 (0) else $display("kept");
        #1 $finish;
    end
endmodule
