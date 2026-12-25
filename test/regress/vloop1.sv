module vloop1;
  int log [0:31];
  int n;
  logic [3:0] mem [0:2][4:1];
  logic [5:2] vec;
  int fails = 0;

  task automatic check(input int got, input int want, input int id);
    if (got !== want) begin
      $display("FAILED %0d: got %0d want %0d", id, got, want);
      fails++;
    end
  endtask

  function automatic int first_set(input logic [15:0] v);
    first_set = -1;
    for (int i = 0; i < 16; i++) begin
      if (!v[i]) continue;
      first_set = i;
      break;
    end
  endfunction

  function automatic int nested(input int limit);
    int c = 0;
    for (int i = 0; i < 4; i++) begin
      for (int j = 0; j < 4; j++) begin
        if (j == 2) break;
        if (i == 1) continue;
        c++;
      end
      if (i == limit) return c;
    end
    return c + 100;
  endfunction

  // Constant functions run through the same code during elaboration
  localparam int FS = first_set(16'h0040);
  localparam int NE = nested(2);

  initial begin
    int s, i, k;

    check(FS, 6, 1);
    check(first_set(16'h8000), 15, 2);
    check(first_set(0), -1, 3);
    check(NE, 4, 4);
    check(nested(9), 106, 5);

    // while: continue goes back to the test
    s = 0; i = 0;
    while (i < 10) begin
      i++;
      if (i % 2) continue;
      if (i == 8) break;
      s += i;
    end
    check(s, 12, 6);

    // do while: runs once, continue evaluates the condition
    i = 5; s = 0;
    do s++; while (i < 5);
    check(s, 1, 7);
    i = 0; s = 0;
    do begin
      i++;
      if (i < 4) continue;
      s += i;
    end while (i < 6);
    check(s, 15, 8);
    i = 0;
    do begin i++; if (i == 3) break; end while (1);
    check(i, 3, 9);
    // An unknown condition is false
    i = 0;
    do i++; while (1'bx);
    check(i, 1, 10);

    // repeat: continue still counts
    s = 0; i = 0;
    repeat (6) begin
      i++;
      if (i == 2) continue;
      if (i == 5) break;
      s += i;
    end
    check(s, 8, 11);
    check(i, 5, 12);

    // forever
    i = 0;
    forever begin
      i++;
      if (i < 7) continue;
      break;
    end
    check(i, 7, 13);

    // forever with delays
    i = 0;
    forever begin
      #1 i++;
      if (i == 3) break;
    end
    check($time, 3, 14);

    // for without condition, several variables and steps
    s = 0;
    for (int a = 0, b = 10; ; a++, b--) begin
      if (a == b) break;
      s += b - a;
    end
    check(s, 30, 15);
    s = 0;
    for (int a = 0, b = 10; a < b; a++, b -= 2) s++;
    check(s, 4, 16);
    for (i = 0, k = 3; i < k; i++, k--);
    check(i, 2, 17);

    // continue in for runs the step
    s = 0;
    for (int a = 0; a < 5; a++) begin
      if (a == 2) continue;
      s += a;
    end
    check(s, 8, 18);

    // Loops in branches
    s = 0;
    for (int a = 0; a < 6; a++)
      case (a)
        1: continue;
        4: break;
        default: begin : named
          if (a == 3) continue;
          s += a + 1;
        end
      endcase
    check(s, 4, 19);

    // foreach follows the declared direction, last index fastest
    n = 0; s = 0;
    foreach (mem[a, b]) begin
      if (n == 0) begin check(a, 0, 20); check(b, 4, 21); end
      mem[a][b] = a * 4 + b;
      log[n] = a * 10 + b;
      n++;
    end
    check(n, 12, 22);
    check(log[1], 3, 23);
    check(log[4], 14, 24);
    check(log[11], 21, 25);
    n = 0;
    foreach (mem[a]) n = n * 10 + a + 1;
    check(n, 123, 26);
    n = 0;
    foreach (mem[, b]) n = n * 10 + b;
    check(n, 4321, 27);
    n = 0;
    foreach (mem[a, , c]) n += c;
    check(n, 18, 28);
    n = 0;
    foreach (vec[a]) n = n * 10 + a;
    check(n, 5432, 29);

    // break leaves all dimensions, continue takes the next element
    n = 0;
    foreach (mem[a, b]) begin
      if (b == 3) continue;
      if (a == 1 && b == 2) break;
      n++;
    end
    check(n, 4, 30);

    // return from inside a loop with nested scopes
    if (fails == 0) $display("PASSED");
    $finish;
  end
endmodule
