module dynarr1;
    int d [];
    localparam int A = $dimensions(d);      // OK
    localparam int B = $size(d);            // Error
    initial begin
        d = new [2];                        // OK
        $display("%0d", $size(d));          // OK
    end
endmodule
