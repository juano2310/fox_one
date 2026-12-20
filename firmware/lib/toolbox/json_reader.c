#include "json_reader.h"

#include <string.h>

typedef struct {
    char* p;
} Cursor;

static void skip_space(Cursor* c) {
    while(*c->p == ' ' || *c->p == '\t' || *c->p == '\n' || *c->p == '\r') {
        c->p++;
    }
}

static int hex_value(char ch) {
    if(ch >= '0' && ch <= '9') return ch - '0';
    if(ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if(ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static bool read_hex4(const char* p, uint32_t* out) {
    uint32_t value = 0;
    for(int i = 0; i < 4; i++) {
        const int digit = hex_value(p[i]);
        if(digit < 0) {
            return false;
        }
        value = (value << 4) | (uint32_t)digit;
    }
    *out = value;
    return true;
}

static char* write_utf8(char* out, uint32_t code) {
    if(code < 0x80) {
        *out++ = (char)code;
    } else if(code < 0x800) {
        *out++ = (char)(0xC0 | (code >> 6));
        *out++ = (char)(0x80 | (code & 0x3F));
    } else if(code < 0x10000) {
        *out++ = (char)(0xE0 | (code >> 12));
        *out++ = (char)(0x80 | ((code >> 6) & 0x3F));
        *out++ = (char)(0x80 | (code & 0x3F));
    } else {
        *out++ = (char)(0xF0 | (code >> 18));
        *out++ = (char)(0x80 | ((code >> 12) & 0x3F));
        *out++ = (char)(0x80 | ((code >> 6) & 0x3F));
        *out++ = (char)(0x80 | (code & 0x3F));
    }
    return out;
}

/* Parses a string starting at the opening quote, unescaping it in place.
 * The unescaped text is never longer than the escaped one. */
static bool parse_string(Cursor* c, const char** result) {
    if(*c->p != '"') {
        return false;
    }
    char* in = c->p + 1;
    char* out = in;
    *result = out;
    for(;;) {
        const char ch = *in;
        if(ch == '\0') {
            return false;
        }
        if(ch == '"') {
            in++;
            break;
        }
        if(ch != '\\') {
            *out++ = ch;
            in++;
            continue;
        }
        in++;
        switch(*in) {
        case '"':
            *out++ = '"';
            break;
        case '\\':
            *out++ = '\\';
            break;
        case '/':
            *out++ = '/';
            break;
        case 'b':
            *out++ = '\b';
            break;
        case 'f':
            *out++ = '\f';
            break;
        case 'n':
            *out++ = '\n';
            break;
        case 'r':
            *out++ = '\r';
            break;
        case 't':
            *out++ = '\t';
            break;
        case 'u': {
            uint32_t code;
            if(!read_hex4(in + 1, &code)) {
                return false;
            }
            in += 4;
            if(code >= 0xD800 && code <= 0xDBFF) {
                /* High surrogate: the low half must follow. */
                uint32_t low;
                if(in[1] != '\\' || in[2] != 'u' || !read_hex4(in + 3, &low) || low < 0xDC00 || low > 0xDFFF) {
                    return false;
                }
                in += 6;
                code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
            } else if(code >= 0xDC00 && code <= 0xDFFF) {
                return false;
            }
            if(code == 0) {
                return false; /* would cut the C string short */
            }
            out = write_utf8(out, code);
            break;
        }
        default:
            return false;
        }
        in++;
    }
    *out = '\0';
    c->p = in;
    return true;
}

static bool parse_int(Cursor* c, int32_t* result) {
    char* p = c->p;
    bool negative = false;
    if(*p == '-') {
        negative = true;
        p++;
    }
    if(*p < '0' || *p > '9') {
        return false;
    }
    int64_t value = 0;
    while(*p >= '0' && *p <= '9') {
        value = value * 10 + (*p - '0');
        if(value > 2147483648LL) {
            return false;
        }
        p++;
    }
    if(*p == '.' || *p == 'e' || *p == 'E') {
        return false; /* the protocol has no fractions */
    }
    if(negative) {
        value = -value;
    }
    if(value > 2147483647LL) {
        return false;
    }
    *result = (int32_t)value;
    c->p = p;
    return true;
}

static bool match_word(Cursor* c, const char* word) {
    const size_t length = strlen(word);
    if(strncmp(c->p, word, length) != 0) {
        return false;
    }
    c->p += length;
    return true;
}

/* Skips a nested array or object without interpreting it. */
static bool skip_nested(Cursor* c) {
    int depth = 0;
    do {
        const char ch = *c->p;
        if(ch == '\0') {
            return false;
        }
        if(ch == '"') {
            const char* ignored;
            if(!parse_string(c, &ignored)) {
                return false;
            }
            continue;
        }
        if(ch == '{' || ch == '[') {
            depth++;
        } else if(ch == '}' || ch == ']') {
            depth--;
        }
        c->p++;
    } while(depth > 0);
    return true;
}

bool json_parse_object(char* text, JsonObject* object) {
    Cursor c = {.p = text};
    object->count = 0;
    skip_space(&c);
    if(*c.p != '{') {
        return false;
    }
    c.p++;
    skip_space(&c);
    if(*c.p == '}') {
        c.p++;
        skip_space(&c);
        return *c.p == '\0';
    }
    for(;;) {
        JsonField field = {0};
        skip_space(&c);
        if(!parse_string(&c, &field.key)) {
            return false;
        }
        skip_space(&c);
        if(*c.p != ':') {
            return false;
        }
        c.p++;
        skip_space(&c);

        if(*c.p == '"') {
            field.type = JsonTypeString;
            if(!parse_string(&c, &field.string)) {
                return false;
            }
        } else if(*c.p == '{' || *c.p == '[') {
            field.type = JsonTypeOther;
            if(!skip_nested(&c)) {
                return false;
            }
        } else if(match_word(&c, "true")) {
            field.type = JsonTypeBool;
            field.integer = 1;
        } else if(match_word(&c, "false")) {
            field.type = JsonTypeBool;
            field.integer = 0;
        } else if(match_word(&c, "null")) {
            field.type = JsonTypeNull;
        } else {
            field.type = JsonTypeInt;
            if(!parse_int(&c, &field.integer)) {
                return false;
            }
        }

        if(object->count < JSON_READER_MAX_FIELDS) {
            object->fields[object->count++] = field;
        }

        skip_space(&c);
        if(*c.p == ',') {
            c.p++;
            continue;
        }
        if(*c.p == '}') {
            c.p++;
            break;
        }
        return false;
    }
    skip_space(&c);
    return *c.p == '\0';
}

const JsonField* json_get(const JsonObject* object, const char* key) {
    for(size_t i = 0; i < object->count; i++) {
        if(strcmp(object->fields[i].key, key) == 0) {
            return &object->fields[i];
        }
    }
    return NULL;
}

const char* json_get_string(const JsonObject* object, const char* key, const char* fallback) {
    const JsonField* field = json_get(object, key);
    return (field && field->type == JsonTypeString) ? field->string : fallback;
}

bool json_get_int(const JsonObject* object, const char* key, int32_t* value) {
    const JsonField* field = json_get(object, key);
    if(!field || field->type != JsonTypeInt) {
        return false;
    }
    *value = field->integer;
    return true;
}

bool json_get_bool(const JsonObject* object, const char* key, bool fallback) {
    const JsonField* field = json_get(object, key);
    return (field && field->type == JsonTypeBool) ? (field->integer != 0) : fallback;
}
