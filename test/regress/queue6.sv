// Compare with an array of fixed size and check that memory is freed
module queue6;
  typedef struct { int id; string name; int tail[$]; } rec;

  localparam N = 64;

  int q[$], model[N], head = 0, count = 0;
  int unsigned seed = 1;
  rec recs[$];
  int d[], nested[$][$];

  function int unsigned rnd(int unsigned limit);
    seed = seed * 1103515245 + 12345;
    return (seed >> 8) % limit;
  endfunction

  function automatic int fill(int n);
    int tmp[] = new[n];
    foreach (tmp[i]) tmp[i] = i;
    return tmp.sum();
  endfunction

  task check;
    if (q.size() != count) $fatal(1, "size %0d %0d", q.size(), count);
    foreach (q[i])
      if (q[i] != model[(head + i) % N]) $fatal(1, "element %0d", i);
  endtask

  initial begin
    for (int i = 0; i < 200000; i++) begin
      case (rnd(4))
        0: if (count < N) begin
             q.push_back(i);
             model[(head + count) % N] = i;
             count++;
           end
        1: if (count < N) begin
             q.push_front(i);
             head = (head + N - 1) % N;
             model[head] = i;
             count++;
           end
        2: if (count > 0) begin
             if (q.pop_back() != model[(head + count - 1) % N])
               $fatal(1, "pop_back");
             count--;
           end
        3: if (count > 0) begin
             if (q.pop_front() != model[head]) $fatal(1, "pop_front");
             head = (head + 1) % N;
             count--;
           end
      endcase
      if (i % 1000 == 0) check;
    end
    check;

    for (int i = 0; i < 100000; i++) begin
      rec r;
      r.id = i;
      r.name = i % 2 ? "odd" : "even";
      r.tail = '{i, i + 1};
      recs.push_back(r);
      nested.push_back(r.tail);
      if (recs.size() > 10) begin
        void'(recs.pop_front());
        void'(nested.pop_front());
      end
      d = new[rnd(100)](d);
      if (fill(10) != 45) $fatal(1, "fill");
    end

    foreach (recs[i])
      if (recs[i].id != 99990 + i || recs[i].tail[1] != 99991 + i
          || nested[i][0] != 99990 + i
          || recs[i].name != (i % 2 ? "odd" : "even"))
        $fatal(1, "record %0d", i);

    $display("PASSED");
  end
endmodule
