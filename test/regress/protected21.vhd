-- Alias of a method of a protected variable with parameters
entity protected21 is
end entity;

architecture test of protected21 is
    type counter_t is protected
        procedure add (n : in integer; twice : in boolean := false);
        impure function get (offset : integer) return integer;
    end protected;

    type counter_t is protected body
        variable v : integer := 0;
        procedure add (n : in integer; twice : in boolean := false) is
        begin
            v := v + n;
            if twice then
                v := v + n;
            end if;
        end procedure;
        impure function get (offset : integer) return integer is
        begin
            return v + offset;
        end function;
    end protected body;

    shared variable c : counter_t;
    alias add is c.add [integer, boolean];
    alias get is c.get [integer return integer];
begin
    process is
    begin
        add(5);
        add(n => 2, twice => true);
        assert get(1) = 10;
        assert get(offset => 0) = 9;
        wait;
    end process;
end architecture;
