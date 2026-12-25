// File functions and multichannel descriptors
module fileio1;
  integer m1, m2, fd, r, a, b, c, i;
  reg [7:0] ch; reg [15:0] w16; reg [8*5-1:0] s5; reg [8*40-1:0] line, msg;
  reg [11:0] w12; reg [7:0] mem[0:7]; reg [15:0] mem2[2:5]; real x, y;
  reg [99:0] w100;
  initial begin
    m1 = $fopen("fileio1_1.txt"); m2 = $fopen("fileio1_2.txt");
    $display("%h %h", m1, m2);
    $fdisplay(m1 | m2 | 1, "both %0d", 5);
    $fwrite(m1, "one\n"); $fdisplayh(m2, 8'hab);
    $fclose(m1); $fclose(m2);
    fd = $fopen("fileio1_1.txt", "r"); $display("%h", fd);
    while (!$feof(fd)) begin r = $fgets(line, fd); $display("%0d <%0s>", r, line); end
    r = $fgetc(fd); $display("%0d", r); $fclose(fd);
    fd = $fopen("fileio1_3.txt", "w+");
    $fwrite(fd, "12,34 -5 abc 7f 1.5e2 xyz\nQ 2.5 long line here 1x0z");
    r = $fseek(fd, 0, 0); $display("tell %0d", $ftell(fd));
    r = $fscanf(fd, "%d,%d %d %s %h %f", a, b, c, s5, w16, x); $display("%0d: %0d %0d %0d %s %h %f", r, a, b, c, s5, w16, x);
    r = $fscanf(fd, "%*s\n%c %g", ch, y); $display("%0d: %c %g", r, ch, y);
    r = $fgets(s5, fd); $display("%0d <%s>", r, s5);
    r = $fscanf(fd, "%s %3s%s %b", line, w100, s5, w12); $display("%0d: %0s %0s %0s %b", r, line, w100, s5, w12);
    r = $fscanf(fd, "%d", a); $display("eof %0d %0d", r, a);
    r = $rewind(fd); ch = $fgetc(fd); $display("%c", ch); r = $ungetc("Z", fd); ch = $fgetc(fd); $display("%c", ch);
    $fseek(fd, 0, 2); $fwrite(fd, "END"); r = $fseek(fd, -3, 2); r = $fgets(s5, fd); $display("%0s", s5);
    $fclose(fd);
    fd = $fopen("fileio1_4.bin", "wb");
    for (i = 0; i < 12; i = i + 1) $fwrite(fd, "%c", 8'h30 + i);
    $fclose(fd);
    fd = $fopen("fileio1_4.bin", "rb");
    r = $fread(w16, fd); $display("%0d %h", r, w16);
    r = $fread(w12, fd); $display("%0d %h", r, w12);
    r = $fread(mem, fd, 6); $display("%0d %h %h %h", r, mem[5], mem[6], mem[7]);
    r = $fread(mem2, fd, 3, 2); $display("%0d %h %h %h %h", r, mem2[2], mem2[3], mem2[4], mem2[5]);
    r = $fread(mem2, fd, , 1); $display("%0d %h %h", r, mem2[2], mem2[3]);
    r = $fread(w16, fd); $display("%0d %h", r, w16);
    $fclose(fd);
    fd = $fopen("nodir/none.txt", "r"); r = $ferror(fd, msg); $display("%0d %0d %0s", fd, r, msg);
    $fdisplay(fd, "nothing");
    $fdisplay(32'h8000_0001, "stdout"); 
    r = $sscanf("10 0x20 zz", "%d 0x%h %d", a, b, c); $display("%0d %0d %h", r, a, b);
    r = $sscanf("abc", "%d", a); $display("%0d", r);
    r = $sscanf("", "%d", a); $display("%0d", r);
    r = $sscanf("50%", "%d%%", a); $display("%0d %0d", r, a);
    r = $sscanf("3.7 99", "%f %3d", a, x); $display("%0d %0d %f", r, a, x);
    r = $sscanf("12345", "%2d%3d", a, b); $display("%0d %0d %0d", r, a, b);
    r = $sscanf("x 1_0", "%d %b", a, b); $display("%0d %0d %0d", r, a, b);
    $fflush; $fflush(fd);
  end
endmodule
