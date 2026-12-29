-- A constant parameter keeps the value that the signal had at the time of
-- the call while the procedure waits
entity proc14_sub is
    generic ( w : integer );
    port ( p : in bit_vector );
end entity;

architecture test of proc14_sub is
    type rec is record
        a : integer;
        b : bit_vector(3 downto 0);
    end record;
    type grec is record
        a : integer;
        b : bit_vector(w - 1 downto 0);
    end record;
    type urec is record
        a : integer;
        b : bit_vector;
    end record;
    type mem is array (natural range <>) of bit_vector(w - 1 downto 0);
    type recs is array (0 to 1) of grec;

    signal n : integer := 1;
    signal v : bit_vector(3 downto 0) := "0001";
    signal s : bit_vector(w - 1 downto 0) := "0001";
    signal l : bit_vector(7 downto 0) := "00010001";
    signal r : rec := (1, "0001");
    signal g : grec := (1, "0001");
    signal u : urec(b(3 downto 0)) := (1, "0001");
    signal m : mem(0 to 1) := ("0001", "0001");
    signal q : recs := ((1, "0001"), (1, "0001"));
    alias t : bit_vector(0 to 3) is s;

    signal done : natural := 0;

    procedure p_int (name : string; x : integer) is
    begin
        wait for 10 ns;
        assert x = 1 report name;
    end procedure;

    procedure p_vec (name : string; x : bit_vector) is
    begin
        assert x = "0001" report name & " (start)";
        wait for 10 ns;
        assert x = "0001" report name;
    end procedure;

    procedure p_con (name : string; x : bit_vector(3 downto 0)) is
    begin
        wait for 10 ns;
        assert x = "0001" report name;
    end procedure;

    procedure p_nest (name : string; x : bit_vector) is
    begin
        p_vec(name, x);
        assert x = "0001" report name;
    end procedure;

    procedure p_rec (name : string; x : rec) is
    begin
        wait for 10 ns;
        assert x = (1, "0001") report name;
    end procedure;

    procedure p_grec (name : string; x : grec) is
    begin
        wait for 10 ns;
        assert x.a = 1 and x.b = "0001" report name;
    end procedure;

    procedure p_urec (name : string; x : urec) is
    begin
        wait for 10 ns;
        assert x.a = 1 and x.b'left = 3 report name;
        assert x.b = "0001" report name;
    end procedure;

    procedure p_mem (name : string; x : mem) is
    begin
        wait for 10 ns;
        assert x = ("0001", "0001") report name;
    end procedure;

    procedure p_recs (name : string; x : recs) is
    begin
        wait for 10 ns;
        assert x(1).a = 1 and x(1).b = "0001" report name;
    end procedure;

    procedure p_sig (signal x : in bit_vector) is
    begin
        assert x = "0001";
        wait for 10 ns;
        assert x = "1111" report "class signal";
    end procedure;
begin
    n <= 9 after 5 ns;
    v <= "1111" after 5 ns;
    s <= "1111" after 5 ns;
    l <= "11111111" after 5 ns;
    r <= (9, "1111") after 5 ns;
    g <= (9, "1111") after 5 ns;
    u <= (9, "1111") after 5 ns;
    m <= ("1111", "1111") after 5 ns;
    q <= ((9, "1111"), (9, "1111")) after 5 ns;

    c1 : p_int("integer", n);
    c2 : process begin p_vec("vector", v); wait; end process;
    c3 : process begin p_con("constrained", v); wait; end process;
    c4 : process begin p_vec("slice", l(3 downto 0)); wait; end process;
    c5 : process begin p_rec("record", r); wait; end process;
    c6 : process begin p_vec("record element", r.b); wait; end process;
    c7 : process begin p_vec("array element", m(1)); wait; end process;
    c8 : process begin p_vec("qualified", bit_vector'(v)); wait; end process;
    c9 : process begin p_vec("port", p); wait; end process;
    c10 : process begin p_grec("generic record", g); wait; end process;
    c11 : process begin p_urec("unconstrained record", u); wait; end process;
    c12 : process begin p_mem("array of vectors", m); wait; end process;
    c13 : process begin p_recs("array of records", q); wait; end process;
    c14 : process begin p_vec("alias", t); wait; end process;
    c15 : process begin p_nest("nested", s); wait; end process;
    c16 : process begin p_vec("conversion", bit_vector(s)); wait; end process;
    c17 : process
    begin
        p_vec("delayed", s'delayed(1 ns));
        -- Several calls in the same process
        wait until s = "1111" for 1 ns;
        for i in 1 to 3 loop
            p_mem("loop", ("0001", "0001"));
        end loop;
        done <= 1;
        wait;
    end process;
    c18 : process begin p_sig(v); wait; end process;
    c19 : process
    begin
        wait for 7 ns;
        p_vec("last value", s'last_value);
        wait;
    end process;

    process is
    begin
        wait for 100 ns;
        assert done = 1;
        wait;
    end process;
end architecture;

-------------------------------------------------------------------------------

entity proc14 is
end entity;

architecture test of proc14 is
    signal p : bit_vector(3 downto 0) := "0001";
begin
    p <= "1111" after 5 ns;
    u : entity work.proc14_sub generic map (4) port map (p);
end architecture;
