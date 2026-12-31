// $system runs a command
module system1;
  int r, f;
  string s;
  initial begin
    if ($system() == 0) $fatal(1, "no shell");
    if ($system("exit 0") != 0) $fatal(1, "zero");
    r = $system("exit 3");
    if (r == 0) $fatal(1, "three");
    $system("echo hello>system1.txt");
    f = $fopen("system1.txt", "r");
    if ($fgets(s, f) == 0 || s.substr(0, 4) != "hello") $fatal(1, "echo %s", s);
    $fclose(f);
    $display("PASSED");
  end
endmodule
