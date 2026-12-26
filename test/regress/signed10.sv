module signed10;
  // Elements of an array of signed vectors are signed but their bits
  // are not
  integer m [0:3];
  reg signed [7:0] b [0:3];
  reg signed [7:0] c [0:1][2:0];
  reg [7:0] u [0:3];
  reg signed [7:0] s;
  integer r, i;
  reg failed = 0;

  task check(input signed [31:0] got, input signed [31:0] want, input integer id);
    if (got !== want) begin
      $display("FAILED %0d: got %0d want %0d", id, got, want);
      failed = 1;
    end
  endtask

  function automatic integer local_array(input integer x);
    reg signed [7:0] a [0:3];
    begin
      a[x] = -3;
      local_array = a[x] * 2;
    end
  endfunction

  initial begin
    i = 1;
    m[1] = -5; b[2] = -7; c[1][2] = -9; u[0] = 8'hf0; s = -1;
    check(m[1] < 0, 1, 1); check(m[i] / 2, -2, 2);
    check(b[2] < 0, 1, 3); check(b[i + 1] >>> 1, -4, 4);
    r = b[2]; check(r, -7, 5);
    r = b[2] + s; check(r, -8, 6);
    check(c[1][2], -9, 7); check(c[i][2] / 3, -3, 8);
    check(u[0], 240, 9);
    // Bit and part selects of an element are unsigned
    check(b[2][7:0], 249, 10); check(b[2][7], 1, 11);
    check(c[1][2][7:4], 15, 12);
    check(m[1][3:0], 11, 13); check(s[7:0], 255, 14);
    check(local_array(2), -6, 15);
    case (b[2])
      -7: ;
      default: check(0, 1, 16);
    endcase
    if (!failed) $display("PASSED");
  end
endmodule
