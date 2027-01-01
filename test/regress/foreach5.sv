// The bits of packed structures as the last dimension of a foreach loop
module foreach5;
  typedef struct packed {
    logic       flag;
    logic [3:0] count;
  } value_t;

  value_t       v;
  value_t [1:0] p;
  value_t       u[2];
  value_t       q[$];
  value_t       d[];
  value_t       a[int];

  int acc, n;

  initial begin
    v = 5'b10110;

    acc = 0;
    foreach (v[i]) acc = 2 * acc + v[i];
    if (acc != 5'b10110) $fatal(1, "got %0d", acc);

    p = {v, 5'b00001};
    acc = 0;
    foreach (p[i, j]) acc = 2 * acc + p[i][j];
    if (acc != 10'b1011000001) $fatal(1, "got %0d", acc);

    u = '{v, 5'b00011};
    acc = 0;
    foreach (u[i, j]) acc = 2 * acc + u[i][j];
    if (acc != 10'b1011000011) $fatal(1, "got %0d", acc);

    q = {5'b00100, v, 5'b00001};
    acc = 0;
    foreach (q[i, j]) acc = 2 * acc + q[i][j];
    if (acc != 15'b001001011000001) $fatal(1, "got %0d", acc);

    d = new[2];
    d[0] = v;
    d[1] = 5'b01010;
    acc = 0;
    foreach (d[i, j]) acc = 2 * acc + d[i][j];
    if (acc != 10'b1011001010) $fatal(1, "got %0d", acc);

    a[7] = v;
    a[-3] = 5'b11111;
    acc = 0;
    foreach (a[i, j]) acc = 2 * acc + a[i][j];
    if (acc != 10'b1111110110) $fatal(1, "got %0d", acc);

    foreach (q[, j]) n++;
    if (n != 5) $fatal(1, "got %0d", n);

    $display("PASSED");
  end
endmodule
