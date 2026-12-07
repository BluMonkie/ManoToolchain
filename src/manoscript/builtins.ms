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
fun read_char() -> c: u16 {
    asm {
        Z00, SKI
        BUN Z00
        CLA
        INP
        OUT
        STA $c
    }
}

fun read_char_silent() -> c: u16 {
    asm {
        Z01, SKI
        BUN Z01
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