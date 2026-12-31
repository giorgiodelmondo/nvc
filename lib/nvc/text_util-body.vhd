-------------------------------------------------*- coding: iso-8859-1; -*-----
--  Copyright (C) 2023  Nick Gasson
--
--  Licensed under the Apache License, Version 2.0 (the "License");
--  you may not use this file except in compliance with the License.
--  You may obtain a copy of the License at
--
--     http://www.apache.org/licenses/LICENSE-2.0
--
--  Unless required by applicable law or agreed to in writing, software
--  distributed under the License is distributed on an "AS IS" BASIS,
--  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
--  See the License for the specific language governing permissions and
--  limitations under the License.
-------------------------------------------------------------------------------

use nvc.polyfill.all;

package body text_util is

    procedure tb_cat (tb : out text_buf_t; str : in string) is
        variable tmp    : str_ptr_t;
        constant nchars : natural := str'length;
    begin
        if tb.len + nchars + 1 >= tb.alloc then
            tmp := tb.buf;
            tb.alloc := maximum(64, maximum(tb.alloc + nchars, tb.alloc * 2));
            tb.buf := new string(1 to tb.alloc);
            if tmp /= null then
                tb.buf(1 to tb.len) := tmp(1 to tb.len);
                deallocate(tmp);
            end if;
        end if;

        tb.buf(tb.len + 1 to tb.len + nchars) := str;
        tb.len := tb.len + nchars;
    end procedure;

    function next_delimiter (s : string; pos : natural) return string is
        constant len  : integer := s'length;
        variable nest : natural := 0;
        variable skip : natural := 0;   -- Until end of character literal
        variable instr : boolean := false;
        alias ss      : string(1 to len) is s;
    begin
        for i in 1 + pos to len loop
            if skip > 0 then
                skip := skip - 1;
            elsif ss(i) = '"' then
                instr := not instr;
            elsif instr then
                next;
            elsif i + 2 <= len and ss(i) = ''' and ss(i + 2) = ''' then
                skip := 2;
            elsif nest = 0 and (ss(i) = ',' or ss(i) = ')') then
                return ss(1 + pos to i - 1);
            elsif ss(i) = ')' then
                nest := nest - 1;
            elsif ss(i) = '(' then
                nest := nest + 1;
            end if;
        end loop;
        return ss(1 + pos to len);
    end function;

    function count_delimiters (s : string) return natural is
        constant len    : integer := s'length;
        variable nest   : natural := 0;
        variable skip   : natural := 0;   -- Until end of character literal
        variable instr  : boolean := false;
        variable result : natural := 1;
        alias ss        : string(1 to len) is s;
    begin
        for i in 1 to len loop
            if skip > 0 then
                skip := skip - 1;
            elsif ss(i) = '"' then
                instr := not instr;
            elsif instr then
                next;
            elsif i + 2 <= len and ss(i) = ''' and ss(i + 2) = ''' then
                skip := 2;
            elsif nest = 1 and ss(i) = ',' then
                result := result + 1;
            elsif ss(i) = '(' then
                nest := nest + 1;
            elsif ss(i) = ')' and nest > 0 then
                nest := nest - 1;
            end if;
        end loop;
        return result;
    end function;

    function find_open (s : string) return natural is
        constant len : integer := s'length;
        alias ss     : string(1 to len) is s;
    begin
        for i in 1 to len loop
            if ss(i) = '(' then
                return i;
            elsif ss(i) /= ' ' then
                exit;
            end if;
        end loop;
        report "failed to parse '" & s & "' (missing opening '(')"
            severity failure;
    end function;

    procedure trim_ws (s : in string; first, last : out natural) is
        constant len : integer := s'length;
        alias ss     : string(1 to len) is s;
    begin
        for i in 1 to len loop
            first := i - 1;
            if ss(i) /= ' ' then
                exit;
            end if;
        end loop;
        for i in len downto 1 loop
            last := i - 1;
            if ss(i) /= ' ' then
                exit;
            end if;
        end loop;
    end procedure;

    procedure trim_string (s : in string; first, last : out natural) is
        constant len : integer := s'length;
        alias ss     : string(1 to len) is s;
        variable l, r : natural;
    begin
        -- Like trim_ws but also removes the quotes around the string
        trim_ws(s, l, r);
        if r > l and ss(l + 1) = '"' and ss(r + 1) = '"' then
            l := l + 1;
            if l = r then
                first := 1;             -- Empty string
                last := 0;
                return;
            end if;
            r := r - 1;
        end if;
        first := l;
        last := r;
    end procedure;

    function find_quote (s : string) return natural is
        constant len : integer := s'length;
        alias ss     : string(1 to len) is s;
    begin
        for i in 1 to len loop
            if ss(i) = '"' then
                return i;
            elsif ss(i) /= ' ' then
                return 0;
            end if;
        end loop;
    end function;

    function find_unquote (s : string; pos : natural) return natural is
        constant len : integer := s'length;
        alias ss     : string(1 to len) is s;
    begin
        for i in 1 + pos to len loop
            if ss(i) = '"' and (i = len or ss(i + 1) /= '"') then
                return i - 1;
            end if;
        end loop;
        report "failed to parse '" & s & "' (missing closing '""')"
            severity failure;
    end function;

    procedure find_close (s : string; pos : natural) is
        constant len : integer := s'length;
        alias ss     : string(1 to len) is s;
    begin
        for i in pos to len loop
            if ss(i) = ')' then
                return;
            elsif ss(i) /= ' ' then
                exit;
            end if;
        end loop;
        report "failed to parse '" & s & "' (missing closing ')')"
            severity failure;
    end procedure;

    procedure report_bad_char (s : string; c : character) is
    begin
        report "invalid character " & character'image(c)
            & " in string """ & s & """" severity failure;
    end procedure;

    function toupper (x : in character) return character is
        constant xp : natural := character'pos(x);
    begin
        if xp >= 97 and xp <= 122 then
            return character'val(xp - 32);
        else
            return x;
        end if;
    end function;

    function isspace (x : in character) return boolean is
    begin
        return x = ' ' or x = HT or x = LF or x = VT or x = FF
            or x = CR or x = ' ';
    end function;

    function isdigit (x : in character) return boolean is
        constant xp : natural := character'pos(x);
    begin
        return xp >= 48 and xp <= 57;
    end function;

    function canon_value (s : string) return string is
        constant length  : natural := s'length;
        alias ss         : string(1 to length) is s;
        variable result  : string(1 to length);
        variable trimmed : positive := 1;
        variable char    : character;
        variable quote   : character := NUL;
    begin
        for i in 1 to length loop
            char := ss(i);
            if quote = NUL then
                if isspace(char) then
                    next;
                elsif char = ''' or char = '\' then
                    quote := char;
                end if;
            elsif char = quote then
                quote := NUL;
            end if;
            if quote = NUL then
                result(trimmed) := toupper(char);
            else
                result(trimmed) := char;
            end if;
            trimmed := trimmed + 1;
        end loop;
        return result(1 to trimmed - 1);
    end function;

    -- Value of a digit or an extended digit or -1 for other characters
    function digit_value (c : character) return integer is
    begin
        case c is
            when '0' to '9' =>
                return character'pos(c) - character'pos('0');
            when 'a' to 'f' =>
                return character'pos(c) - character'pos('a') + 10;
            when 'A' to 'F' =>
                return character'pos(c) - character'pos('A') + 10;
            when others =>
                return -1;
        end case;
    end function;

    function strip_underscores (s : string) return string is
        variable result : string(1 to s'length);
        variable pos    : positive := 1;
    begin
        for i in s'range loop
            if s(i) /= '_' then
                result(pos) := s(i);
                pos := pos + 1;
            end if;
        end loop;
        return result(1 to pos - 1);
    end function;

    -- Read an exponent if there is one at this position
    procedure scan_exponent (s     : in string;
                             pos   : inout positive;
                             value : out integer)
    is
        variable next_pos    : positive := pos + 1;
        variable is_negative : boolean := false;
        variable result      : natural := 0;
        variable num_digits  : natural := 0;
    begin
        value := 0;
        if pos >= s'length or (s(pos) /= 'e' and s(pos) /= 'E') then
            return;
        end if;
        if s(next_pos) = '-' or s(next_pos) = '+' then
            is_negative := s(next_pos) = '-';
            next_pos := next_pos + 1;
        end if;
        while next_pos <= s'length
            and (isdigit(s(next_pos)) or s(next_pos) = '_') loop
            if s(next_pos) /= '_' and result < 100000 then
                result := result * 10 + digit_value(s(next_pos));
            end if;
            num_digits := num_digits + 1;
            next_pos := next_pos + 1;
        end loop;
        if num_digits = 0 then
            return;
        end if;
        pos := next_pos;
        if is_negative then
            value := -result;
        else
            value := result;
        end if;
    end procedure;

    procedure string_to_int (s     : in string;
                             value : out t_int64;
                             used  : out natural)
    is
        constant length      : natural := s'length;
        alias ss             : string(1 to length) is s;
        variable pos         : positive := 1;
        variable is_negative : boolean;
        variable result      : t_int64 := 0;
        variable num_digits  : natural;
        variable digit       : integer;
        variable base        : t_int64 := 10;
        variable exponent    : integer;
    begin
        while pos <= length and isspace(ss(pos)) loop
            pos := pos + 1;
        end loop;

        if pos <= length and (ss(pos) = '-' or ss(pos) = '+') then
            is_negative := ss(pos) = '-';
            pos := pos + 1;
        end if;

        while pos <= length and (isdigit(ss(pos)) or ss(pos) = '_') loop
            if ss(pos) /= '_' then
                digit := digit_value(ss(pos));
                -- Subtract to avoid problems around INTEGER'LOW
                if is_negative then
                    result := (result * 10) - t_int64(digit);
                else
                    result := (result * 10) + t_int64(digit);
                end if;
                num_digits := num_digits + 1;
            end if;
            pos := pos + 1;
        end loop;

        assert num_digits > 0
            report "invalid integer value """ & s & """" severity failure;

        if pos < length and ss(pos) = '#' then
            base := abs result;
            assert base >= 2 and base <= 16
                report "invalid base in """ & s & """" severity failure;
            result := 0;
            pos := pos + 1;
            while pos <= length and ss(pos) /= '#' loop
                if ss(pos) /= '_' then
                    digit := digit_value(ss(pos));
                    assert digit >= 0 and t_int64(digit) < base
                        report "invalid digit in """ & s & """"
                        severity failure;
                    if is_negative then
                        result := (result * base) - t_int64(digit);
                    else
                        result := (result * base) + t_int64(digit);
                    end if;
                end if;
                pos := pos + 1;
            end loop;
            assert pos <= length
                report "invalid integer value """ & s & """" severity failure;
            pos := pos + 1;
        end if;

        scan_exponent(ss, pos, exponent);
        assert exponent >= 0
            report "negative exponent in integer value """ & s & """"
            severity failure;
        while exponent > 0 and result /= 0 loop
            result := result * base;
            exponent := exponent - 1;
        end loop;

        used := pos - 1;
        value := result;
    end procedure;

    function string_to_int (s : string) return t_int64 is
        variable used   : natural;
        variable value  : t_int64;
        constant length : natural := s'length;
        alias ss        : string(1 to length) is s;
    begin
        string_to_int(s, value, used);

        for i in used + 1 to length loop
            assert isspace(ss(i))
                report ("found invalid characters """ & ss(i to length)
                        & """ after value """ & s & """") severity failure;
        end loop;

        return value;
    end function;

    function string_to_real (s : string) return real is
        constant length     : natural := s'length;
        alias ss            : string(1 to length) is s;
        variable pos        : positive := 1;
        variable buf        : string(1 to length);
        variable first      : natural;
        variable num_digits : natural := 0;
        variable have_point : boolean := false;
        variable sign       : real := 1.0;
        variable base       : real;
        variable scale      : real := 1.0;
        variable digit      : integer;
        variable exponent   : integer;
        variable result     : real;
    begin
        while pos <= length and isspace(ss(pos)) loop
            pos := pos + 1;
        end loop;

        if pos <= length and (ss(pos) = '-' or ss(pos) = '+') then
            if ss(pos) = '-' then
                sign := -1.0;
            end if;
            pos := pos + 1;
        end if;

        first := pos;
        while pos <= length loop
            if ss(pos) = '.' then
                exit when have_point;
                have_point := true;
            elsif isdigit(ss(pos)) then
                num_digits := num_digits + 1;
            else
                exit when ss(pos) /= '_' or num_digits = 0;
            end if;
            pos := pos + 1;
        end loop;

        assert num_digits > 0
            report "zero sized mantissa: " & s severity failure;

        if pos < length and ss(pos) = '#' and not have_point then
            base := decimal_to_real(strip_underscores(ss(first to pos - 1)));
            assert base >= 2.0 and base <= 16.0
                report "invalid base in """ & s & """" severity failure;
            result := 0.0;
            pos := pos + 1;
            while pos <= length and ss(pos) /= '#' loop
                if ss(pos) = '.' then
                    assert not have_point
                        report "invalid real value """ & s & """"
                        severity failure;
                    have_point := true;
                elsif ss(pos) /= '_' then
                    digit := digit_value(ss(pos));
                    assert digit >= 0 and real(digit) < base
                        report "invalid digit in """ & s & """"
                        severity failure;
                    result := result * base + real(digit);
                    if have_point then
                        scale := scale * base;
                    end if;
                end if;
                pos := pos + 1;
            end loop;
            assert pos <= length
                report "invalid real value """ & s & """" severity failure;
            pos := pos + 1;
            scan_exponent(ss, pos, exponent);
            result := (result / scale) * (base ** exponent);
        else
            scan_exponent(ss, pos, exponent);
            result := decimal_to_real(strip_underscores(ss(first to pos - 1)));
        end if;

        for i in pos to length loop
            assert isspace(ss(i))
                report ("found invalid characters """ & ss(i to length)
                        & """ after value """ & s & """") severity failure;
        end loop;

        return sign * result;
    end function;

    procedure scan_number (s : in string; used : out natural) is
        constant length      : natural := s'length;
        alias ss             : string(1 to length) is s;
        variable pos         : positive := 1;
        variable num_digits  : natural := 0;
        variable based       : boolean := false;
        variable exponent    : integer;
    begin
        while pos <= length and isspace(ss(pos)) loop
            pos := pos + 1;
        end loop;

        if pos <= length and (ss(pos) = '-' or ss(pos) = '+') then
            pos := pos + 1;
        end if;

        while pos <= length loop
            if ss(pos) = '#' then
                based := not based;
                if not based then
                    pos := pos + 1;
                    exit;
                end if;
            elsif based then
                null;
            elsif isdigit(ss(pos)) then
                num_digits := num_digits + 1;
            else
                exit when ss(pos) /= '_'
                    and (ss(pos) /= '.' or num_digits = 0);
            end if;
            pos := pos + 1;
        end loop;

        assert num_digits > 0 and not based
            report "invalid physical value """ & s & """" severity failure;

        scan_exponent(ss, pos, exponent);
        used := pos - 1;
    end procedure;

    function physical_value (s : string; unit : t_int64) return t_int64 is
        constant length      : natural := s'length;
        alias ss             : string(1 to length) is s;
        variable digits      : string(1 to length);
        variable pos         : positive := 1;
        variable count       : natural := 0;
        variable point       : integer := -1;
        variable is_negative : boolean := false;
        variable exponent    : integer;
        variable digit       : t_int64;
        variable result      : t_int64 := 0;
        variable fraction    : t_int64 := 0;
        variable first       : positive := 1;
    begin
        for i in 1 to length loop
            if ss(i) = '#' then
                return string_to_int(ss) * unit;
            end if;
        end loop;

        while isspace(ss(pos)) loop
            pos := pos + 1;
        end loop;

        if ss(pos) = '-' or ss(pos) = '+' then
            is_negative := ss(pos) = '-';
            pos := pos + 1;
        end if;

        while pos <= length and ss(pos) /= 'e' and ss(pos) /= 'E' loop
            if ss(pos) = '.' then
                assert point < 0
                    report "invalid physical value """ & s & """"
                    severity failure;
                point := count;
            elsif ss(pos) /= '_' then
                count := count + 1;
                digits(count) := ss(pos);
            end if;
            pos := pos + 1;
        end loop;

        if point < 0 then
            point := count;
        end if;

        scan_exponent(ss, pos, exponent);
        point := point + exponent;

        -- The digits before the point: subtract to avoid problems
        -- around TIME'LOW
        for i in 1 to point loop
            digit := 0;
            if i <= count then
                digit := t_int64(digit_value(digits(i)));
            end if;
            result := result * 10 - digit;
            exit when i > count and result = 0;
        end loop;
        result := result * unit;
        if point > 0 then
            first := point + 1;
        end if;

        -- The digits after the point are truncated to a multiple of the
        -- primary unit: divide in two parts as nine units may overflow
        for i in count downto first loop
            digit := t_int64(digit_value(digits(i)));
            fraction := digit * (unit / 10)
                        + (digit * (unit rem 10) + fraction) / 10;
        end loop;
        for i in point to -1 loop
            fraction := fraction / 10;
        end loop;

        if is_negative then
            return result - fraction;
        else
            return fraction - result;
        end if;
    end function;

    function decimal_to_real (s : string) return real is
    begin
        assert false severity failure;
    end function;

    function change_bounds (s : string; l, r : positive) return string is
        alias ss : string(l to r) is s;
    begin
        return ss;
    end function;

    function int_to_string (x : t_int64) return string is
        variable tmp  : t_int64 := x;
        variable buf  : string(1 to 32);
        variable pos  : positive := buf'right;
        constant zero : natural := character'pos('0');
    begin
        loop
            buf(pos) := character'val(zero + integer(abs(tmp rem 10)));
            pos := pos - 1;
            tmp := tmp / 10;
            exit when tmp = 0;
        end loop;
        if x < 0 then
            buf(pos) := '-';
            pos := pos - 1;
        end if;
        return change_bounds(buf(pos + 1 to buf'right), 1, buf'right - pos);
    end function;

    function real_to_string (x : real) return string is
    begin
        assert false severity failure;
    end function;
end package body;
