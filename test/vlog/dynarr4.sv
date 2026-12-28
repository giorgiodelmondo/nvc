module dynarr4;
  int d[], q[$], f[3], bq[$:7], y;
  string s[$];
  real r[$];
  int dd[][];
  typedef struct { int a; int m[$]; } rec;
  rec x, xs[$];
  event e;
  initial begin
    q.push_back(1);                     // OK
    q = {q, 1, d, f};                   // OK
    q = '{1, 2};                        // OK
    q[0:1] = d;                         // Error
    q = s;                              // Error
    q = r;                              // Error
    d = 5;                              // Error
    q = new[3];                         // Error
    d = q + 1;                          // Error
    if (d) y = 1;                       // Error
    dd = d;                             // Error
    d[0] = d;                           // Error
    d = '{default: 1};                  // Error
    s.push_back(1);                     // Error
    d.push_back(1);                     // Error
    q.push_back();                      // Error
    y = q.nope();                       // Error
    q.sort with (q);                    // Error
    f.push_back(1);                     // Error
    y = f.sum with (item.index + item); // OK
    y = x.m.size() + xs[0].m[$];        // OK
    d <= f;                             // Error
    xs[0].a <= 1;                       // Error
    f[$] = 1;                           // Error
    force d[0] = 1;                     // Error
    @(q);                               // Error
    y = q == s;                         // Error
    foreach (q[i, j]) ;                 // Error
    y = q.size() inside {q, [1:3]};     // OK
    y = {>>{q}};                        // Error
    {>>{q}} = y;                        // Error
    y = {<<{x}};                        // Error
  end
  assign q[0] = 1;                      // Error
endmodule
