// Case expressions after the first which matches are not evaluated
module caseorder1;
    int count = 0;

    function automatic int num(int v);
        count++;
        return v;
    endfunction

    function automatic string str(string v);
        count++;
        return v;
    endfunction

    function automatic int pick(int x);
        count = 0;
        case (x)
            num(1): return 10;
            num(2), num(3): return 20;
            default: return 30;
        endcase
    endfunction

    task check(int want);
        if (count != want) $fatal(1, "count %0d want %0d", count, want);
        count = 0;
    endtask

    initial begin
        if (pick(1) != 10) $fatal(1, "1");
        check(1);
        if (pick(2) != 20) $fatal(1, "2");
        check(2);
        if (pick(3) != 20) $fatal(1, "3");
        check(3);
        if (pick(4) != 30) $fatal(1, "4");
        check(3);

        case ("b")
            str("a"): $fatal(1, "a");
            str("b"): check(2);
            str("c"): $fatal(1, "c");
        endcase

        case (4'hf)
            num(-1): $fatal(1, "sign");
            num(15): check(2);
            default: $fatal(1, "default");
        endcase

        casez (8'h1f)
            8'(num(2)): $fatal(1, "casez");
            8'b0001????: check(1);
        endcase
        $display("PASSED");
    end
endmodule
