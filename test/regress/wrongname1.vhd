package wrongname1_pkg is
    attribute what : string;
end package;

-------------------------------------------------------------------------------

use work.wrongname1_pkg.all;

entity wrongname1_sub is
    generic ( name : string := "sub" );
    attribute what of wrongname1_sub : entity is name;
end entity;

architecture test of wrongname1_sub is
begin
    assert wrongname1_sub'what = "sub";       -- OK
end architecture;

-------------------------------------------------------------------------------

entity wrongname1 is
end entity;

use work.wrongname1_pkg.all;

architecture test of wrongname1 is
begin

    main: process is
    begin
        assert integer'val(natural) = 0;      -- Error
        report work.wrongname1_sub'what;      -- Error
        wait;
    end process;

end architecture;
