module assoc1;
  int    m[string];               // OK
  int    i[int];                  // OK
  byte   b[byte];                 // OK
  int    u[*];                    // OK
  int    q[$], f[3];
  int    k;
  string s;
  real   r;
  initial begin
    m["a"] = 1;                   // OK
    k = m.first(s);               // OK
    m = '{"a": 1, default: 2};    // OK
    m.delete();                   // OK
    void'(i.next(k));             // OK
    foreach (m[j]) s = j;         // OK
    k = u.num();                  // OK
    m[5] = 1;                     // Error
    i[1.5] = 2;                   // Error
    k = m.first(k);               // Error
    foreach (u[z]) k++;           // Error
    q = m;                        // Error
    m = i;                        // Error
    m = new[3];                   // Error
    k = m[1:2];                   // Error
    k = i.first(3);               // Error
    q = '{1: 2};                  // Error
    k = m;                        // Error
    m["a"] <= 3;                  // Error
    k = $high(m);                 // Error
    i = b;                        // Error
    f = i;                        // Error
  end
endmodule
