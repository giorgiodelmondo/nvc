-- Alias of a package in another package
package alias17_inner is
    constant k : integer := 5;
    type t is (one, two);
end package;

package alias17_outer is
    alias inner is work.alias17_inner;
    alias alias17_inner is work.alias17_inner;
    constant c : integer := inner.k + 1;
end package;

use work.alias17_outer.all;

entity alias17 is
end entity;

architecture test of alias17 is
    signal s : inner.t := inner.two;
begin

    p1: process is
    begin
        assert inner.k = 5;
        assert alias17_inner.k = 5;
        assert c = 6;
        assert inner.t'pos(s) = 1;
        assert inner.t'image(s) = "two";
        wait;
    end process;

end architecture;
