// $ferror after an operation which is not valid
module ferror1;
  integer       fd, res, err;
  reg [639:0]   str;

  initial begin
    fd = $fopen("ferror1.txt", "w+");
    $fwrite(fd, "abc");

    res = $fseek(fd, 0, 4);
    err = $ferror(fd, str);
    if (res != -1 || err == 0 || str == 0) $display("FAILED 1 %0d %0d", res, err);
    err = $ferror(fd, str);
    if (err == 0) $display("FAILED 2");

    // The next operation clears the error
    res = $ftell(fd);
    err = $ferror(fd, str);
    if (res != 3 || err != 0 || str != 0) $display("FAILED 3 %0d %0d", res, err);

    res = $fseek(fd, -1, 0);
    err = $ferror(fd, str);
    if (res != -1 || err == 0) $display("FAILED 4 %0d %0d", res, err);
    res = $rewind(fd);
    err = $ferror(fd, str);
    if (res != 0 || err != 0) $display("FAILED 5 %0d %0d", res, err);
    $fclose(fd);

    // A multichannel descriptor has no error state
    err = $ferror(1, str);
    if (err == 0) $display("FAILED 6");

    $display("PASSED");
  end
endmodule
