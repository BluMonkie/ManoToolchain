// Printing utilities
fun print_char(c: u16) {
    asm {
        LDA $c
        OUT
    }
}

fun print_u16(n: u16) {
    if (n == 0u) {
        @print_char('0');
        return;
    }

    var powers: u16[5];
    powers[0] = 1u;
    powers[1] = 10u; 
    powers[2] = 100u; 
    powers[3] = 1000u; 
    powers[4] = 10000u; 

    var count = 0u;
    var place = 4;
    var started = false;
    while (place >= 0) {
        while (n >= powers[place]) {
            count = count + 1u;
            n = n - powers[place];
        }
        if (count == 0u) {
            if (started) {
                @print_char(count + '0');
            }
        } else {
            @print_char(count + '0');
            started = true;
        }
        count = 0u;
        place = place - 1;
    }
}

fun print_u16_hex(n: u16) {
    @print_char('0');
    @print_char('x');

    var hex: u16[] = "0123456789ABCDEF";
    var shift = 12;
    while (shift >= 0) {
        var nibble = (n >> (shift as u16)) & 15u;
        @print_char(hex[nibble]);
        shift = shift - 4;
    }
}

fun print_i16(n: i16) {
    if (n < 0) {
        @print_char('-');
        n = -n;
    }

    @print_u16(n as u16);
}


fun print_str(str: u16[]) {
    var i = 0u;
    var len = @len(str);

    while (i < len) {
        @print_char(str[i]);
        i = i + 1u;
    }
}

fun print_bool(b: bool) {
    if (b) {
        @print_str("true");
    } else {
        @print_str("false");
    }
}

fun println(str: u16[]) {
    @print_str(str);
    @print_char('\n');
}

// Input utilities
fun read_available() -> b: bool {
    asm {
        SKI
        BUN %no
        LDA %true
        BUN %end
        %no, CLA
        BUN %end
        %true, DEC 1
        %end, STA $b
    }
}

fun read_char() -> c: u16 {
    asm {
        %loop, SKI
        BUN %loop
        CLA
        INP
        OUT
        STA $c
    }
}

fun read_char_silent() -> c: u16 {
    asm {
        %loop, SKI
        BUN %loop
        CLA
        INP
        STA $c
    }
}

fun read_str(buf: u16[]) -> len: u16 {
    var max = @len(buf);
    len = 0u;

    while (len < max) {
        var c = @read_char();
        if (c == '\n') {
            return;
        }

        buf[len] = c;
        len = len + 1u;
    }
}

fun read_str_silent(buf: u16[]) -> len: u16 {
    var max = @len(buf);
    len = 0u;

    while (len < max) {
        var c = @read_char_silent();
        if (c == '\n') {
            return;
        }

        buf[len] = c;
        len = len + 1u;
    }
}

fun parse_u16(str: u16[]) -> num: u16 {
    var i = 0u;
    var len = @len(str);
    num = 0u;

    while (i < len) {
        num = ((num << 2u) + num) << 1u;
        num = num + (str[i] - '0');

        i = i + 1u;
    }
}

fun parse_i16(str: u16[]) -> num: i16 {
    var len = @len(str);
    if (len == 0u) {
        num = 0;
        return;
    }

    var c = str[0];

    if (c == '-') {
        num = -(@parse_u16(str[1..@len(str)]) as i16);
    } else {
        num = @parse_u16(str) as i16;
    }
}

// Slice/Memory utilities
fun str_eq(a: u16[], b: u16[]) -> res: bool {
    res = true;
    var a_len = @len(a);
    var b_len = @len(b);

    if (a_len != b_len) {
        res = false;
        return;
    }

    var i = 0u;
    while (i < a_len) {
        if (a[i] != b[i]) {
            res = false;
            return;
        }

        i = i + 1u;
    }
}

fun memset(dest: u16[], val: u16) {
    var dest_addr = &dest[0];
    var len = ~(@len(dest) as i16);
    asm {
        %start, ISZ $len
        BUN %loop
        BUN %end
        %loop, LDA $val
        STA $dest_addr I
        ISZ $dest_addr
        BUN %start
        %end, CLA
    }
}

fun memcpy(dest: u16[], src: u16[]) {
    var dest_addr = &dest[0];
    var src_addr = &src[0];
    var len = ~(@len(src) as i16);
    asm {
        %start, ISZ $len
        BUN %loop
        BUN %end
        %loop, LDA $src_addr I
        STA $dest_addr I
        ISZ $src_addr
        ISZ $dest_addr
        BUN %start
        %end, CLA
    }
}

fun reverse(arr: u16[]) {
    var len = @len(arr);
    var half = len >> 1u;
    var i = 0u;

    while (i < half) {
        var temp = arr[i];
        var idx = len - i - 1u;
        arr[i] = arr[idx];
        arr[idx] = temp;

        i = i + 1u;
    }
}

fun is_digit(c: u16) -> b: bool {
    b = (c - '0') <= 9u;
}

fun is_lower_alpha(c: u16) -> b: bool {
    b = (c - 'a') <= 25u;
}

fun is_upper_alpha(c: u16) -> b: bool {
    b = (c - 'A') <= 25u;
}

fun is_alpha(c: u16) -> b: bool {
    b = @is_lower_alpha(c) || @is_upper_alpha(c); 
}

fun to_lower(str: u16[]) {
    var len = @len(str);
    var i = 0u;

    while (i < len) {
        var c = str[i];
        var diff = c - 'A';
        if (diff <= 25u) {
            str[i] = diff + 'a';
        }

        i = i + 1u;
    }
}

fun to_upper(str: u16[]) {
    var len = @len(str);
    var i = 0u;

    while (i < len) {
        var c = str[i];
        var diff = c - 'a';
        if (diff <= 25u) {
            str[i] = diff + 'A';
        }

        i = i + 1u;
    }
}

// Math utilities
fun abs(n: i16) -> r: u16 {
    asm {
        LDA $n
        SNA
        BUN %end
        CMA
        INC
        %end, STA $r
    }
}

fun min_u16(a: u16, b: u16) -> r: u16 {
    if (a >= b) {
        r = b;
    } else {
        r = a;
    }
}

fun max_u16(a: u16, b: u16) -> r: u16 {
    if (b >= a) {
        r = b;
    } else {
        r = a;
    }
}

fun min_i16(a: i16, b: i16) -> r: i16 {
    if (a >= b) {
        r = b;
    } else {
        r = a;
    }
}

fun max_i16(a: i16, b: i16) -> r: i16 {
    if (b >= a) {
        r = b;
    } else {
        r = a;
    }
}

fun clamp_u16(x: u16, lo: u16, hi: u16) -> r: u16 {
    r = @min_u16(hi, @max_u16(x, lo));
}

fun clamp_i16(x: i16, lo: i16, hi: i16) -> r: i16 {
    r = @min_i16(hi, @max_i16(x, lo));
}

// System utilities
fun halt() {
    asm {
        HLT
    }
}

fun panic(msg: u16[]) {
    @println(msg);
    @halt();
}

fun assert(cond: bool, msg: u16[]) {
    if (!cond) {
        @panic(msg);
    }
}