// A number which is not a number is different from every value
module nancmp1;
    real nan, x = 1.0;

    function automatic bit differ(real a, real b);
        return a != b;
    endfunction

    initial begin
        nan = $bitstoreal(64'h7ff8_0000_0000_0000);
        for (int i = 0; i < 1000; i++) begin
            if (!(nan != nan)) $fatal(1, "nan != nan");
            if (nan == nan) $fatal(1, "nan == nan");
            if (!(nan != x) || !(x != nan)) $fatal(1, "nan != x");
            if (!differ(nan, nan) || !differ(nan, x)) $fatal(1, "function");
            if (differ(x, x) || !differ(x, 2.0)) $fatal(1, "normal");
        end
        $display("PASSED");
    end
endmodule
