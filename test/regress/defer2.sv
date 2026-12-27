// Default messages, tasks, functions and programs
package defer2_pkg;
    function automatic int check(int x);
        assert #0 (x < 5) else $display("check %0d", x);
        return x;
    endfunction
endpackage

program prog (input logic c, input logic [3:0] v);
    initial begin
        @(posedge c);
        assert #0 (v == 9) else $display("prog observed %0d", v);
        assert final (v == 9) else $display("prog final %0d", v);
        $display("prog");
        #20;
    end
endprogram

module defer2;
    import defer2_pkg::*;

    typedef struct packed { logic [1:0] a, b; } s_t;

    logic       c = 0;
    logic [3:0] v = 0, x = 7;
    logic [3:0] m [2] = '{3, 4};
    s_t         s = 6;
    string      t = "abc";
    real        r = 2.5;

    prog u (c, v);

    always #5 c = !c;
    always @(posedge c) v <= v + 3;

    function automatic void show(input string s, input logic [3:0] m [2]);
        $display("show %s %0d %0d", s, m[0], m[1]);
    endfunction

    task automatic delay(input int d);
        assert #0 (d == 0) else $display("task %0d", d);
        #(d) $display("end of task %0d", d);
    endtask

    for (genvar i = 0; i < 2; i++) begin : g
        assert #0 (i == 0) else $error("generate %0d %m", i);
    end

    initial begin
        #1 void'(check(7));
        assert #0 (0) else $display("%0d %0d %s %0.1f %0d", x, s.a, t, r, m[1]);
        assert final (0) else show({t, "d"}, m);
        x = 9; s = 0; t = "z"; r = 0; m[1] = 0;
        #1 delay(1);
        delay(0);
        #1 assert #0 (x == 1);
        #1 assert final (x == 1);
        #1 assert (x == 9) else $display("not reached");
    end
endmodule
