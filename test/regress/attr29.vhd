package attr29_pkg is
    type pt is protected
        impure function name return string;
        impure function path return string;
    end protected;
    type t_pack is (a, b);
end package;
package body attr29_pkg is
    type pt is protected body
        impure function name return string is
            variable v : integer;
        begin
            return v'instance_name;
        end function;
        impure function path return string is
        begin
            return path'path_name;
        end function;
    end protected body;
end package body;

entity attr29 is end entity;
use work.attr29_pkg.all;
architecture test of attr29 is
    component comp is end component;
    type t1 is (x, y);
    subtype t2 is integer range 1 to 2;
    file f : std.textio.text;
    shared variable s : pt;
    procedure proc is
        type t3 is (z, w);
        variable v : integer;
    begin
        report v'path_name;
        report t3'path_name;
    end procedure;
begin
    process
    type t4 is (z, w);
    begin
        report comp'path_name;
        report comp'instance_name;
        report t1'path_name;
        report t2'path_name;
        report t4'path_name;
        report f'path_name;
        report t_pack'path_name;
        report natural'path_name;
        proc;
        report s.name;
        report s.path;
        wait;
    end process;
end architecture;
