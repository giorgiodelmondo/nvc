// Default value of an array pattern which is a whole row
module patrow1;
    int         d[2][4], r[4] = '{1, 2, 3, 4}, e[2][3][4], f[3][2];
    int         v = 3, k[-1:1];
    logic [3:0] n[2][2], row[2] = '{4'h1, 4'h2};
    string      s[2][2], sr[2] = '{"a", "b"};

    initial begin
        d = '{default: r};
        foreach (d[i, j])
            if (d[i][j] != j + 1) $fatal(1, "d[%0d][%0d]", i, j);
        e = '{default: d[1]};
        foreach (e[i, j, l])
            if (e[i][j][l] != l + 1) $fatal(1, "e[%0d][%0d][%0d]", i, j, l);
        f = '{default: v};
        foreach (f[i, j])
            if (f[i][j] != 3) $fatal(1, "f[%0d][%0d]", i, j);
        n = '{1: '{4'h7, 4'h8}, default: row};
        if (n[0][0] != 1 || n[0][1] != 2 || n[1][0] != 7) $fatal(1, "n");
        s = '{default: sr};
        if (s[0][1] != "b" || s[1][0] != "a") $fatal(1, "s");
        k = '{-1: 5, 1: 7, default: 6};
        if (k[-1] != 5 || k[0] != 6 || k[1] != 7) $fatal(1, "k");
        $display("PASSED");
    end
endmodule
