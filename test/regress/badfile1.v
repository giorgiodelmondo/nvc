// The simulation continues after an invalid file descriptor
module badfile1;
  integer a, b;
  reg [31:0] v;
  initial begin
    a = 0;
    $monitor("%0t a=%0d", $time, a);
    #1 a = 1;
    #1 a = 2;
    $monitoroff;
    #1 a = 3;
    #1 $monitoron;
    #1 a = 4;
    #1 $monitoroff;
    $display("100%");
    $fclose(77);
    $fdisplay(0, "none");
    $fdisplay(12345, "a%0db", 5);
    b = $fgetc(55);
    $display("fgetc %0d", b);
    b = $feof(32'h8000_0100);
    $display("feof %0d", b);
    b = $fgets(v, 55);
    $display("fgets %0d", b);
    b = $fread(v, 55);
    $display("fread %0d", b);
    b = $fscanf(55, "%d", a);
    $display("fscanf %0d", b);
    b = $ftell(55);
    $display("ftell %0d", b);
    b = $fseek(55, 0, 0);
    $display("fseek %0d", b);
    b = $rewind(55);
    $display("rewind %0d", b);
    b = $ungetc(65, 55);
    $display("ungetc %0d", b);
  end
endmodule
