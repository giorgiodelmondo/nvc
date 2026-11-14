entity tcldbg1 is
end entity;

architecture test of tcldbg1 is
    signal count : integer := 0;
    signal pulse : bit := '0';

    function double (x : integer) return integer is
        variable r : integer;
    begin
        r := x * 2;
        return r;
    end function;

    procedure bump (variable v : inout integer; step : in integer) is
    begin
        v := v + step;
    end procedure;

    procedure toggle (signal s : out bit; n : in integer;
                      variable acc : inout integer;
                      variable bits : inout bit_vector;
                      tag : in string) is
        variable k : integer := 0;
    begin
        while k < n loop
            s <= '1';
            wait for 1 ns;
            k := k + 1;
            acc := acc + k;
            bits(k) := '1';
        end loop;
        s <= '0';
    end procedure;

    type pair is record
        a : integer;
        b : bit;
    end record;
begin

    counter: process is
        variable total : integer := 0;
        variable name  : string(1 to 3) := "abc";
        variable flags : bit_vector(3 downto 0) := "0101";
        variable ratio : real := 1.5;
        variable both  : pair := (7, '1');
    begin
        for i in 1 to 3 loop
            total := total + double(i);
            bump(total, 1);
            count <= total;
            wait for 10 ns;
        end loop;
        wait;
    end process;

    pulser: process is
        type int_ptr is access integer;
        type int_array is array (1 to 2) of integer;
        variable sum  : integer := 100;
        variable mask : bit_vector(0 to 3) := "0000";
        variable ptr  : int_ptr;
        variable ints : int_array := (1, 2);
    begin
        wait for 5 ns;
        toggle(pulse, 2, sum, mask, "hello");
        wait;
    end process;

end architecture;
