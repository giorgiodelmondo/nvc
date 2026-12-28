// Statement randcase and function std::randomize without constraints
module randcase1;
  typedef enum logic [3:0] {A = 1, B = 5, C = 9} e_t;
  typedef struct packed {logic [2:0] x; logic y;} s_t;
  int n[4], w1 = 2; e_t e; int ok; logic [69:0] wide, acc; s_t s; byte by; int cnt[16];
  function automatic int fr();
    int loc; bit [3:0] k;
    void'(std::randomize(loc, k));
    return loc;
  endfunction
  initial begin
    repeat (4000) randcase
      1: n[0]++;
      w1: begin n[1]++; end
      0: n[2]++;
      w1 - 1: n[3]++;
    endcase
    $display("%0d %0d %0d", n[2], n[0] > 800 && n[0] < 1200, n[1] > 1800 && n[1] < 2200);
    randcase 0: $display("bad"); w1 - 2: $display("bad"); endcase
    for (int i = 0; i < 3; i++) randcase 1: if (i == 1) break; endcase
    acc = 0;
    repeat (200) begin
      ok = std::randomize(e, wide, s, by);
      if (ok != 1 || !(e inside {A, B, C})) $display("bad %0d", e);
      acc |= wide; cnt[e]++;
    end
    $display("%b %0d %0d", &acc, cnt[1] > 30 && cnt[5] > 30 && cnt[9] > 30, fr() != fr());
    if (!randomize(by)) $display("bad");
    assert (std::randomize(by));
    std::randomize(by);
    $display("done");
  end
endmodule
