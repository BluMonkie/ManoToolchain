// Printing utilities
fun print_char(c: u16) {
    asm {
        %loop, SKO
        BUN %loop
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

// Interrupt based I/O
enum InterruptKind {
    IN,
    OUT,
    IN_OUT,
    DISABLED,
}

struct _InterruptStateType {
    input_en: bool,
    output_en: bool,
    input_handler: fun(u16),
    output_handler: fun() -> u16,
}

var _interrupt_state = @_InterruptStateType {
    input_en = false,
    output_en = false,
};

fun _interrupt_service_routine() {
    var AC: u16;
    var E: u16;
    asm {
        STA $AC
        CLA
        CIL
        STA $E
    }

    // Use it as a sentinel value, if unchanged its an output signal
    var is_not_in = true;
    var is_not_out = true;
    var ch: u16 = -1 as u16;
    asm {
        SKI / Is it an input signal?
        BUN %out
        CLA
        STA $is_not_in
        INP
        STA $ch
        %out, SKO
        BUN %end
        CLA
        STA $is_not_out
        %end, CLE
    }

    
    if (!is_not_in) {
        if (@_interrupt_state.input_en) {
            @_interrupt_state.input_handler(ch);
        }
    } 
    if (!is_not_out) {
        if (@_interrupt_state.output_en) {
            ch = @_interrupt_state.output_handler();

            asm {
                LDA $ch
                OUT
            }
        } else {
            asm {
                CLA
                OUT
            }
        }
    }

    var enabled = -(!@_interrupt_state.input_en && !@_interrupt_state.output_en);

    var PC: u16;

    asm {
        LDA %zero I
        STA $PC
        LDA $E
        CIR
        LDA $AC
        ISZ $enabled
        ION
        BUN $PC I
        %zero, DEC 0
    }
}

fun set_interrupt(int: @InterruptKind) {
    // if isr is not registered, register it
    static var registered = false;
    static var isr = @_interrupt_service_routine;
    static var one = 1u;
    static var bun_op = 16384u;
    if (!registered) {
        asm {
            LDA $isr
            INC
            ADD $bun_op
            STA $one I
        }
        registered = true;
    }

    if (@_interrupt_state.input_handler as u16 == 0u) {
        fun nop(ch: u16) {}
        @_interrupt_state.input_handler = nop;
    }
    if (@_interrupt_state.output_handler as u16 == 0u) {
        fun nop() -> ch: u16 { ch = '\0'; }
        @_interrupt_state.output_handler = nop;
    }
    
    if (int == @InterruptKind.IN) {
        @_interrupt_state.input_en = true;
        @_interrupt_state.output_en = false;
    } else if (int == @InterruptKind.OUT) {
        @_interrupt_state.input_en = false;
        @_interrupt_state.output_en = true;
    } else if (int == @InterruptKind.IN_OUT) {
        @_interrupt_state.output_en = true;
        @_interrupt_state.input_en = true;
    } else {
        @_interrupt_state.output_en = false;
        @_interrupt_state.input_en = false;

        asm {
            IOF
        }

        return;
    }

    asm {
        ION
    }
}

fun register_input_handler(handler: fun(u16)) {
    @_interrupt_state.input_handler = handler;
}

fun register_output_handler(handler: fun() -> u16) {
    @_interrupt_state.output_handler = handler;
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

// Terminal utilities
enum Color {
    // Standard 16 ANSI colors (0-15)
    BLACK = 0,
    RED,
    GREEN,
    YELLOW,
    BLUE,
    MAGENTA,
    CYAN,
    WHITE,
    BRIGHT_BLACK,
    BRIGHT_RED,
    BRIGHT_GREEN,
    BRIGHT_YELLOW,
    BRIGHT_BLUE,
    BRIGHT_MAGENTA,
    BRIGHT_CYAN,
    BRIGHT_WHITE,

    // CSS named colors mapped to Xterm 256-color IDs (16-255)
    ALICE_BLUE = 231,
    ANTIQUE_WHITE = 224,
    AQUA = 51,
    AQUAMARINE = 122,
    AZURE = 231,
    BEIGE = 230,
    BISQUE = 224,
    PURE_BLACK = 16,
    BLANCHED_ALMOND = 224,
    PURE_BLUE = 21,
    BLUE_VIOLET = 92,
    BROWN = 124,
    BURLY_WOOD = 180,
    CADET_BLUE = 73,
    CHARTREUSE = 118,
    CHOCOLATE = 166,
    CORAL = 209,
    CORNFLOWER_BLUE = 69,
    CORNSILK = 230,
    CRIMSON = 161,
    PURE_CYAN = 51,
    DARK_BLUE = 18,
    DARK_CYAN = 30,
    DARK_GOLDENROD = 136,
    DARK_GRAY = 248,
    DARK_GREEN = 22,
    DARK_KHAKI = 143,
    DARK_MAGENTA = 90,
    DARK_OLIVE_GREEN = 239,
    DARK_ORANGE = 208,
    DARK_ORCHID = 98,
    DARK_RED = 88,
    DARK_SALMON = 174,
    DARK_SEA_GREEN = 108,
    DARK_SLATE_BLUE = 60,
    DARK_SLATE_GRAY = 238,
    DARK_TURQUOISE = 44,
    DARK_VIOLET = 92,
    DEEP_PINK = 198,
    DEEP_SKY_BLUE = 39,
    DIM_GRAY = 242,
    DODGER_BLUE = 33,
    FIRE_BRICK = 124,
    FLORAL_WHITE = 231,
    FOREST_GREEN = 28,
    FUCHSIA = 201,
    GAINSBORO = 253,
    GHOST_WHITE = 231,
    GOLD = 220,
    GOLDENROD = 178,
    GRAY = 244,
    PURE_GREEN = 28,
    GREEN_YELLOW = 154,
    HONEY_DEW = 255,
    HOT_PINK = 205,
    INDIAN_RED = 167,
    INDIGO = 54,
    IVORY = 231,
    KHAKI = 222,
    LAVENDER = 255,
    LAVENDER_BLUSH = 231,
    LAWN_GREEN = 118,
    LEMON_CHIFFON = 230,
    LIGHT_BLUE = 152,
    LIGHT_CORAL = 210,
    LIGHT_CYAN = 195,
    LIGHT_GOLDENROD_YELLOW = 230,
    LIGHT_GRAY = 252,
    LIGHT_GREEN = 120,
    LIGHT_PINK = 217,
    LIGHT_SALMON = 216,
    LIGHT_SEA_GREEN = 37,
    LIGHT_SKY_BLUE = 117,
    LIGHT_SLATE_GRAY = 102,
    LIGHT_STEEL_BLUE = 152,
    LIGHT_YELLOW = 230,
    LIME = 46,
    LIME_GREEN = 77,
    LINEN = 255,
    PURE_MAGENTA = 201,
    MAROON = 88,
    MEDIUM_AQUAMARINE = 79,
    MEDIUM_BLUE = 20,
    MEDIUM_ORCHID = 134,
    MEDIUM_PURPLE = 98,
    MEDIUM_SEA_GREEN = 71,
    MEDIUM_SLATE_BLUE = 99,
    MEDIUM_SPRING_GREEN = 48,
    MEDIUM_TURQUOISE = 80,
    MEDIUM_VIOLET_RED = 162,
    MIDNIGHT_BLUE = 17,
    MINT_CREAM = 231,
    MISTY_ROSE = 224,
    MOCCASIN = 223,
    NAVAJO_WHITE = 223,
    NAVY = 18,
    OLD_LACE = 230,
    OLIVE = 100,
    OLIVE_DRAB = 64,
    ORANGE = 214,
    ORANGE_RED = 202,
    ORCHID = 170,
    PALE_GOLDENROD = 223,
    PALE_GREEN = 120,
    PALE_TURQUOISE = 159,
    PALE_VIOLET_RED = 168,
    PAPAYA_WHIP = 230,
    PEACH_PUFF = 223,
    PERU = 173,
    PINK = 218,
    PLUM = 182,
    POWDER_BLUE = 152,
    PURPLE = 90,
    REBECCA_PURPLE = 60,
    PURE_RED = 196,
    ROSY_BROWN = 138,
    ROYAL_BLUE = 62,
    SADDLE_BROWN = 94,
    SALMON = 209,
    SANDY_BROWN = 215,
    SEA_GREEN = 29,
    SEA_SHELL = 255,
    SIENNA = 130,
    SILVER = 250,
    SKY_BLUE = 116,
    SLATE_BLUE = 62,
    SLATE_GRAY = 66,
    SNOW = 231,
    SPRING_GREEN = 48,
    STEEL_BLUE = 67,
    TAN = 180,
    TEAL = 30,
    THISTLE = 182,
    TOMATO = 203,
    TURQUOISE = 80,
    VIOLET = 213,
    WHEAT = 223,
    PURE_WHITE = 231,
    WHITE_SMOKE = 255,
    PURE_YELLOW = 226,
    YELLOW_GREEN = 113,
}

enum Style {
    RESET = 0,
    BOLD = 1,
    DIM = 2,
    ITALIC = 3,
    UNDERLINE = 4,
    BLINK = 5,
    REVERSE = 7,
    HIDDEN = 8,
    STRIKETHROUGH = 9,
}

fun set_font_color(c: @Color) {
    @print_str("\e[38;5;");
    @print_i16(c as i16);
    @print_char('m');
}

fun set_bg_color(c: @Color) {
    @print_str("\e[48;5;");
    @print_i16(c as i16);
    @print_char('m');
}

fun set_style(s: @Style) {
    @print_str("\e[");
    @print_i16(s as i16);
    @print_char('m');
}

fun reset_style() {
    @print_str("\e[0m");
}

fun clear_screen() {
    @print_str("\e[2J\e[H");
}

fun clear_line() {
    @print_str("\e[2K\r");
}

fun hide_cursor() {
    @print_str("\e[?25l");
}

fun show_cursor() {
    @print_str("\e[?25h");
}

fun save_cursor() {
    @print_str("\e[s");
}

fun restore_cursor() {
    @print_str("\e[u");
}

fun enter_alt_screen() {
    @print_str("\e[?1049h");
}

fun exit_alt_screen() {
    @print_str("\e[?1049l");
}