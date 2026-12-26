// Strings in events, ports, processes and formatted output
module vstr2_sub #(parameter string TAG = "none")
                  (input string a, output string y);
   string last;
   assign y = {TAG, ":", a};
   always @(a) last = a;
endmodule

module vstr2;
   string s = "init", t, u;
   string y1, y2;
   string words [0:1];
   int count = 0;
   reg clk = 0;
   string reg1;

   vstr2_sub #(.TAG("one")) u1 (.a(s), .y(y1));
   vstr2_sub u2 (.a("lit"), .y(y2));

   always_comb t = {s, "."};
   always @(s) count++;
   always @(posedge clk) reg1 <= {reg1, s.substr(0, 0)};
   initial begin
      wait (s == "go");
      $display("go at %0t", $time);
   end

   initial begin
      #1 $display("[%s] [%s] [%s] [%s]", s, t, y1, y2);
      s = "two";
      #1 $display("[%s] [%s] [%s] %0d", s, t, y1, count);
      s = "two";
      #1 $display("%0d", count);
      s = "go";
      #1 $display("[%s] %0d [%s]", y1, count, u1.last);
      clk = 1;
      #1 clk = 0;
      s = "x";
      #1 clk = 1;
      #1 $display("[%s]", reg1);
      words[0] <= "nba";
      words[1] <= {s, "y"};
      #1 $display("[%s] [%s]", words[0], words[1]);
      u = "100%";
      $display(u);
      $display("[%5s] [%-5s] [%0s] [%s]", "ab", "cd", u, "");
      $write(u, "\n");
      u = "a\nb";
      $display("%0d", u.len());
      $display("%h", s);
      #1 $display(string'(24'h414243), " ", {s, "z"});
      $display("PASSED");
      $finish(0);
   end
endmodule
