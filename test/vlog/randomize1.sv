// Errors for std::randomize
module randomize1;
  int a[3]; real r; string s; wire w; int seen;
  initial begin
    void'(std::randomize(5));
    void'(std::randomize(a));
    void'(std::randomize(r));
    void'(std::randomize(s));
    void'(std::randomize(w));
    void'(std::randomize(a[1]));
    void'(std::randomize(seen) with { seen > 3; seen < 8; });
  end
endmodule
