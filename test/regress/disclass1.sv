// Disable a task of a class from another method
module disclass1;
    int n = 0;

    class worker;
        static task stop();
            disable run;
        endtask
        static task run();
            forever #10 n++;
        endtask
    endclass

    initial begin
        fork
            worker::run();
        join_none
        #35 worker::stop();
        #40;
        if (n != 3) $fatal(1, "n = %0d", n);
        $display("PASSED");
    end
endmodule
