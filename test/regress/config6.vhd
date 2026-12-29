-- Configuration specification, counter and state machine
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity cnt is generic(w:natural); port(clk,rst: in std_logic; q: buffer
   unsigned(w-1 downto 0); c: out std_logic); end; architecture r of cnt is
   begin process(clk,rst) begin if rst='1' then q<=(others=>'0'); elsif
   rising_edge(clk) then q<=q+1; end if; end process; c<=and q; end;
library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity config6 is end; architecture a of config6 is component cnt is
   generic(w:natural:=4); port(clk,rst: in std_logic; q: buffer unsigned(w-1
   downto 0); c: out std_logic); end component; signal clk: std_logic:='0';
   signal rst: std_logic:='1'; signal q: unsigned(2 downto 0); signal c:
   std_logic; signal stop: boolean; type st is (idle,run,done); signal s: st;
   type mem is array(0 to 7) of unsigned(7 downto 0); signal m:
   mem:=(others=>(others=>'0')); function p(x:unsigned) return std_logic is
   variable r: std_logic:='0'; begin for i in x'range loop r:=r xor x(i); end
   loop; return r; end;
 for u: cnt use entity work.cnt(r) generic map(w=>w) port
    map(clk=>clk,rst=>rst,q=>q,c=>c); begin clk<=not clk after 5 ns when not
    stop; u: cnt generic map(3) port map(clk,rst,q,c);
 process(clk) begin if rising_edge(clk) and rst='0' then
    m(to_integer(q))<=resize(q*q,8); case s is when idle=>s<=run; when
    run=>if c then s<=done; end if; when others=>null; end case; end if; end
    process;
 process begin wait for 12 ns; rst<='0'; wait until s=done; assert now=85 ns
    report time'image(now) severity failure; wait for 1 ns; assert m(6)=36
    and m(7)=49 and p(m(7))='1' severity failure; rst<='1'; wait for 0 ns;
    wait for 0 ns; assert q=0 severity failure; stop<=true; wait; end
    process; end;
