-- Signal attributes
entity attr25 is end; architecture a of attr25 is signal s: integer:=0;
   signal b: bit; signal d1,st: integer:=0; signal qq,sst: boolean; signal
   tr: bit; signal v: bit_vector(3 downto 0); signal n: integer:=0;
begin d1<=s'delayed(2 ns); qq<=s'quiet(3 ns); sst<=s'stable(3 ns);
   tr<=s'transaction; process(tr) begin n<=n+1; end process; process(all)
   begin b<=v(0) xor v(1); end process;
 process begin wait for 5 ns; s<=1; wait for 1 ns; assert d1=0 and not sst
    and not qq severity failure; wait for 1 ns; wait for 0 ns; assert d1=1
    severity failure; s<=1; wait for 1500 ps; assert sst=true and not qq
    severity failure; wait for 5 ns; assert qq severity failure; assert n>=3
    and n<=4 report integer'image(n) severity failure; v<="0001"; wait for 1
    ns; assert b='1' severity failure; assert attr25'path_name=":attr25:" and
    s'instance_name=":attr25(a):s" and s'simple_name="s" severity failure;
    assert v'driving_value="0001" severity failure; wait; end process; end;
