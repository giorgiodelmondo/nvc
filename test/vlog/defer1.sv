module defer1;
    logic a;
    int k;
    always_comb begin
        assert #0 (a);                              // OK
        assert final (a) $display("a");             // OK
        assert #1 (a);                              // Error
    end
endmodule
