module defer2;
    logic a;
    int k;
    task t; endtask
    initial begin
        assert (a) k = 1; else k = 2;               // OK
        assert #0 (a) t; else t();                  // OK
        assert #0 (a) k = 1;                        // Error
        assert final (a) else begin t; end          // Error
        cover #0 (a) k <= 1;                        // Error
    end
endmodule
