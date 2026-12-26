// Values, operators and methods of strings
module vstr1;
   string s, t, u;
   string names [0:2];
   localparam string LS = "hello";
   parameter string PS = "par";
   localparam string LIST [0:2] = '{"red", "green", {LS, "!"}};
   int i, n, fails = 0;
   byte c;
   reg [31:0] r;
   reg [95:0] w;
   real x;

   typedef struct { string name; int value; } pair_t;
   pair_t p, q;

   typedef enum { IDLE, BUSY } state_t;
   state_t st;

   task check(input int line, input bit ok);
      if (ok !== 1) begin
         $display("FAILED line %0d", line);
         fails++;
      end
   endtask

   function automatic string twice(string a);
      string both;
      both = {a, a};
      return both;
   endfunction

   function string pick(int k);
      case (k)
         0: pick = "zero";
         1: pick = "one";
         default: pick = $sformatf("n%0d", k);
      endcase
   endfunction

   task split(input string a, output string first, output string rest);
      first = a.substr(0, 0);
      rest = a.substr(1, a.len() - 1);
   endtask

   initial begin
      check(1, s == "" && s.len() == 0);
      s = "abc";
      check(2, s == "abc" && "abc" == s && s != "abd" && s.len() == 3);
      check(3, s < "abd" && s <= "abc" && s > "ab" && s >= "abc" && !(s < "ab"));
      check(4, "b" > s && "aa" < s);
      t = {s, "-", s};
      check(5, t == "abc-abc" && t.len() == 7);
      t = {3{s}};
      check(6, t == "abcabcabc");
      i = 2;
      t = {i{"xy"}};
      check(7, t == "xyxy");
      t = {i{s}};
      check(8, t == "abcabc");
      i = 0;
      t = {i{s}};
      check(9, t == "");

      // Characters
      check(10, s[0] == "a" && s[2] == 8'h63 && s.getc(1) == "b");
      check(11, s[3] == 0 && s[-1] == 0);
      s[1] = "X";
      check(12, s == "aXc");
      s.putc(0, "Q");
      check(13, s == "QXc");
      s[5] = "Z";
      s[0] = 0;
      check(14, s == "QXc");

      // Methods
      s = "Hello World";
      t = s.toupper();
      u = s.tolower();
      check(15, t == "HELLO WORLD" && u == "hello world");
      check(16, s.substr(2, 4) == "llo" && s.substr(3, 2) == "");
      check(17, s.substr(-1, 2) == "" && s.substr(3, 40) == "");
      check(18, s.compare("Hello World") == 0 && s.compare("Help") < 0);
      check(19, s.compare("Hell") > 0 && s.icompare("HELLO WORLD") == 0);
      s = "123abc";
      check(20, s.atoi() == 123 && s.atohex() == 32'h123abc);
      s = "ff_0";
      check(21, s.atohex() == 4080);
      s = "17";
      check(22, s.atooct() == 15 && s.atobin() == 1);
      s = "-12x";
      check(23, s.atoi() == -12);
      s = "3.5e1";
      check(24, s.atoreal() == 35.0);
      n = -45;
      s.itoa(n);
      check(25, s == "-45");
      s.hextoa(255);
      check(26, s == "ff");
      s.octtoa(8);
      check(27, s == "10");
      s.bintoa(5);
      check(28, s == "101");
      s.realtoa(2.5);
      check(29, s == "2.5");

      // Arrays, structures and parameters
      names[0] = "zero";
      names[1] = "one";
      names[2] = {names[0], names[1]};
      check(30, names[2] == "zeroone" && names[2].len() == 7);
      i = 1;
      check(31, names[i] == "one" && names[i][2] == "e");
      names[i][0] = "O";
      names[i].putc(2, "E");
      check(32, names[1] == "OnE");
      names[2].itoa(7);
      check(33, names[2] == "7");
      p = '{"nm", 3};
      q = p;
      q.name = {q.name, "2"};
      check(34, p.name == "nm" && q.name == "nm2" && q.name.len() == 3);
      check(35, LS == "hello" && PS == "par" && LS.len() == 5);
      check(36, LIST[1] == "green" && LIST[2] == "hello!" && LIST[1] < "h");
      i = 0;
      check(37, LIST[i] == "red" && LIST[i + 2] == "hello!");
      names = '{default: "q"};
      check(38, names[0] == "q" && names[2] == "q");

      // Vectors
      r = 32'h41424344;
      s = string'(r);
      check(39, s == "ABCD");
      r = 32'h00410042;
      s = string'(r);
      check(40, s == "AB");
      s = "abc";
      r = 32'(s);
      check(41, r == 32'h00616263);
      n = int'(s);
      check(42, n == 32'h00616263);
      s = "abcdefghijkl";
      w = 96'(s);
      check(43, w == "abcdefghijkl");
      s = string'(w);
      check(44, s == "abcdefghijkl" && $bits(s) == 96);
      r = "wxyz";
      s = {"<", string'(r), ">"};
      check(45, s == "<wxyz>");
      t = "a";
      r = 32'h43424120;
      s = {t, r, t};
      check(46, s == "aCBA a");

      // Other expressions
      s = i == 0 ? "yes" : "no";
      check(47, s == "yes");
      s = i != 0 ? t : LS;
      check(48, s == "hello");
      check(49, s inside {"bye", "hello"} && !(s inside {"x", "y"}));
      case (s)
         "bye": n = 1;
         "hell", "hello": n = 2;
         default: n = 3;
      endcase
      check(50, n == 2);
      n = 0;
      foreach (s[k])
         n += s[k] == "l";
      check(51, n == 2);
      n = 0;
      foreach (LIST[k])
         n++;
      check(52, n == 3);

      // Subprograms
      check(53, twice("ab") == "abab" && twice(twice(t)) == "aaaa");
      check(54, pick(0) == "zero" && pick(1) == "one" && pick(12) == "n12");
      split("xyz", t, u);
      check(55, t == "x" && u == "yz");
      st = BUSY;
      s = st.name();
      check(56, s == "BUSY" && st.name() == "BUSY");
      $sformat(s, "%0d-%s", 12, "ab");
      check(57, s == "12-ab");
      $swrite(s, "v", "w");
      check(58, s == "vw");
      n = $sscanf("key 42", "%s %d", s, i);
      check(59, n == 2 && s == "key" && i == 42);
      s = $sformatf("%s=%0d", s, i);
      check(60, s == "key=42");
      s = "";
      for (i = 0; i < 1000; i++)
         s = {s, "0123456789"};
      check(61, s.len() == 10000 && s[9999] == "9");
      check(62, $sformatf("%s!", s) == {s, "!"});

      if (fails == 0)
         $display("PASSED");
   end
endmodule
