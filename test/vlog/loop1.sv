module loop1;
  int a [0:3];
  int dyn[];
  initial begin
    break;
    if (1) continue;
    foreach (a[i, j, k]) ;
    foreach (a[i]) i = 2;
    foreach (dyn[i]) ;
  end
endmodule
