package view5chk_pkg is
    type rec is record
        valid : bit;
        ready : bit;
    end record;

    view source of rec is
        valid : out;
        ready : in;
    end view;

    procedure drive (signal r : inout rec);
    procedure watch (signal r : in rec);
end package;

package body view5chk_pkg is
    procedure drive (signal r : inout rec) is
    begin
        r.valid <= not r.ready;
    end procedure;

    procedure watch (signal r : in rec) is
    begin
        assert r.ready = '0';
    end procedure;
end package body;

-------------------------------------------------------------------------------

use work.view5chk_pkg.all;

entity view5chk is
    port ( p : view source of rec );
end entity;

architecture test of view5chk is
begin

    main: process is
    begin
        watch(p);                -- OK
        drive(p);                -- Error, P.READY has mode IN
        wait;
    end process;

end architecture;
