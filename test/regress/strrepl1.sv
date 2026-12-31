// Replication of strings with a variable number of copies
module strrepl1;
    string      s = "z";
    logic [3:0] a = 4, b = 1;
    int         n = 2;

    task check(string got, string want);
        if (got != want) $fatal(1, "got '%s' want '%s'", got, want);
    endtask

    initial begin
        s = {s, {a, b}};
        check(s, "zA");
        s = {n{"Hi"}};
        check(s, "HiHi");
        s = {s, {2{a, b}}, {n{"x", "y"}}};
        check(s, "HiHiAAxyxy");
        s = {n{"a", {n{"b"}}}};
        check(s, "abbabb");
        n = 0;
        s = {n{"Hi"}};
        check(s, "");
        $display("PASSED");
    end
endmodule
