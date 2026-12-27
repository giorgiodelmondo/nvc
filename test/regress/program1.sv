// Programs with ports, parameters and several instances
module program1;
    logic       clk = 0;
    logic [7:0] q1 = 0, q2 = 0;
    wire [7:0]  d1, d2;

    always #5 clk = ~clk;

    always @(posedge clk) begin
        q1 <= d1 + 1;
        q2 <= d2 + 1;
    end

    stim #(.STEP(2)) p1 (clk, q1, d1);
    stim #(.STEP(5), .COUNT(4)) p2 (.d(d2), .q(q2), .*);

    initial #1000 $display("not reached");

    final $display("final %0d", $time);
endmodule

program stim #(parameter int STEP = 1, COUNT = 2)
    (input logic clk, input logic [7:0] q, output logic [7:0] d);

    int errors = 0;

    task automatic drive(input logic [7:0] value);
        d = value;
        @(posedge clk);
        // Runs after the non-blocking assignments of the design
        if (q !== value + 1)
            errors++;
    endtask

    initial begin
        for (int i = 0; i < COUNT; i++)
            drive(i * STEP);
        d <= 100;
        @(posedge clk) assert (q == 101);
        $display("step %0d errors %0d time %0d", STEP, errors, $time);
    end

    initial #3 $display("second %0d", STEP);
endprogram
