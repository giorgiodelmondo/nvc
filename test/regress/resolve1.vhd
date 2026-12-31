entity resolve1 is
end entity;

architecture test of resolve1 is
    type lvl is ('U', '0', '1');
    type lvl_vec is array (natural range <>) of lvl;
    type lvl_vec3 is array (natural range <>) of lvl_vec(0 to 2);

    function merge (v : lvl_vec3) return lvl_vec is
        variable r : lvl_vec(0 to 2) := (others => 'U');
    begin
        for i in v'range loop
            for j in r'range loop
                if v(i)(j) /= 'U' then
                    r(j) := v(i)(j);
                end if;
            end loop;
        end loop;
        return r;
    end function;

    subtype rvec is merge lvl_vec;
    subtype rvec3 is rvec(0 to 2);

    signal s1 : rvec(0 to 2);
    signal s2 : rvec3;
    signal s3 : merge lvl_vec(0 to 2);
    signal s4 : rvec3;

    type int_vec is array (natural range <>) of integer;
    type pair is array (0 to 1) of integer;
    type pair_vec is array (natural range <>) of pair;

    function sum (v : pair_vec) return pair is
        variable r : pair := (others => 100 * v'length);
    begin
        for i in v'range loop
            r(0) := r(0) + v(i)(0);
            r(1) := r(1) + v(i)(1);
        end loop;
        return r;
    end function;

    subtype rpair is sum pair;

    signal p1 : rpair := (5, 6);

    type rec is record
        a : integer;
        b : rpair;
        c : integer;
    end record;

    signal r1 : rec := (1, (2, 3), 4);

    type rec2 is record
        x, y : integer;
    end record;

    type rec2_vec is array (natural range <>) of rec2;

    function sum (v : rec2_vec) return rec2 is
        variable r : rec2 := (1000 * v'length, 2000 * v'length);
    begin
        for i in v'range loop
            r.x := r.x + v(i).x;
            r.y := r.y + v(i).y;
        end loop;
        return r;
    end function;

    subtype rrec2 is sum rec2;

    type rec3 is record
        a : integer;
        b : rrec2;
    end record;

    signal r3 : rec3 := (1, (2, 3));

    type rrec2_vec is array (natural range <>) of rrec2;

    signal r4 : rrec2_vec(1 to 2) := ((1, 2), (3, 4));

    -- Resolution of the elements of an array
    type rvec3_arr is array (natural range <>) of rvec3;

    signal a1 : rvec3_arr(0 to 3);
    signal a2 : (merge) lvl_vec3(0 to 3);
    signal a3 : (sum) rec2_vec(1 to 2) := ((1, 2), (3, 4));
begin
    s1 <= "0UU";
    s1 <= "U1U";
    s2 <= "0UU";
    s2 <= "U1U";
    s3 <= "0UU";
    s3 <= "U1U";

    drv1: process is
    begin
        -- Each driver has the elements in separate parts
        s4(0) <= '0';
        s4(1) <= 'U';
        s4(2) <= '1';
        wait;
    end process;

    drv2: process is
    begin
        s4(0 to 1) <= "U1";
        s4(2) <= 'U';
        wait;
    end process;

    drv3: process is
    begin
        p1 <= (7, 8);
        r1.a <= 10;
        r1.b <= (20, 30);
        r1.c <= 40;
        r3 <= (1, (2, 3));
        r4 <= ((1, 2), (3, 4));
        a1 <= ("U1U", "UUU", "UU1", "10U");
        a2 <= ("U1U", "UUU", "UU1", "UUU");
        a3 <= ((1, 2), (3, 4));
        wait;
    end process;

    drv4: process is
    begin
        p1(0) <= 1;
        p1(1) <= 2;
        r1.b(1) <= 5;
        r1.b(0) <= 6;
        r3.b <= (20, 30);
        r4(2) <= (50, 60);
        a1(0) <= "0UU";
        a1(2) <= "U1U";
        a1(3) <= "UU0";
        a2 <= ("0UU", "U1U", "UU0", "111");
        a3(1) <= (0, 0);
        wait;
    end process;

    check: process is
    begin
        wait for 1 ns;
        assert s1 = "01U" severity failure;
        assert s2 = "01U" severity failure;
        assert s3 = "01U" severity failure;
        assert s4 = "011" severity failure;
        assert p1 = (208, 210) severity failure;
        assert r1.a = 10 and r1.c = 40 severity failure;
        assert r1.b = (226, 235) severity failure;
        assert r3.a = 1 severity failure;
        assert r3.b = (2022, 4033)
            report integer'image(r3.b.x) & " " & integer'image(r3.b.y)
            severity failure;
        assert r4(1) = (1001, 2002)
            report integer'image(r4(1).x) & " " & integer'image(r4(1).y)
            severity failure;
        assert r4(2) = (2053, 4064)
            report integer'image(r4(2).x) & " " & integer'image(r4(2).y)
            severity failure;
        assert a1(0) = "01U" severity failure;
        assert a1(1) = "UUU" severity failure;
        assert a1(2) = "U11" severity failure;
        assert a1(3) = "100" severity failure;
        assert a2 = ("01U", "U1U", "UU0", "111") severity failure;
        assert a3 = ((2001, 4002), (1003, 2004)) severity failure;
        wait;
    end process;
end architecture;
