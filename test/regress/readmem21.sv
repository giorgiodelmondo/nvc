// $readmemh into an array which is a local variable
module readmem21;
  logic [7:0] out [4:9];
  initial begin : main
    bit [7:0] image [4:9];
    automatic logic [3:0] nib [8];
    for (int i = 4; i <= 9; i++) out[i] = i * 16 + i;
    $writememh("readmem21.txt", out);
    $readmemh("readmem21.txt", image);
    foreach (image[i]) if (image[i] !== i * 17) $display("FAILED: %0d %h", i, image[i]);
    $readmemh("readmem21.txt", image, 8, 5);
    if (image[8] !== 8'h44 || image[5] !== 8'h77 || image[9] !== 8'h99) $display("FAILED: range");
    nib[7] = 4'h3;
    $writememb("readmem21.txt", nib);
    nib[7] = 4'h4;
    $readmemb("readmem21.txt", nib);
    if (nib[7] !== 4'h3 || nib[0] !== 4'bx) $display("FAILED: small");
    $display("PASSED");
  end
endmodule
