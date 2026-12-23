/* Compile the existing vendored yyjson as private code inside the core archive.
 * Its public names must not collide with another copy linked by a consumer. */
#define yyjson_api static
#define YYJSON_READER_DEPTH_LIMIT 512
#define YYJSON_DISABLE_INCR_READER 1
#define YYJSON_DISABLE_UTILS 1
#include "yyjson.c"

/* The first nine tags are the EDK JsonKind ABI. */
enum node_kind { K_NULL, K_BOOL, K_INT, K_UINT, K_DOUBLE, K_TEXT, K_BYTES,
                 K_ARRAY, K_OBJECT, K_FORMATTED_NUMBER };

typedef struct node_value {
    int32_t kind;
    size_t length;
    union { int64_t integer; uint64_t uint; double real; const char *text; } data;
} node_value;

typedef void *(*import_node)(void *parent, const char *key, size_t key_len,
                             const node_value *value);

static void *import_value(yyjson_val *v, void *parent, yyjson_val *key, import_node add) {
    node_value value = {0};
    switch (yyjson_get_type(v)) {
    case YYJSON_TYPE_BOOL:
        value.kind = K_BOOL;
        value.data.uint = yyjson_get_bool(v);
        break;
    case YYJSON_TYPE_NUM:
        if (yyjson_is_real(v)) {
            value.kind = K_DOUBLE;
            value.data.real = yyjson_get_real(v);
        } else if (yyjson_is_uint(v) && yyjson_get_uint(v) > INT64_MAX) {
            value.kind = K_UINT;
            value.data.uint = yyjson_get_uint(v);
        } else {
            value.kind = K_INT;
            value.data.integer = yyjson_get_sint(v);
        }
        break;
    case YYJSON_TYPE_STR:
        value.kind = K_TEXT;
        value.length = yyjson_get_len(v);
        value.data.text = yyjson_get_str(v);
        break;
    case YYJSON_TYPE_ARR:
        value.kind = K_ARRAY;
        value.length = yyjson_arr_size(v);
        break;
    case YYJSON_TYPE_OBJ:
        value.kind = K_OBJECT;
        value.length = yyjson_obj_size(v);
        break;
    default: break;
    }

    void *node = add(parent, yyjson_get_str(key), yyjson_get_len(key), &value);
    size_t i, count;
    yyjson_val *child, *name;
    if (value.kind == K_ARRAY) {
        yyjson_arr_foreach(v, i, count, child) import_value(child, node, NULL, add);
    } else if (value.kind == K_OBJECT) {
        yyjson_obj_foreach(v, i, count, name, child) import_value(child, node, name, add);
    }
    return node;
}

void *oe_runtime_json_read(const char *input, size_t len, import_node add, yyjson_read_err *err) {
    /* No INSITU flag: yyjson copies the input and never writes into Rust's slice. */
    yyjson_doc *doc = yyjson_read_opts((char *)input, len, YYJSON_READ_ALLOW_BOM, NULL, err);
    if (!doc) return NULL;
    void *root = import_value(yyjson_doc_get_root(doc), NULL, NULL, add);
    yyjson_doc_free(doc);
    return root;
}

yyjson_mut_doc *oe_runtime_json_writer_new(void) { return yyjson_mut_doc_new(NULL); }
void oe_runtime_json_writer_free(yyjson_mut_doc *doc) { yyjson_mut_doc_free(doc); }

yyjson_mut_val *oe_runtime_json_add(yyjson_mut_doc *doc, yyjson_mut_val *parent,
                              const char *key, size_t key_len, const node_value *v) {
    yyjson_mut_val *val;
    switch (v->kind) {
    case K_BOOL: val = yyjson_mut_bool(doc, v->data.uint != 0); break;
    case K_INT: val = yyjson_mut_sint(doc, v->data.integer); break;
    case K_UINT: val = yyjson_mut_uint(doc, v->data.uint); break;
    case K_TEXT: val = yyjson_mut_strn(doc, v->data.text, v->length); break;
    /* Base64 and formatted numbers live in short-lived Rust buffers. */
    case K_BYTES: val = yyjson_mut_strncpy(doc, v->data.text, v->length); break;
    case K_FORMATTED_NUMBER: val = yyjson_mut_rawncpy(doc, v->data.text, v->length); break;
    case K_ARRAY: val = yyjson_mut_arr(doc); break;
    case K_OBJECT: val = yyjson_mut_obj(doc); break;
    default: val = yyjson_mut_null(doc); break;
    }
    if (!val) return NULL;
    if (!parent) yyjson_mut_doc_set_root(doc, val);
    else if (key) {
        if (!yyjson_mut_obj_add(parent, yyjson_mut_strn(doc, key, key_len), val)) return NULL;
    } else if (!yyjson_mut_arr_append(parent, val)) return NULL;
    return val;
}

char *oe_runtime_json_finish(const yyjson_mut_doc *doc, int indent, size_t *size) {
    yyjson_write_flag flags = YYJSON_WRITE_LOWERCASE_HEX;
    if (indent == 4) flags |= YYJSON_WRITE_PRETTY;
    else if (indent > 0) flags |= YYJSON_WRITE_PRETTY_TWO_SPACES;
    return yyjson_mut_write_opts(doc, flags, NULL, size, NULL);
}
void oe_runtime_json_buffer_free(char *buffer) { free(buffer); }
