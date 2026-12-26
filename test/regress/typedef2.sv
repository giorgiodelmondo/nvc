// Forward type declarations, see 1800-2023 section 6.18
module typedef2;
  typedef enum state_t;
  typedef struct rec_t;
  typedef word_t;
  typedef logic [7:0] word_t;
  typedef enum logic [1:0] { IDLE = 1, BUSY } state_t;
  typedef struct packed { state_t s; word_t w; } rec_t;
  rec_t r;
  initial begin
    r = '{s: BUSY, w: 8'h55};
    if (r === 10'h255 && $bits(rec_t) == 10) $display("PASSED");
    else $display("FAILED %h", r);
  end
endmodule
