-- Actual in a binding indication from a package which is only visible in
-- the configuration
package config7_types is
    type t_ints is array (0 to 3) of integer;
end package;

use work.config7_types.all;

package config7_const is
    constant c : t_ints := (others => 5);
end package;

use work.config7_types.all;

entity config7_check is
    generic ( i : t_ints );
end entity;

architecture test of config7_check is
begin
    process is
    begin
        assert i(0) = 5 and i(3) = 5 severity failure;
        wait;
    end process;
end architecture;

entity config7_ent is
end entity;

architecture test of config7_ent is
    component check is
    end component;
begin
    u : check;
end architecture;

use work.config7_const.all;

configuration config7 of config7_ent is
    for test
        for u : check
            use entity work.config7_check
                generic map ( i => c );
        end for;
    end for;
end configuration;
