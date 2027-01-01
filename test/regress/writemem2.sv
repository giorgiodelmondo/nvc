// The files of $writememh and $writememb of an associative array have the
// address of each element, see 1800-2023 section 21.5.3
module writemem2;
  logic [7:0] aa [int], back [longint];
  string lines [$];
  int errors = 0;

  function automatic void get_lines();
    string s;
    int f = $fopen("writemem2.txt", "r");
    lines.delete();
    while ($fgets(s, f) != 0) lines.push_back(s);
    $fclose(f);
  endfunction

  task check(input int n, input string want [$]);
    get_lines();
    if (lines.size() != want.size()) begin
      $display("FAILED %0d: %p", n, lines);
      errors++;
    end
    else foreach (want[i])
      if (lines[i] != {want[i], "\n"}) begin
        $display("FAILED %0d: line %0d is %s", n, i, lines[i]);
        errors++;
      end
  endtask

  initial begin
    aa[1000] = 8'h11; aa[3] = 8'h33; aa[9] = 8'bx;
    $writememh("writemem2.txt", aa);
    check(1, '{"@3", "33", "@9", "xx", "@3e8", "11"});
    $readmemh("writemem2.txt", back);
    if (back.num() != 3 || back[3] !== 8'h33 || back[1000] !== 8'h11) begin
      $display("FAILED %p", back);
      errors++;
    end
    $writememb("writemem2.txt", aa, 4);
    check(2, '{"@9", "xxxxxxxx", "@3e8", "00010001"});
    $writememh("writemem2.txt", aa, 10, 2);
    check(3, '{"@9", "xx", "@3", "33"});
    $writememh("writemem2.txt", aa, 3, 9);
    check(4, '{"@3", "33", "@9", "xx"});
    if (errors == 0) $display("PASSED");
  end
endmodule
