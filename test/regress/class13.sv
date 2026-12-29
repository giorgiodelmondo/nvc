// Life time of objects in mailboxes, default arguments with members,
// events of objects that are replaced during the wait
package p1;
    class c_t;
        int a = 1;
    endclass
endpackage

package p2;
    class c_t;
        int b = 2;
    endclass
endpackage

module class13;
    class item_t;
        int    v;
        event  done;
        logic  clk;
        item_t next;

        function new(int v);
            this.v = v;
        endfunction

        function int get(int k = v);
            if (next != null)
                return next.get();
            return k;
        endfunction

        function int twice(int k = get() * 2);
            return k;
        endfunction

        virtual task add(output int r, input int k = v);
            #1 r = k + v;
        endtask
    endclass

    mailbox #(item_t) mb = new;
    mailbox #(item_t) tight = new(1);
    int   errors = 0, woke = 0, edges = 0, r;
    p1::c_t a1, a2;
    p2::c_t b1, b2;
    item_t  x, y, o, s, old, c;

    initial begin
        // The only references to these objects are in the mailboxes
        for (int i = 0; i < 4; i++) begin
            o = new(i);
            mb.put(o);
        end
        fork
            for (int i = 10; i < 12; i++) begin
                automatic item_t t = new(i);
                tight.put(t);
            end
        join_none
        o = null;
        #1;
        for (int i = 0; i < 2000000; i++)
            o = new(-1);
        for (int i = 0; i < 4; i++) begin
            mb.get(o);
            if (o.v !== i) errors++;
        end
        for (int i = 10; i < 12; i++) begin
            tight.get(o);
            if (o.v !== i) errors++;
        end
        if (errors != 0) $display("FAILED mailbox %0d", errors);

        // The default value of an argument uses the object of the call
        x = new(1);
        y = new(2);
        x.next = y;
        if (x.get(0) !== 2 || y.get() !== 2) begin
            $display("FAILED default %0d", x.get(0));
            errors++;
        end
        if (x.twice() !== 4 || y.twice(5) !== 5) errors++;
        y.add(r);
        if (r !== 4) errors++;

        // Classes with the same name in two packages
        a1 = new; a1.a = 5;
        b1 = new; b1.b = 6;
        a2 = new a1;
        b2 = new b1;
        if (a2.a !== 5 || b2.b !== 6 || a2 == a1) errors++;

        // The process waits for the event of the first object
        s = new(0);
        c = new(0);
        c.clk = 0;
        ->s.done;
        #1 old = s;
        fork
            begin
                @(s.done);
                woke = $time;
            end
            forever @(posedge c.clk) edges++;
        join_none
        #1 s = new(1);
        #1 ->s.done;
        #1 s = null;
        #1 if (woke != 0) errors++;
        ->old.done;
        #1 if (woke != $time - 1) errors++;

        c = null;
        #1 c = new(0);
        c.clk = 0;
        #1 c.clk = 1;
        #1 if (edges !== 1) begin
            $display("FAILED edges %0d", edges);
            errors++;
        end

        if (errors == 0) $display("PASSED");
        else $display("FAILED %0d", errors);
        $finish;
    end
endmodule
