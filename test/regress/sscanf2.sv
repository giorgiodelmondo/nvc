// The value read by a system function must be a copy
module sscanf2;
    string       s[3] = '{"5", "6", "7"};
    logic [64:0] a[], b[], c[int];

    task automatic scan;
        logic [64:0] v;
        a = new[3];
        for (int i = 0; i < 3; i++) begin
            void'($sscanf(s[i], "%d", v));
            a[i] = v;
        end
    endtask

    initial begin
        scan;
        foreach (a[i])
            if (a[i] !== 65'(i + 5)) $fatal(1, "a[%0d] = %h", i, a[i]);

        foreach (a[i]) a[i] = 65'h1_0000_0000_0000_0001 >> i;
        $writememh("sscanf2.hex", a);
        b = new[3];
        $readmemh("sscanf2.hex", b);
        foreach (b[i])
            if (b[i] !== a[i]) $fatal(1, "b[%0d] = %h", i, b[i]);

        $readmemh("sscanf2.hex", c, 7, 5);
        foreach (a[i])
            if (c[7 - i] !== a[i]) $fatal(1, "c[%0d] = %h", 7 - i, c[7 - i]);
        $display("PASSED");
    end
endmodule
