module queue1;
  mailbox #(int)    m;
  mailbox #(string) t;
  mailbox           u;
  semaphore         s;
  int               i, a[2];
  string            str;
  initial begin
    i = m;                    // Error
    m = 3;                    // Error
    m = t;                    // Error
    s = m;                    // Error
    i = m.get(i);             // Error
    m.put();                  // Error
    s.put(1, 2);              // Error
    m.put("abc");             // OK
    m.get(str);               // Error
    i = m + 1;                // Error
    u.put(a);                 // Error
    m.get(3);                 // Error
    wait (m.num() > 0);       // Error
    s = new(1, 2);            // Error
    s.get("a", 3);            // Error
    m = null;                 // OK
    if (m == null) i = 1;     // OK
    void'(m.try_get(i));      // OK
  end
  always_comb s.get();        // Error
  function void f();
    m.put(1);                 // Error
  endfunction
endmodule
