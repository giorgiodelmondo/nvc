package mailbox1_pkg;
  typedef enum { IDLE, RUN } state_t;
  typedef struct {
    int          id;
    logic [71:0] data;
  } item_t;
endpackage

module mailbox1;
  import mailbox1_pkg::*;
  typedef mailbox #(item_t) box_t;

  box_t                  mb = new(1);
  std::mailbox #(state_t) ms = new;
  mailbox                any = new;
  mailbox #(real)        mr = new;
  mailbox #(logic [99:0]) mw = new;
  mailbox #(int)         arr[2], order, copy;
  state_t                st;
  string                 str;
  real                   x;
  logic [7:0]            b;
  logic [99:0]           w;
  int                    n;

  function automatic int left(box_t q);
    return q.num;
  endfunction

  task automatic receive(ref box_t q, output item_t t);
    q.get(t);
  endtask

  // Waits for space after the first one
  initial
    for (int i = 0; i < 3; i++) begin
      automatic item_t t;
      t.id   = i;
      t.data = { 8'h1, 64'(i) };
      mb.put(t);
      $display("%0t put %0d", $time, i);
    end

  initial begin
    #1;
    repeat (3) begin
      automatic item_t t;
      #5 receive(mb, t);
      $display("%0t get %0d %h", $time, t.id, t.data);
    end
    $display("left %0d", left(mb));

    n = mb.try_put(item_t'{ 7, 72'hx });
    $write("%0d ", n);
    n = mb.try_put(item_t'{ 8, 72'h0 });
    $display("%0d", n);

    ms.put(RUN);
    ms.peek(st);
    $display("%s %0d", st.name(), ms.num());
    mr.put(3);
    mr.get(x);
    $display("%.1f", x);
    mw.put(100'hz_1234_xxxx_0000_0000_0000_0001);
    mw.get(w);
    $display("%h", w);

    // Messages with different types
    any.put(8'hz1);
    any.put("text");
    any.put(1.5);
    $write("%0d ", any.try_get(str));
    $write("%0d %h ", any.try_get(b), b);
    any.get(str);
    $write("%s ", str);
    any.get(x);
    $display("%.1f %0d", x, any.try_peek(x));

    // Processes are served in the order of arrival
    foreach (arr[i]) arr[i] = new;
    order = arr[1];
    copy  = order;
    fork
      begin automatic int v; copy.get(v); $display("%0t first %0d", $time, v); end
      begin automatic int v; copy.peek(v); $display("%0t peek %0d", $time, v); end
      begin automatic int v; copy.get(v); $display("%0t second %0d", $time, v); end
      begin
        #5 order.put(10);
        #5 order.put(20);
      end
    join
    $display("%0d %0d %b", arr[0].num(), arr[1].num(), copy == arr[1]);

    // A process which was terminated does not receive the message
    fork
      begin automatic int v; copy.get(v); $display("never"); end
      #1;
    join_any
    disable fork;
    copy.put(77);
    copy.get(n);
    $display("%0d", n);
  end
endmodule
