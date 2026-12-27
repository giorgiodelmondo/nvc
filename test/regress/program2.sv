// Order of the regions and the $exit task
module other;
    initial begin
        #2 $exit;               // Has no effect outside of a program
        $display("module goes on");
    end
endmodule

program first #(parameter int N = 3) (input logic a);
    for (genvar i = 0; i < N; i++) begin : g
        initial begin
            #(i + 1) $display("block %0d", i);
            if (i == 1) begin
                $exit;
                $display("not reached");
            end
        end
    end

    initial #50 $display("not reached");

    initial begin
        fork
            #30 $display("not reached");
            forever #1;
        join_none
        @(posedge a) $display("not reached");
    end
endprogram

program second;
    task leave;
        $exit;
        $display("not reached");
    endtask

    initial begin
        #7 $display("leave");
        leave;
        $display("not reached");
    end

    initial forever #1;
endprogram

program third (input int count);
    int seen;
    initial begin
        #1 seen = count;
        #0 $display("count %0d %0d", seen, count);
    end
endprogram

module program2;
    logic a = 0;
    int   count = 0;

    initial begin
        #1 count = 1;
        #0 count = 2;
        count <= 3;
    end

    first u1 (a);
    second u2 ();
    third u3 (count);
    other u4 ();

    initial begin
        #20 $display("not reached");
        a = 1;
    end
endmodule
