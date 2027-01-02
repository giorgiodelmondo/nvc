// Classes with parameters
module class19 #(parameter int P = 6);
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } rec_t;

  class box #(type T = int, int N = 4);
    static int count = 0;
    T item[N];

    function new(T first);
      item[0] = first;
      count++;
    endfunction

    extern function int size();
    extern static function T zero();
  endclass

  function int box::size();
    return N;
  endfunction

  function box::T box::zero();
    return T'(0);
  endfunction

  class colour_box #(int N = 2) extends box #(rec_t, N);
    typedef box #(rec_t, N) base_t;
    function new(rec_t r);
      super.new(r);
    endfunction
    function int others();
      return base_t::count;
    endfunction
  endclass

  // The width of a parameter depends on another one
  class register #(int W = 8, logic [W-1:0] RESET = '1, string NAME = "r");
    logic [W-1:0] q = RESET;
    function int width();
      return $bits(q);
    endfunction
  endclass

  // Use of a class before its declaration
  typedef class node;

  class list #(type T = int);
    node #(T) head;
    int       length;

    function void push(T value);
      node #(T) n = new;
      n.value = value;
      n.next  = head;
      head    = n;
      length++;
    endfunction
  endclass

  class node #(type T = int);
    T         value;
    node #(T) next;
  endclass

  // The parameter is a class
  class animal;
    virtual function string name(); return "animal"; endfunction
  endclass
  class dog extends animal;
    virtual function string name(); return "dog"; endfunction
  endclass
  class maker #(type T = animal);
    static function void make(output T obj);
      obj = new;
    endfunction
  endclass

  // Without parameters the name is the class with the default values
  class plain #(int N = 1);
    static function int get(); return N; endfunction
    static function int mine(); return plain::get(); endfunction
  endclass

  int errors = 0;

  function void check(int line, int got, int want);
    if (got !== want) begin
      $display("line %0d: got %0d want %0d", line, got, want);
      errors++;
    end
  endfunction

  box #(int)           b1, b2;
  box #(.N(4))         b3;    // Same as b1
  box #(byte, P)       b4;
  box #(string, 1)     b5;
  colour_box #(3)      c1;
  register #(4)        r1;
  register #(12, 'h5a) r2;
  register #(P)        r3;
  list #(string)       l1;
  animal               a;
  plain                p1;

  initial begin
    b1 = new(10);
    b2 = b1;
    b3 = new(11);
    b2 = b3;
    b4 = new(-3);
    b5 = new("hello");
    check(`__LINE__, box #(int, 4)::count, 2);
    check(`__LINE__, box #()::count, 2);
    check(`__LINE__, box #(byte, P)::count, 1);
    check(`__LINE__, b2.item[0], 11);
    check(`__LINE__, b4.size(), 6);
    check(`__LINE__, b4.item[0], -3);
    check(`__LINE__, b5.item[0] == "hello", 1);
    check(`__LINE__, box #(byte, 2)::zero(), 0);

    c1 = new(8'h5c);
    check(`__LINE__, c1.item[0].hi, 5);
    check(`__LINE__, c1.size(), 3);
    check(`__LINE__, c1.others(), 1);

    r1 = new; r2 = new; r3 = new;
    check(`__LINE__, r1.q, 15);
    check(`__LINE__, r2.q, 'h5a);
    check(`__LINE__, r2.width(), 12);
    check(`__LINE__, r3.q, 63);

    l1 = new;
    l1.push("one");
    l1.push("two");
    check(`__LINE__, l1.length, 2);
    check(`__LINE__, l1.head.next.value == "one", 1);

    maker #(dog)::make(a);
    check(`__LINE__, a.name() == "dog", 1);

    check(`__LINE__, plain #(5)::mine(), 5);
    check(`__LINE__, p1.get(), 1);

    if (errors == 0) $display("PASSED");
    else $display("FAILED");
  end
endmodule
