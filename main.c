/*
 * ============================================================================
 *  MediMem - AI-Based Smart Healthcare Data and Memory Management System
 *  Operating Systems Mini Project: PAGING (Memory Management)
 * ============================================================================
 *  Multi-Page Web Routes (served purely by C):
 *      / or /dashboard  -> System Dashboard
 *      /patients        -> Patient Management (Add / View / Delete)
 *      /paging          -> Paging Manager (Allocate / Deallocate / Translate)
 *      /memory          -> Physical RAM Frame Visualization
 *      /pagetable       -> Live Page Table
 *      /code            -> Live C Execution Log & main.c Source Viewer
 *      /download        -> Download actual main.c file
 *
 *  Compile (Windows with GCC):
 *      gcc main.c -o medimem.exe -lws2_32
 *
 *  Run:
 *      .\medimem.exe
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  typedef int socklen_t_compat;
  #define CLOSE_SOCKET(s) closesocket(s)
#else
  #include <unistd.h>
  #include <signal.h>
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <sys/time.h>
  #include <netinet/in.h>
  typedef int SOCKET;
  typedef socklen_t socklen_t_compat;
  #define INVALID_SOCKET (-1)
  #define SOCKET_ERROR   (-1)
  #define CLOSE_SOCKET(s) close(s)
#endif

/* ===================== PAGING & SYSTEM CONSTANTS ===================== */

#define SERVER_PORT           8080
#define TOTAL_FRAMES          16      /* Physical RAM divided into 16 frames */
#define PAGE_SIZE_KB          4       /* Fixed page/frame size = 4 KB */
#define PAGE_SIZE_BYTES       4096    /* 4 KB = 4096 bytes */
#define MAX_PATIENTS          16      /* Maximum registered patients */
#define MAX_PAGES_PER_PATIENT 8       /* Maximum pages per patient (32 KB) */
#define MAX_EXEC_LOGS         15      /* Recent C execution log entries */

#define REQ_BUF_SIZE          16384   /* HTTP request buffer (16 KB) */
#define RESP_BUF_SIZE         262144  /* HTTP HTML response buffer (256 KB) */

/* ===================== DATA STRUCTURES (PAGING) ===================== */

/* Represents one fixed-size physical memory frame in RAM */
typedef struct {
    int frame_number;   /* Physical frame index: 0 to TOTAL_FRAMES - 1 */
    int is_occupied;    /* 0 = Free, 1 = Occupied */
    int patient_id;     /* ID of patient using this frame (-1 if free) */
    int page_number;    /* Logical page stored in this frame (-1 if free) */
} Frame;

/* Represents one entry in a patient's Page Table */
typedef struct {
    int page_number;    /* Logical page number: 0, 1, 2, ... */
    int frame_number;   /* Mapped physical frame number (-1 if deallocated) */
    int is_allocated;   /* 1 = Allocated in RAM, 0 = Deallocated */
} PageTableEntry;

/* Represents a healthcare patient record and its logical pages */
typedef struct {
    int active;                                      /* 1 = Registered, 0 = Empty */
    int id;                                          /* Unique Patient ID */
    char name[64];                                   /* Patient Name */
    int heart_rate;                                  /* Heart Rate (bpm) */
    char blood_pressure[20];                         /* Blood Pressure (mmHg) */
    int spo2;                                        /* Oxygen Saturation (%) */
    float temperature;                               /* Body Temperature (C) */
    int data_size_kb;                                /* Medical record size (KB) */
    int num_pages;                                   /* Pages = ceil(size / 4 KB) */
    int memory_allocated;                            /* 1 = In RAM, 0 = Freed */
    PageTableEntry page_table[MAX_PAGES_PER_PATIENT];
} Patient;

/* Stores the latest logical-to-physical address translation result */
typedef struct {
    int has_result;
    int success;
    int patient_id;
    int page_number;
    int offset;
    int frame_number;
    int logical_address;
    int physical_address;
    char message[256];
} TranslationResult;

/* Stores one live C backend operation for terminal & web log display */
typedef struct {
    int step_no;
    char func_name[40];
    char details[220];
} ExecLogEntry;

/* Safe string buffer for building HTML pages */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
} HtmlBuf;

/* ===================== GLOBAL SYSTEM STATE ===================== */

static Frame ram[TOTAL_FRAMES];
static Patient patients[MAX_PATIENTS];
static TranslationResult last_translation;

static ExecLogEntry exec_logs[MAX_EXEC_LOGS];
static int exec_log_count = 0;
static int exec_step_counter = 0;

static char status_msg[512] = "";
static int status_type = 0; /* 0 = none, 1 = success, 2 = error */

/* ===================== LOGGING & STATUS HELPERS ===================== */

static void set_status(int type, const char *fmt, ...) {
    va_list args;
    status_type = type;
    va_start(args, fmt);
    vsnprintf(status_msg, sizeof(status_msg), fmt, args);
    va_end(args);
}

/* Record a C paging operation in memory AND print live to VS Code terminal */
static void log_c_event(const char *func_name, const char *fmt, ...) {
    char msg[220];
    va_list args;
    int i;

    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    exec_step_counter++;

    /* Shift older entries down so newest entry is at index 0 */
    if (exec_log_count < MAX_EXEC_LOGS) {
        exec_log_count++;
    }
    for (i = exec_log_count - 1; i > 0; i--) {
        exec_logs[i] = exec_logs[i - 1];
    }

    exec_logs[0].step_no = exec_step_counter;
    snprintf(exec_logs[0].func_name, sizeof(exec_logs[0].func_name), "%s", func_name);
    snprintf(exec_logs[0].details, sizeof(exec_logs[0].details), "%s", msg);

    printf("[C-PAGING #%02d] %s() -> %s\n", exec_step_counter, func_name, msg);
    fflush(stdout);
}

/* ===================== CORE OS PAGING IMPLEMENTATION ===================== */

/* Initialize physical RAM frames and patient table */
static void init_memory(void) {
    int i, j;

    for (i = 0; i < TOTAL_FRAMES; i++) {
        ram[i].frame_number = i;
        ram[i].is_occupied = 0;
        ram[i].patient_id = -1;
        ram[i].page_number = -1;
    }

    for (i = 0; i < MAX_PATIENTS; i++) {
        patients[i].active = 0;
        patients[i].id = 0;
        patients[i].name[0] = '\0';
        patients[i].num_pages = 0;
        patients[i].memory_allocated = 0;
        for (j = 0; j < MAX_PAGES_PER_PATIENT; j++) {
            patients[i].page_table[j].page_number = j;
            patients[i].page_table[j].frame_number = -1;
            patients[i].page_table[j].is_allocated = 0;
        }
    }

    memset(&last_translation, 0, sizeof(last_translation));
    exec_log_count = 0;
    exec_step_counter = 0;
    log_c_event("init_memory", "Initialized %d physical RAM frames (%d KB each = %d KB total)",
                TOTAL_FRAMES, PAGE_SIZE_KB, TOTAL_FRAMES * PAGE_SIZE_KB);
}

static int count_free_frames(void) {
    int i, count = 0;
    for (i = 0; i < TOTAL_FRAMES; i++) {
        if (ram[i].is_occupied == 0) count++;
    }
    return count;
}

static int count_used_frames(void) {
    return TOTAL_FRAMES - count_free_frames();
}

static int count_patients(void) {
    int i, count = 0;
    for (i = 0; i < MAX_PATIENTS; i++) {
        if (patients[i].active) count++;
    }
    return count;
}

static int find_patient_index(int patient_id) {
    int i;
    for (i = 0; i < MAX_PATIENTS; i++) {
        if (patients[i].active && patients[i].id == patient_id) return i;
    }
    return -1;
}

/* Divide patient medical data into fixed-size 4 KB pages (ceiling division) */
static int calculate_pages_needed(int data_size_kb) {
    int pages;
    if (data_size_kb < 1) data_size_kb = PAGE_SIZE_KB;
    pages = (data_size_kb + PAGE_SIZE_KB - 1) / PAGE_SIZE_KB;
    if (pages < 1) pages = 1;
    if (pages > MAX_PAGES_PER_PATIENT) pages = MAX_PAGES_PER_PATIENT;
    return pages;
}

/*
 * Allocate physical RAM frames for all logical pages of a patient.
 * Uses non-contiguous allocation: pages are placed into any available frames.
 */
static int allocate_pages(int p_idx, char *frame_list, size_t list_cap) {
    Patient *p = &patients[p_idx];
    int free_frames = count_free_frames();
    int page, f;
    size_t pos = 0;

    if (frame_list && list_cap > 0) frame_list[0] = '\0';

    if (p->memory_allocated) {
        set_status(2, "Patient %d (%s) already has pages allocated in RAM.", p->id, p->name);
        return 0;
    }

    if (free_frames < p->num_pages) {
        set_status(2,
                   "RAM Full! Patient %d (%s) requires %d frame(s) (%d KB), "
                   "but only %d free frame(s) are available. Delete or "
                   "deallocate an existing patient to free memory.",
                   p->id, p->name, p->num_pages, p->data_size_kb, free_frames);
        log_c_event("allocate_pages", "FAILED (RAM Full): Patient %d needs %d frames, only %d free",
                    p->id, p->num_pages, free_frames);
        return 0;
    }

    for (page = 0; page < p->num_pages; page++) {
        for (f = 0; f < TOTAL_FRAMES; f++) {
            if (ram[f].is_occupied == 0) {
                ram[f].is_occupied = 1;
                ram[f].patient_id = p->id;
                ram[f].page_number = page;

                p->page_table[page].page_number = page;
                p->page_table[page].frame_number = f;
                p->page_table[page].is_allocated = 1;

                if (frame_list && pos < list_cap) {
                    int n = snprintf(frame_list + pos, list_cap - pos,
                                     "%sFrame %d", (page > 0 ? ", " : ""), f);
                    if (n > 0) pos += (size_t)n;
                }
                break;
            }
        }
    }

    p->memory_allocated = 1;
    log_c_event("allocate_pages", "Patient %d (%s): %d KB -> %d page(s) mapped to [%s] | RAM: %d/%d",
                p->id, p->name, p->data_size_kb, p->num_pages,
                (frame_list ? frame_list : ""), count_used_frames(), TOTAL_FRAMES);
    return 1;
}

/* Deallocate all physical RAM frames currently held by a patient */
static int deallocate_pages(int p_idx, char *frame_list, size_t list_cap) {
    Patient *p = &patients[p_idx];
    int f, page;
    int released = 0;
    size_t pos = 0;

    if (frame_list && list_cap > 0) frame_list[0] = '\0';

    for (f = 0; f < TOTAL_FRAMES; f++) {
        if (ram[f].is_occupied && ram[f].patient_id == p->id) {
            ram[f].is_occupied = 0;
            ram[f].patient_id = -1;
            ram[f].page_number = -1;

            if (frame_list && pos < list_cap) {
                int n = snprintf(frame_list + pos, list_cap - pos,
                                 "%sFrame %d", (released > 0 ? ", " : ""), f);
                if (n > 0) pos += (size_t)n;
            }
            released++;
        }
    }

    for (page = 0; page < p->num_pages; page++) {
        p->page_table[page].frame_number = -1;
        p->page_table[page].is_allocated = 0;
    }

    p->memory_allocated = 0;
    if (released > 0) {
        log_c_event("deallocate_pages", "Patient %d (%s): Released %d frame(s) [%s] | RAM: %d/%d",
                    p->id, p->name, released, (frame_list ? frame_list : ""),
                    count_used_frames(), TOTAL_FRAMES);
    }
    return released;
}

/* Add a new patient record and allocate its fixed-size pages in RAM */
static int add_patient_record(int id, const char *name, int hr, const char *bp,
                              int spo2, float temp, int data_size_kb,
                              int silent) {
    int i, slot = -1;
    int num_pages;
    char frames_used[128];

    if (id <= 0) {
        if (!silent) set_status(2, "Invalid Patient ID. Please enter a positive number.");
        return 0;
    }
    if (!name || name[0] == '\0') {
        if (!silent) set_status(2, "Patient name cannot be empty.");
        return 0;
    }
    if (find_patient_index(id) != -1) {
        if (!silent) set_status(2, "Patient ID %d already exists. Use a unique ID.", id);
        return 0;
    }
    if (hr < 20 || hr > 240) {
        if (!silent) set_status(2, "Heart rate must be between 20 and 240 bpm.");
        return 0;
    }
    if (spo2 < 50 || spo2 > 100) {
        if (!silent) set_status(2, "Oxygen saturation (SpO2) must be between 50%% and 100%%.");
        return 0;
    }
    if (temp < 30.0f || temp > 45.0f) {
        if (!silent) set_status(2, "Body temperature must be between 30.0 C and 45.0 C.");
        return 0;
    }

    for (i = 0; i < MAX_PATIENTS; i++) {
        if (!patients[i].active) {
            slot = i;
            break;
        }
    }
    if (slot == -1) {
        if (!silent) set_status(2, "Patient registry is full (maximum %d patients).", MAX_PATIENTS);
        return 0;
    }

    if (data_size_kb < 1) data_size_kb = 4;
    if (data_size_kb > MAX_PAGES_PER_PATIENT * PAGE_SIZE_KB) {
        data_size_kb = MAX_PAGES_PER_PATIENT * PAGE_SIZE_KB;
    }
    num_pages = calculate_pages_needed(data_size_kb);

    if (count_free_frames() < num_pages) {
        if (!silent) {
            set_status(2,
                       "RAM Full! Cannot add Patient %d (%s). Needs %d frame(s) "
                       "for %d KB data, but only %d free frame(s) remain. "
                       "Delete or deallocate a patient first.",
                       id, name, num_pages, data_size_kb, count_free_frames());
        }
        log_c_event("add_patient_record", "REJECTED (RAM Full): Patient %d needs %d frames, %d free",
                    id, num_pages, count_free_frames());
        return 0;
    }

    patients[slot].active = 1;
    patients[slot].id = id;
    snprintf(patients[slot].name, sizeof(patients[slot].name), "%s", name);
    patients[slot].heart_rate = hr;
    snprintf(patients[slot].blood_pressure, sizeof(patients[slot].blood_pressure),
             "%s", (bp && bp[0] != '\0') ? bp : "120/80");
    patients[slot].spo2 = spo2;
    patients[slot].temperature = temp;
    patients[slot].data_size_kb = data_size_kb;
    patients[slot].num_pages = num_pages;
    patients[slot].memory_allocated = 0;

    for (i = 0; i < MAX_PAGES_PER_PATIENT; i++) {
        patients[slot].page_table[i].page_number = i;
        patients[slot].page_table[i].frame_number = -1;
        patients[slot].page_table[i].is_allocated = 0;
    }

    if (!allocate_pages(slot, frames_used, sizeof(frames_used))) {
        patients[slot].active = 0;
        return 0;
    }

    if (!silent) {
        set_status(1,
                   "Patient %d (%s) added! Divided %d KB into %d page(s) and allocated to %s.",
                   id, patients[slot].name, data_size_kb, num_pages, frames_used);
    }
    return 1;
}

/* Delete a patient record and release all its allocated RAM frames */
static void delete_patient_record(int id) {
    int idx = find_patient_index(id);
    char released_frames[128];
    char saved_name[64];
    int released;

    if (idx == -1) {
        set_status(2, "Patient ID %d was not found.", id);
        return;
    }

    snprintf(saved_name, sizeof(saved_name), "%s", patients[idx].name);
    released = deallocate_pages(idx, released_frames, sizeof(released_frames));
    patients[idx].active = 0;

    log_c_event("delete_patient_record", "Removed Patient %d (%s); freed %d frame(s)",
                id, saved_name, released);

    if (released > 0) {
        set_status(1,
                   "Deleted Patient %d (%s). Released %d frame(s): %s. RAM and Page Table updated.",
                   id, saved_name, released, released_frames);
    } else {
        set_status(1, "Deleted Patient %d (%s). No RAM frames were occupied.", id, saved_name);
    }
}

/* Translate Logical Address (Page Number, Offset) to Physical Address */
static void translate_address(int patient_id, int page_number, int offset) {
    int idx = find_patient_index(patient_id);

    memset(&last_translation, 0, sizeof(last_translation));
    last_translation.has_result = 1;
    last_translation.patient_id = patient_id;
    last_translation.page_number = page_number;
    last_translation.offset = offset;

    if (idx == -1) {
        last_translation.success = 0;
        snprintf(last_translation.message, sizeof(last_translation.message),
                 "Patient ID %d does not exist.", patient_id);
        set_status(2, "Address translation failed: Patient ID %d not found.", patient_id);
        return;
    }

    if (!patients[idx].memory_allocated) {
        last_translation.success = 0;
        snprintf(last_translation.message, sizeof(last_translation.message),
                 "Patient %d (%s) is currently deallocated (not in RAM).",
                 patient_id, patients[idx].name);
        set_status(2, "Address translation failed: Patient %d pages are deallocated.", patient_id);
        return;
    }

    if (page_number < 0 || page_number >= patients[idx].num_pages) {
        last_translation.success = 0;
        snprintf(last_translation.message, sizeof(last_translation.message),
                 "Invalid Page Number %d. Patient %d has pages 0 to %d.",
                 page_number, patient_id, patients[idx].num_pages - 1);
        set_status(2, "Address translation failed: Page %d out of range.", page_number);
        return;
    }

    if (offset < 0 || offset >= PAGE_SIZE_BYTES) {
        last_translation.success = 0;
        snprintf(last_translation.message, sizeof(last_translation.message),
                 "Invalid Offset %d. Offset must be between 0 and %d bytes.",
                 offset, PAGE_SIZE_BYTES - 1);
        set_status(2, "Address translation failed: Offset must be 0 to 4095 bytes.");
        return;
    }

    {
        int frame = patients[idx].page_table[page_number].frame_number;
        last_translation.success = 1;
        last_translation.frame_number = frame;
        last_translation.logical_address = (page_number * PAGE_SIZE_BYTES) + offset;
        last_translation.physical_address = (frame * PAGE_SIZE_BYTES) + offset;
        snprintf(last_translation.message, sizeof(last_translation.message),
                 "Page %d of Patient %d (%s) maps to Physical Frame %d.",
                 page_number, patient_id, patients[idx].name, frame);
        log_c_event("translate_address", "Patient %d: (Page %d, Offset %d) -> Frame %d -> Physical %d",
                    patient_id, page_number, offset, frame, last_translation.physical_address);
        set_status(1, "Translated Logical (Page %d, Offset %d) -> Physical Frame %d (Addr %d).",
                   page_number, offset, frame, last_translation.physical_address);
    }
}

/* Load 4 realistic healthcare sample patients */
static void load_sample_data(void) {
    init_memory();
    add_patient_record(101, "Aarav Sharma", 76, "120/80", 98, 36.7f, 8,  1);
    add_patient_record(102, "Priya Patel",  84, "118/76", 97, 37.1f, 12, 1);
    add_patient_record(103, "Rohan Verma",  96, "138/88", 94, 37.9f, 8,  1);
    add_patient_record(104, "Ananya Nair",  70, "114/74", 99, 36.5f, 4,  1);
    set_status(1, "Loaded 4 sample patients (8 of 16 RAM frames occupied).");
}

static const char *get_health_status(const Patient *p) {
    if (p->spo2 < 94 || p->heart_rate > 105 || p->heart_rate < 55 || p->temperature >= 38.2f) {
        return "Alert";
    }
    if (p->spo2 < 96 || p->heart_rate > 92 || p->temperature >= 37.5f) {
        return "Monitor";
    }
    return "Normal";
}

/* ===================== STRING & FORM HELPERS ===================== */

static void buf_init(HtmlBuf *hb, char *storage, size_t capacity) {
    hb->data = storage;
    hb->len = 0;
    hb->cap = capacity;
    if (capacity > 0) hb->data[0] = '\0';
}

static void buf_append_str(HtmlBuf *hb, const char *s) {
    size_t slen = strlen(s);
    if (hb->len + 1 >= hb->cap) return;
    if (slen > hb->cap - hb->len - 1) slen = hb->cap - hb->len - 1;
    memcpy(hb->data + hb->len, s, slen);
    hb->len += slen;
    hb->data[hb->len] = '\0';
}

static void buf_appendf(HtmlBuf *hb, const char *fmt, ...) {
    va_list args;
    int written;
    size_t remaining;

    if (hb->len + 1 >= hb->cap) return;
    remaining = hb->cap - hb->len;

    va_start(args, fmt);
    written = vsnprintf(hb->data + hb->len, remaining, fmt, args);
    va_end(args);

    if (written > 0) {
        if ((size_t)written >= remaining) hb->len = hb->cap - 1;
        else hb->len += (size_t)written;
    }
}

static void buf_append_escaped(HtmlBuf *hb, const char *s) {
    while (*s) {
        switch (*s) {
            case '&':  buf_append_str(hb, "&amp;");  break;
            case '<':  buf_append_str(hb, "&lt;");   break;
            case '>':  buf_append_str(hb, "&gt;");   break;
            case '"':  buf_append_str(hb, "&quot;"); break;
            case '\'': buf_append_str(hb, "&#39;");  break;
            default: {
                char c[2] = { *s, '\0' };
                buf_append_str(hb, c);
                break;
            }
        }
        s++;
    }
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode(const char *src, char *dest, size_t dest_cap) {
    size_t i = 0;
    while (*src && i + 1 < dest_cap) {
        if (*src == '+') {
            dest[i++] = ' ';
            src++;
        } else if (*src == '%' && src[1] && src[2]) {
            int hi = hex_value(src[1]);
            int lo = hex_value(src[2]);
            if (hi >= 0 && lo >= 0) {
                dest[i++] = (char)((hi << 4) | lo);
                src += 3;
            } else {
                dest[i++] = *src++;
            }
        } else {
            dest[i++] = *src++;
        }
    }
    dest[i] = '\0';
}

static void trim_spaces(char *s) {
    char *start = s;
    char *end;
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)*(end - 1))) *(--end) = '\0';
}

static int get_form_field(const char *body, const char *key, char *out, size_t out_cap) {
    size_t key_len = strlen(key);
    const char *p = body;

    out[0] = '\0';
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t pair_len = amp ? (size_t)(amp - p) : strlen(p);
        if (pair_len > key_len && strncmp(p, key, key_len) == 0 && p[key_len] == '=') {
            char raw[256];
            size_t val_len = pair_len - key_len - 1;
            if (val_len >= sizeof(raw)) val_len = sizeof(raw) - 1;
            memcpy(raw, p + key_len + 1, val_len);
            raw[val_len] = '\0';
            url_decode(raw, out, out_cap);
            trim_spaces(out);
            return 1;
        }
        if (!amp) break;
        p = amp + 1;
    }
    return 0;
}

/* ===================== EMBEDDED SIDEBAR OS DASHBOARD CSS ===================== */

static const char *CSS_STYLES =
    "* { box-sizing: border-box; margin: 0; padding: 0; }\n"
    "html { color-scheme: light; }\n"
    "body {\n"
    "  font-family: 'Segoe UI', -apple-system, BlinkMacSystemFont, Roboto, sans-serif;\n"
    "  background: #ffffff;\n"
    "  color: #111111;\n"
    "  line-height: 1.55;\n"
    "  min-height: 100vh;\n"
    "}\n"
    "a { color: #111111; }\n"
    ".app-shell {\n"
    "  display: flex;\n"
    "  min-height: 100vh;\n"
    "}\n"
    ".sidebar {\n"
    "  width: 264px;\n"
    "  flex-shrink: 0;\n"
    "  background: #f0f2f6;\n"
    "  border-right: 1px solid #dfe3ea;\n"
    "  padding: 20px 16px;\n"
    "  display: flex;\n"
    "  flex-direction: column;\n"
    "  gap: 18px;\n"
    "  position: sticky;\n"
    "  top: 0;\n"
    "  height: 100vh;\n"
    "  overflow-y: auto;\n"
    "}\n"
    ".brand {\n"
    "  display: flex; align-items: center; gap: 10px;\n"
    "  text-decoration: none; padding-bottom: 14px;\n"
    "  border-bottom: 1px solid #d9dee6;\n"
    "}\n"
    ".brand-icon {\n"
    "  width: 36px; height: 36px; border-radius: 8px;\n"
    "  background: #ffffff;\n"
    "  display: flex; align-items: center; justify-content: center;\n"
    "  border: 1px solid #d0d6df;\n"
    "}\n"
    ".brand-title { font-size: 1.12rem; font-weight: 700; color: #000000; letter-spacing: -0.2px; }\n"
    ".brand-sub { font-size: 0.72rem; color: #333333; display: block; }\n"
    ".sidebar-label {\n"
    "  font-size: 0.72rem; font-weight: 700; text-transform: uppercase;\n"
    "  letter-spacing: 0.06em; color: #444444; margin-bottom: 6px; padding-left: 6px;\n"
    "}\n"
    ".side-nav { display: flex; flex-direction: column; gap: 4px; }\n"
    ".side-nav a {\n"
    "  display: flex; align-items: center; gap: 9px;\n"
    "  text-decoration: none; color: #111111; font-size: 0.88rem; font-weight: 500;\n"
    "  padding: 9px 12px; border-radius: 8px; border: 1px solid transparent;\n"
    "}\n"
    ".side-nav a:hover { background: #e6e9ef; color: #000000; }\n"
    ".side-nav a.active {\n"
    "  background: #ffffff; color: #000000; font-weight: 700;\n"
    "  border-color: #d2d8e1; box-shadow: 0 1px 3px rgba(0,0,0,0.05);\n"
    "  border-left: 3px solid #111111;\n"
    "}\n"
    ".sidebar-box {\n"
    "  background: #ffffff; border: 1px solid #d8dde6; border-radius: 10px;\n"
    "  padding: 13px; font-size: 0.81rem;\n"
    "}\n"
    ".sidebar-box-title {\n"
    "  font-weight: 700; color: #000000; margin-bottom: 9px;\n"
    "  display: flex; align-items: center; font-size: 0.8rem;\n"
    "}\n"
    ".sidebar-kv {\n"
    "  display: flex; justify-content: space-between; padding: 3px 0;\n"
    "  color: #222222; font-family: Consolas, monospace; font-size: 0.78rem;\n"
    "}\n"
    ".os-dot {\n"
    "  display: inline-block; width: 8px; height: 8px; border-radius: 50%;\n"
    "  background: #16a34a; margin-right: 7px; vertical-align: middle;\n"
    "}\n"
    ".btn-download {\n"
    "  display: flex; align-items: center; justify-content: center; gap: 7px;\n"
    "  background: #111111 !important; color: #ffffff !important;\n"
    "  padding: 9px 14px !important; border-radius: 8px;\n"
    "  font-weight: 600; font-size: 0.84rem; text-decoration: none;\n"
    "  border: 1px solid #111111 !important;\n"
    "  margin-top: auto;\n"
    "}\n"
    ".btn-download:hover { background: #2b2b2b !important; }\n"
    ".main-wrap {\n"
    "  flex: 1; min-width: 0; display: flex; flex-direction: column; background: #ffffff;\n"
    "}\n"
    ".os-topbar {\n"
    "  background: #ffffff;\n"
    "  border-bottom: 1px solid #e6eaf1;\n"
    "  font-family: Consolas, 'Courier New', monospace;\n"
    "  font-size: 0.76rem;\n"
    "  color: #222222;\n"
    "  padding: 8px 32px;\n"
    "  display: flex; justify-content: space-between; flex-wrap: wrap; gap: 10px;\n"
    "}\n"
    ".container {\n"
    "  max-width: 980px; width: 100%; margin: 0 auto;\n"
    "  padding: 28px 32px 48px; flex: 1;\n"
    "}\n"
    ".page-hero {\n"
    "  padding-bottom: 16px;\n"
    "  margin-bottom: 22px;\n"
    "  border-bottom: 1px solid #e6eaf1;\n"
    "  display: flex; justify-content: space-between; align-items: flex-end;\n"
    "  flex-wrap: wrap; gap: 14px;\n"
    "}\n"
    ".page-hero h1 { font-size: 1.65rem; font-weight: 700; color: #000000; margin-bottom: 4px; letter-spacing: -0.3px; }\n"
    ".page-hero p { font-size: 0.9rem; color: #333333; }\n"
    ".os-pill {\n"
    "  background: #f0f2f6; color: #111111; border: 1px solid #d5dbe4;\n"
    "  padding: 5px 12px; border-radius: 6px; font-size: 0.78rem; font-weight: 600;\n"
    "  font-family: Consolas, monospace;\n"
    "}\n"
    ".alert {\n"
    "  padding: 12px 16px; border-radius: 8px; margin-bottom: 20px;\n"
    "  font-size: 0.88rem; font-weight: 500; border: 1px solid transparent;\n"
    "}\n"
    ".alert-success { background: #ecfdf3; border-color: #a7f3d0; color: #0f5132; }\n"
    ".alert-error   { background: #fef2f2; border-color: #fecaca; color: #842029; }\n"
    ".stats-grid {\n"
    "  display: grid; grid-template-columns: repeat(auto-fit, minmax(165px, 1fr));\n"
    "  gap: 14px; margin-bottom: 24px;\n"
    "}\n"
    ".stat-card {\n"
    "  background: #ffffff; border: 1px solid #e2e6ec; border-radius: 10px;\n"
    "  padding: 15px 16px;\n"
    "}\n"
    ".stat-card.mint { border-color: #d6e4dc; }\n"
    ".stat-label { font-size: 0.8rem; color: #333333; font-weight: 500; margin-bottom: 6px; }\n"
    ".stat-value { font-size: 1.85rem; font-weight: 700; color: #000000; line-height: 1.15; }\n"
    ".stat-value.green { color: #116b46; }\n"
    ".stat-foot { font-size: 0.76rem; color: #444444; margin-top: 6px; }\n"
    ".progress-track {\n"
    "  width: 100%; height: 7px; background: #e6e9ef; border-radius: 999px;\n"
    "  overflow: hidden; margin-top: 9px;\n"
    "}\n"
    ".progress-fill {\n"
    "  height: 100%; background: #158056; border-radius: 999px;\n"
    "}\n"
    ".card {\n"
    "  background: #ffffff; border: 1px solid #e2e6ec; border-radius: 10px;\n"
    "  padding: 20px; margin-bottom: 20px;\n"
    "}\n"
    ".card-head {\n"
    "  display: flex; align-items: center; justify-content: space-between;\n"
    "  flex-wrap: wrap; gap: 10px; margin-bottom: 14px;\n"
    "  padding-bottom: 10px; border-bottom: 1px solid #edf0f5;\n"
    "}\n"
    ".card h2 { font-size: 1.05rem; font-weight: 700; color: #000000; }\n"
    ".sub-text { font-size: 0.84rem; color: #333333; }\n"
    ".quick-grid {\n"
    "  display: grid; grid-template-columns: repeat(auto-fit, minmax(210px, 1fr));\n"
    "  gap: 12px;\n"
    "}\n"
    ".quick-card {\n"
    "  display: block; text-decoration: none; background: #f8f9fb;\n"
    "  border: 1px solid #e2e6ec; border-radius: 9px; padding: 14px;\n"
    "  color: #111111;\n"
    "}\n"
    ".quick-card:hover { background: #f0f2f6; border-color: #111111; }\n"
    ".quick-card strong { display: block; color: #000000; font-size: 0.92rem; margin-bottom: 4px; }\n"
    ".quick-card span { font-size: 0.81rem; color: #333333; }\n"
    ".two-col { display: grid; grid-template-columns: repeat(auto-fit, minmax(320px, 1fr)); gap: 18px; }\n"
    ".form-grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(170px, 1fr)); gap: 12px; }\n"
    ".field label { display: block; font-size: 0.8rem; font-weight: 600; color: #111111; margin-bottom: 5px; }\n"
    ".field input, .field select {\n"
    "  width: 100%; padding: 9px 11px; border: 1px solid #d5dbe4; border-radius: 7px;\n"
    "  font-size: 0.88rem; background: #f8f9fb; color: #111111;\n"
    "}\n"
    ".field input:focus, .field select:focus { outline: none; border-color: #111111; background: #ffffff; }\n"
    ".form-actions { margin-top: 14px; display: flex; gap: 10px; flex-wrap: wrap; }\n"
    ".btn {\n"
    "  display: inline-block; border: 1px solid transparent; border-radius: 7px; padding: 8px 15px;\n"
    "  font-size: 0.85rem; font-weight: 600; cursor: pointer; text-decoration: none;\n"
    "}\n"
    ".btn-primary { background: #111111; color: #ffffff; }\n"
    ".btn-primary:hover { background: #2d2d2d; }\n"
    ".btn-green { background: #158056; color: #ffffff; }\n"
    ".btn-green:hover { background: #116946; }\n"
    ".btn-danger { background: #dc2626; color: #ffffff; padding: 5px 12px; font-size: 0.8rem; }\n"
    ".btn-danger:hover { background: #b91c1c; }\n"
    ".btn-outline {\n"
    "  background: #ffffff; color: #111111; border: 1px solid #cfd6df;\n"
    "  padding: 6px 12px; font-size: 0.82rem;\n"
    "}\n"
    ".btn-outline:hover { background: #f0f2f6; border-color: #111111; }\n"
    ".btn-warn {\n"
    "  background: #fff7ed; color: #9a3412; border: 1px solid #fdba74;\n"
    "  padding: 5px 12px; font-size: 0.8rem;\n"
    "}\n"
    ".btn-warn:hover { background: #ffedd5; }\n"
    ".table-wrap { overflow-x: auto; }\n"
    "table { width: 100%; border-collapse: collapse; font-size: 0.86rem; }\n"
    "th {\n"
    "  background: #f8f9fb; color: #000000; text-align: left;\n"
    "  padding: 10px 12px; font-weight: 700; border-bottom: 1px solid #dce1e8;\n"
    "}\n"
    "td { padding: 10px 12px; border-bottom: 1px solid #edf0f5; color: #111111; vertical-align: middle; }\n"
    "tr:hover td { background: #f8f9fb; }\n"
    ".badge {\n"
    "  display: inline-block; padding: 3px 9px; border-radius: 999px;\n"
    "  font-size: 0.74rem; font-weight: 700;\n"
    "}\n"
    ".badge-green { background: #ecfdf3; color: #0f5132; border: 1px solid #86efac; }\n"
    ".badge-blue  { background: #f0f2f6; color: #111111; border: 1px solid #c9d0da; }\n"
    ".badge-amber { background: #fffbeb; color: #92400e; border: 1px solid #fcd34d; }\n"
    ".badge-red   { background: #fef2f2; color: #991b1b; border: 1px solid #fca5a5; }\n"
    ".info-strip { display: flex; flex-wrap: wrap; gap: 10px; margin-bottom: 18px; }\n"
    ".info-pill {\n"
    "  background: #f8f9fb; border: 1px solid #dce1e8; border-radius: 7px;\n"
    "  padding: 7px 12px; font-size: 0.81rem; color: #111111; font-weight: 600;\n"
    "  font-family: Consolas, monospace;\n"
    "}\n"
    ".ram-legend { display: flex; gap: 16px; align-items: center; flex-wrap: wrap; font-size: 0.84rem; color: #111111; }\n"
    ".swatch { display: inline-block; width: 13px; height: 13px; border-radius: 3px; vertical-align: middle; margin-right: 5px; }\n"
    ".swatch-used { background: #f0f2f6; border: 1px solid #111111; }\n"
    ".swatch-free { background: #ecfdf3; border: 1px dashed #158056; }\n"
    ".ram-grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(205px, 1fr)); gap: 11px; }\n"
    ".frame-box { border-radius: 8px; padding: 12px 13px; border: 1px solid transparent; }\n"
    ".frame-used { background: #f4f6f9; border-color: #c8d0db; border-left: 4px solid #111111; }\n"
    ".frame-free { background: #f0fdf4; border: 1px dashed #4ade80; border-left: 4px solid #158056; }\n"
    ".frame-main { font-weight: 700; font-size: 0.9rem; color: #000000; font-family: Consolas, monospace; }\n"
    ".frame-free .frame-main { color: #0f5132; }\n"
    ".frame-meta { font-size: 0.78rem; color: #333333; margin-top: 4px; }\n"
    ".trans-box { margin-top: 14px; padding: 13px 15px; border-radius: 8px; font-size: 0.86rem; }\n"
    ".trans-ok  { background: #f8f9fb; border: 1px solid #cfd6df; color: #111111; }\n"
    ".trans-err { background: #fef2f2; border: 1px solid #fca5a5; color: #842029; }\n"
    ".trans-math { font-family: Consolas, monospace; margin-top: 5px; font-weight: 700; color: #000000; }\n"
    ".log-console {\n"
    "  background: #f8f9fb; color: #111111; border: 1px solid #dce1e8; border-radius: 8px;\n"
    "  padding: 14px 16px; font-family: Consolas, 'Courier New', monospace;\n"
    "  font-size: 0.81rem; line-height: 1.65; overflow-x: auto;\n"
    "}\n"
    ".log-step { color: #116b46; font-weight: 700; }\n"
    ".log-fn   { color: #000000; font-weight: 700; }\n"
    ".code-box {\n"
    "  background: #f8f9fb; color: #111111; border: 1px solid #dce1e8; border-radius: 8px;\n"
    "  padding: 14px 16px; font-family: Consolas, 'Courier New', monospace;\n"
    "  font-size: 0.8rem; line-height: 1.5; max-height: 540px;\n"
    "  overflow: auto; white-space: pre;\n"
    "}\n"
    ".inline-form { display: inline; }\n"
    ".empty-msg { color: #333333; font-size: 0.88rem; padding: 10px 0; }\n"
    ".footer {\n"
    "  text-align: center; padding: 16px 24px; color: #333333; font-size: 0.8rem;\n"
    "  border-top: 1px solid #e6eaf1; background: #ffffff;\n"
    "}\n"
    ".footer a { color: #000000; font-weight: 600; text-decoration: underline; }\n"
    "@media (max-width: 820px) {\n"
    "  .app-shell { flex-direction: column; }\n"
    "  .sidebar { width: 100%; height: auto; position: static; border-right: none; border-bottom: 1px solid #dfe3ea; }\n"
    "  .container { padding: 20px 16px 36px; }\n"
    "  .os-topbar { padding: 8px 16px; }\n"
    "}\n";

/* ===================== SHARED PAGE LAYOUT (NAV + FOOTER) ===================== */

static void render_page_start(HtmlBuf *hb, const char *page_title, const char *active_route) {
    int used = count_used_frames();
    int free_f = count_free_frames();
    double util = ((double)used * 100.0) / (double)TOTAL_FRAMES;

    buf_append_str(hb, "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n");
    buf_append_str(hb, "<meta charset=\"UTF-8\">\n");
    buf_append_str(hb, "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n");
    buf_appendf(hb, "<title>MediMem &ndash; %s</title>\n<style>\n", page_title);
    buf_append_str(hb, CSS_STYLES);
    buf_append_str(hb, "</style>\n</head>\n<body>\n");

    buf_append_str(hb,
        "<div class=\"app-shell\">\n"
        "  <aside class=\"sidebar\">\n"
        "    <a href=\"/dashboard\" class=\"brand\">\n"
        "      <span class=\"brand-icon\">\n"
        "        <svg width=\"20\" height=\"20\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#111111\" stroke-width=\"2.3\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n"
        "          <path d=\"M22 12h-4l-3 9L9 3l-3 9H2\"/>\n"
        "        </svg>\n"
        "      </span>\n"
        "      <span>\n"
        "        <span class=\"brand-title\">MediMem OS</span>\n"
        "        <span class=\"brand-sub\">Healthcare Paging System</span>\n"
        "      </span>\n"
        "    </a>\n"
        "    <div>\n"
        "      <div class=\"sidebar-label\">Navigation</div>\n"
        "      <nav class=\"side-nav\">\n");

    buf_appendf(hb, "        <a href=\"/dashboard\"%s>Dashboard</a>\n",
                strcmp(active_route, "/dashboard") == 0 ? " class=\"active\"" : "");
    buf_appendf(hb, "        <a href=\"/patients\"%s>Patients</a>\n",
                strcmp(active_route, "/patients") == 0 ? " class=\"active\"" : "");
    buf_appendf(hb, "        <a href=\"/paging\"%s>Paging Manager</a>\n",
                strcmp(active_route, "/paging") == 0 ? " class=\"active\"" : "");
    buf_appendf(hb, "        <a href=\"/memory\"%s>Memory View</a>\n",
                strcmp(active_route, "/memory") == 0 ? " class=\"active\"" : "");
    buf_appendf(hb, "        <a href=\"/pagetable\"%s>Page Table</a>\n",
                strcmp(active_route, "/pagetable") == 0 ? " class=\"active\"" : "");
    buf_appendf(hb, "        <a href=\"/code\"%s>Source &amp; Log</a>\n",
                strcmp(active_route, "/code") == 0 ? " class=\"active\"" : "");

    buf_appendf(hb,
        "      </nav>\n"
        "    </div>\n"
        "    <div class=\"sidebar-box\">\n"
        "      <div class=\"sidebar-box-title\"><span class=\"os-dot\"></span>OS Paging Status</div>\n"
        "      <div class=\"sidebar-kv\"><span>Total RAM</span><strong>%d KB</strong></div>\n"
        "      <div class=\"sidebar-kv\"><span>Page / Frame</span><strong>%d KB</strong></div>\n"
        "      <div class=\"sidebar-kv\"><span>Used Frames</span><strong>%d / %d</strong></div>\n"
        "      <div class=\"sidebar-kv\"><span>Free Frames</span><strong>%d</strong></div>\n"
        "      <div class=\"progress-track\"><div class=\"progress-fill\" style=\"width: %.1f%%;\"></div></div>\n"
        "    </div>\n"
        "    <a href=\"/download\" class=\"btn-download\">\n"
        "      <svg width=\"15\" height=\"15\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2.4\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n"
        "        <path d=\"M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4\"/>\n"
        "        <polyline points=\"7 10 12 15 17 10\"/>\n"
        "        <line x1=\"12\" y1=\"15\" x2=\"12\" y2=\"3\"/>\n"
        "      </svg>\n"
        "      Download C Source Code\n"
        "    </a>\n"
        "  </aside>\n"
        "  <div class=\"main-wrap\">\n"
        "    <div class=\"os-topbar\">\n"
        "      <span><span class=\"os-dot\"></span>OS Module: Paging (Memory Management)</span>\n"
        "      <span>RAM: %d KB (%d Frames &times; %d KB) &bull; Used: %d &bull; Free: %d</span>\n"
        "    </div>\n"
        "    <main class=\"container\">\n",
        TOTAL_FRAMES * PAGE_SIZE_KB, PAGE_SIZE_KB, used, TOTAL_FRAMES, free_f, util,
        TOTAL_FRAMES * PAGE_SIZE_KB, TOTAL_FRAMES, PAGE_SIZE_KB, used, free_f);
}

static void render_status_banner(HtmlBuf *hb) {
    if (status_type == 1 && status_msg[0] != '\0') {
        buf_append_str(hb, "<div class=\"alert alert-success\">");
        buf_append_escaped(hb, status_msg);
        buf_append_str(hb, "</div>\n");
    } else if (status_type == 2 && status_msg[0] != '\0') {
        buf_append_str(hb, "<div class=\"alert alert-error\">");
        buf_append_escaped(hb, status_msg);
        buf_append_str(hb, "</div>\n");
    }
}

static void render_exec_log_console(HtmlBuf *hb, int max_items) {
    int i, shown = exec_log_count;
    if (max_items > 0 && shown > max_items) shown = max_items;

    buf_append_str(hb, "<div class=\"log-console\">\n");
    if (shown == 0) {
        buf_append_str(hb, "No C operations logged yet.\n");
    } else {
        for (i = 0; i < shown; i++) {
            buf_appendf(hb, "<div><span class=\"log-step\">[C-PAGING #%02d]</span> "
                        "<span class=\"log-fn\">%s()</span> &rarr; ",
                        exec_logs[i].step_no, exec_logs[i].func_name);
            buf_append_escaped(hb, exec_logs[i].details);
            buf_append_str(hb, "</div>\n");
        }
    }
    buf_append_str(hb, "</div>\n");
}

static void render_page_end(HtmlBuf *hb) {
    buf_append_str(hb,
        "    </main>\n"
        "    <footer class=\"footer\">\n"
        "      MediMem &ndash; AI-Based Smart Healthcare Data and Memory Management System &bull; "
        "Operating Systems Mini Project (Paging) &bull; "
        "<a href=\"/code\">View Source</a> &bull; "
        "<a href=\"/download\">Download main.c</a>\n"
        "    </footer>\n"
        "  </div>\n"
        "</div>\n"
        "</body>\n</html>\n");
}

/* ===================== INDIVIDUAL PAGE BUILDERS ===================== */

/* PAGE 1: /dashboard */
static void build_dashboard_page(HtmlBuf *hb) {
    int total_patients = count_patients();
    int used_frames = count_used_frames();
    int free_frames = count_free_frames();
    double util_pct = ((double)used_frames * 100.0) / (double)TOTAL_FRAMES;

    render_page_start(hb, "Dashboard", "/dashboard");

    buf_append_str(hb,
        "<div class=\"page-hero\">\n"
        "  <div>\n"
        "    <h1>MediMem &ndash; Smart Healthcare Data &amp; Memory Management</h1>\n"
        "    <p>Operating Systems Mini Project demonstrating <strong>Paging (Memory Management)</strong>.</p>\n"
        "  </div>\n"
        "  <span class=\"os-pill\">OS Concept: Paging (16 Frames &times; 4 KB)</span>\n"
        "</div>\n");

    render_status_banner(hb);

    buf_append_str(hb, "<div class=\"stats-grid\">\n");
    buf_appendf(hb,
        "  <div class=\"stat-card\"><div class=\"stat-label\">Total Patients</div>"
        "<div class=\"stat-value\">%d</div><div class=\"stat-foot\">Capacity: %d records</div></div>\n",
        total_patients, MAX_PATIENTS);
    buf_appendf(hb,
        "  <div class=\"stat-card\"><div class=\"stat-label\">Total Memory Frames</div>"
        "<div class=\"stat-value\">%d</div><div class=\"stat-foot\">%d KB RAM (%d KB / frame)</div></div>\n",
        TOTAL_FRAMES, TOTAL_FRAMES * PAGE_SIZE_KB, PAGE_SIZE_KB);
    buf_appendf(hb,
        "  <div class=\"stat-card\"><div class=\"stat-label\">Used Memory Frames</div>"
        "<div class=\"stat-value\">%d</div><div class=\"stat-foot\">%d KB currently occupied</div></div>\n",
        used_frames, used_frames * PAGE_SIZE_KB);
    buf_appendf(hb,
        "  <div class=\"stat-card mint\"><div class=\"stat-label\">Available Memory Frames</div>"
        "<div class=\"stat-value green\">%d</div><div class=\"stat-foot\">%d KB free in RAM</div></div>\n",
        free_frames, free_frames * PAGE_SIZE_KB);
    buf_appendf(hb,
        "  <div class=\"stat-card mint\"><div class=\"stat-label\">Memory Utilization</div>"
        "<div class=\"stat-value\">%.1f%%</div>"
        "<div class=\"progress-track\"><div class=\"progress-fill\" style=\"width: %.1f%%;\"></div></div></div>\n",
        util_pct, util_pct);
    buf_append_str(hb, "</div>\n");

    /* Quick navigation cards */
    buf_append_str(hb,
        "<div class=\"card\">\n"
        "  <div class=\"card-head\"><h2>Explore MediMem Modules</h2>"
        "<span class=\"sub-text\">Each section opens as its own dedicated page</span></div>\n"
        "  <div class=\"quick-grid\">\n"
        "    <a class=\"quick-card\" href=\"/patients\"><strong>Patient Management (/patients)</strong>"
        "<span>Add patient vitals, view records, and delete records to release RAM frames.</span></a>\n"
        "    <a class=\"quick-card\" href=\"/paging\"><strong>Paging Manager (/paging)</strong>"
        "<span>Allocate/deallocate pages and translate Logical Addresses to Physical Addresses.</span></a>\n"
        "    <a class=\"quick-card\" href=\"/memory\"><strong>Memory Visualization (/memory)</strong>"
        "<span>Inspect all 16 colour-coded physical RAM frames (occupied vs. free).</span></a>\n"
        "    <a class=\"quick-card\" href=\"/pagetable\"><strong>Page Table (/pagetable)</strong>"
        "<span>View live logical page to physical frame mappings for every patient.</span></a>\n"
        "    <a class=\"quick-card\" href=\"/code\"><strong>Live C Code &amp; Log (/code)</strong>"
        "<span>Show live C function execution logs and inspect or download main.c.</span></a>\n"
        "  </div>\n"
        "</div>\n");

    /* Recent live C backend execution preview */
    buf_append_str(hb,
        "<div class=\"card\">\n"
        "  <div class=\"card-head\"><h2>Live C Backend Execution Log</h2>"
        "<a href=\"/code\" class=\"btn btn-outline\">Open Full C Code &amp; Log &rarr;</a></div>\n");
    render_exec_log_console(hb, 6);
    buf_append_str(hb, "</div>\n");

    render_page_end(hb);
}

/* PAGE 2: /patients */
static void build_patients_page(HtmlBuf *hb) {
    int i, next_id = 101;
    int total_patients = count_patients();

    for (i = 0; i < MAX_PATIENTS; i++) {
        if (patients[i].active && patients[i].id >= next_id) next_id = patients[i].id + 1;
    }

    render_page_start(hb, "Patient Management", "/patients");

    buf_appendf(hb,
        "<div class=\"page-hero\">\n"
        "  <div><h1>Patient Management</h1>"
        "<p>Register new patient vitals, automatically divide data into 4 KB pages, or delete records to release RAM frames.</p></div>\n"
        "  <span class=\"os-pill\">%d Patients &bull; %d Free Frames</span>\n"
        "</div>\n",
        total_patients, count_free_frames());

    render_status_banner(hb);

    buf_append_str(hb,
        "<div class=\"card\">\n"
        "  <div class=\"card-head\"><h2>Add New Patient</h2>"
        "<span class=\"sub-text\">Automatically allocates fixed-size 4 KB pages in RAM</span></div>\n"
        "  <form method=\"POST\" action=\"/add-patient\">\n"
        "    <div class=\"form-grid\">\n");
    buf_appendf(hb,
        "      <div class=\"field\"><label for=\"pid\">Patient ID</label>"
        "<input id=\"pid\" name=\"id\" type=\"number\" min=\"1\" max=\"99999\" value=\"%d\" required></div>\n",
        next_id);
    buf_append_str(hb,
        "      <div class=\"field\"><label for=\"pname\">Patient Name</label>"
        "<input id=\"pname\" name=\"name\" type=\"text\" maxlength=\"60\" placeholder=\"e.g. Meera Krishnan\" required></div>\n"
        "      <div class=\"field\"><label for=\"phr\">Heart Rate (bpm)</label>"
        "<input id=\"phr\" name=\"heart_rate\" type=\"number\" min=\"20\" max=\"240\" value=\"78\" required></div>\n"
        "      <div class=\"field\"><label for=\"pbp\">Blood Pressure (mmHg)</label>"
        "<input id=\"pbp\" name=\"blood_pressure\" type=\"text\" maxlength=\"15\" value=\"120/80\" required></div>\n"
        "      <div class=\"field\"><label for=\"pspo2\">Oxygen Saturation (%)</label>"
        "<input id=\"pspo2\" name=\"spo2\" type=\"number\" min=\"50\" max=\"100\" value=\"98\" required></div>\n"
        "      <div class=\"field\"><label for=\"ptemp\">Body Temperature (&deg;C)</label>"
        "<input id=\"ptemp\" name=\"temperature\" type=\"number\" step=\"0.1\" min=\"30.0\" max=\"45.0\" value=\"36.8\" required></div>\n"
        "      <div class=\"field\"><label for=\"psize\">Record Data Size</label>\n"
        "        <select id=\"psize\" name=\"data_size_kb\">\n"
        "          <option value=\"4\">4 KB (1 Page)</option>\n"
        "          <option value=\"8\" selected>8 KB (2 Pages)</option>\n"
        "          <option value=\"12\">12 KB (3 Pages)</option>\n"
        "          <option value=\"16\">16 KB (4 Pages)</option>\n"
        "          <option value=\"20\">20 KB (5 Pages)</option>\n"
        "        </select>\n"
        "      </div>\n"
        "    </div>\n"
        "    <div class=\"form-actions\">\n"
        "      <button type=\"submit\" class=\"btn btn-primary\">Add Patient &amp; Allocate Pages</button>\n"
        "      <a href=\"/memory\" class=\"btn btn-outline\">View RAM Frames &rarr;</a>\n"
        "      <a href=\"/pagetable\" class=\"btn btn-outline\">View Page Table &rarr;</a>\n"
        "    </div>\n"
        "  </form>\n"
        "</div>\n");

    buf_append_str(hb,
        "<div class=\"card\">\n"
        "  <div class=\"card-head\"><h2>Registered Patients</h2>"
        "<span class=\"sub-text\">Deleting a patient frees all its physical RAM frames</span></div>\n");

    if (total_patients == 0) {
        buf_append_str(hb, "  <p class=\"empty-msg\">No patients registered. Add a patient above or reset sample data in the Paging Manager.</p>\n");
    } else {
        buf_append_str(hb,
            "  <div class=\"table-wrap\"><table>\n"
            "    <thead><tr><th>ID</th><th>Patient Name</th><th>Heart Rate</th><th>Blood Pressure</th>"
            "<th>SpO2</th><th>Temp</th><th>Health</th><th>Data / Pages</th><th>RAM</th><th>Action</th></tr></thead>\n"
            "    <tbody>\n");
        for (i = 0; i < MAX_PATIENTS; i++) {
            const char *hstat, *hbadge;
            if (!patients[i].active) continue;
            hstat = get_health_status(&patients[i]);
            if (strcmp(hstat, "Alert") == 0) hbadge = "badge-red";
            else if (strcmp(hstat, "Monitor") == 0) hbadge = "badge-amber";
            else hbadge = "badge-green";

            buf_appendf(hb, "      <tr><td><strong>%d</strong></td><td>", patients[i].id);
            buf_append_escaped(hb, patients[i].name);
            buf_appendf(hb, "</td><td>%d bpm</td><td>", patients[i].heart_rate);
            buf_append_escaped(hb, patients[i].blood_pressure);
            buf_appendf(hb,
                "</td><td>%d%%</td><td>%.1f &deg;C</td>"
                "<td><span class=\"badge %s\">%s</span></td>"
                "<td>%d KB (%d %s)</td>"
                "<td><span class=\"badge %s\">%s</span></td>"
                "<td><form class=\"inline-form\" method=\"POST\" action=\"/delete-patient\">"
                "<input type=\"hidden\" name=\"id\" value=\"%d\">"
                "<button type=\"submit\" class=\"btn btn-danger\">Delete</button></form></td></tr>\n",
                patients[i].spo2, patients[i].temperature,
                hbadge, hstat,
                patients[i].data_size_kb, patients[i].num_pages,
                patients[i].num_pages == 1 ? "Page" : "Pages",
                patients[i].memory_allocated ? "badge-blue" : "badge-amber",
                patients[i].memory_allocated ? "Allocated" : "Deallocated",
                patients[i].id);
        }
        buf_append_str(hb, "    </tbody>\n  </table></div>\n");
    }
    buf_append_str(hb, "</div>\n");

    render_page_end(hb);
}

/* PAGE 3: /paging */
static void build_paging_page(HtmlBuf *hb) {
    int i;
    int used_frames = count_used_frames();
    int free_frames = count_free_frames();

    render_page_start(hb, "Paging Manager", "/paging");

    buf_append_str(hb,
        "<div class=\"page-hero\">\n"
        "  <div><h1>Paging Manager (Main OS Module)</h1>"
        "<p>Demonstrates fixed-size paging, non-contiguous frame allocation, deallocation, and logical-to-physical address translation.</p></div>\n"
        "  <form class=\"inline-form\" method=\"POST\" action=\"/reset\">"
        "    <button type=\"submit\" class=\"btn btn-outline\">Reset Sample Data</button>"
        "  </form>\n"
        "</div>\n");

    render_status_banner(hb);

    buf_appendf(hb,
        "<div class=\"info-strip\">\n"
        "  <span class=\"info-pill\">Total Physical RAM: %d KB</span>\n"
        "  <span class=\"info-pill\">Total Frames: %d</span>\n"
        "  <span class=\"info-pill\">Page &amp; Frame Size: %d KB (%d Bytes)</span>\n"
        "  <span class=\"info-pill\">Occupied: %d | Free: %d</span>\n"
        "</div>\n",
        TOTAL_FRAMES * PAGE_SIZE_KB, TOTAL_FRAMES, PAGE_SIZE_KB, PAGE_SIZE_BYTES,
        used_frames, free_frames);

    buf_append_str(hb, "<div class=\"two-col\">\n");

    /* Allocate / Deallocate Card */
    buf_append_str(hb,
        "  <div class=\"card\">\n"
        "    <div class=\"card-head\"><h2>Allocate / Deallocate Patient Pages</h2></div>\n"
        "    <p class=\"sub-text\" style=\"margin-bottom:12px;\">"
        "Deallocate a middle patient to create free frames, then allocate or add a patient to see non-contiguous paging.</p>\n");

    if (count_patients() == 0) {
        buf_append_str(hb, "    <p class=\"empty-msg\">No patients registered. Go to <a href=\"/patients\">Patients</a> to add one.</p>\n");
    } else {
        buf_append_str(hb,
            "    <div class=\"table-wrap\"><table>\n"
            "      <thead><tr><th>Patient</th><th>Pages</th><th>Status</th><th>Action</th></tr></thead><tbody>\n");
        for (i = 0; i < MAX_PATIENTS; i++) {
            if (!patients[i].active) continue;
            buf_appendf(hb, "        <tr><td><strong>%d</strong> &ndash; ", patients[i].id);
            buf_append_escaped(hb, patients[i].name);
            buf_appendf(hb, "</td><td>%d</td><td><span class=\"badge %s\">%s</span></td><td>",
                        patients[i].num_pages,
                        patients[i].memory_allocated ? "badge-green" : "badge-amber",
                        patients[i].memory_allocated ? "In RAM" : "Freed");
            if (patients[i].memory_allocated) {
                buf_appendf(hb,
                    "<form class=\"inline-form\" method=\"POST\" action=\"/deallocate\">"
                    "<input type=\"hidden\" name=\"id\" value=\"%d\">"
                    "<button type=\"submit\" class=\"btn btn-warn\">Deallocate</button></form>",
                    patients[i].id);
            } else {
                buf_appendf(hb,
                    "<form class=\"inline-form\" method=\"POST\" action=\"/allocate\">"
                    "<input type=\"hidden\" name=\"id\" value=\"%d\">"
                    "<button type=\"submit\" class=\"btn btn-green\" style=\"padding:5px 12px;font-size:0.8rem;\">Allocate</button></form>",
                    patients[i].id);
            }
            buf_append_str(hb, "</td></tr>\n");
        }
        buf_append_str(hb, "      </tbody></table></div>\n");
    }
    buf_append_str(hb, "  </div>\n");

    /* Logical-to-Physical Address Translator Card */
    buf_append_str(hb,
        "  <div class=\"card\">\n"
        "    <div class=\"card-head\"><h2>Logical-to-Physical Address Translator</h2></div>\n"
        "    <p class=\"sub-text\" style=\"margin-bottom:12px;\">"
        "Looks up a patient's Logical Page in the Page Table and computes the Physical RAM Address.</p>\n"
        "    <form method=\"POST\" action=\"/translate\">\n"
        "      <div class=\"form-grid\">\n"
        "        <div class=\"field\"><label for=\"tpid\">Select Patient</label><select id=\"tpid\" name=\"patient_id\">\n");

    for (i = 0; i < MAX_PATIENTS; i++) {
        if (!patients[i].active) continue;
        buf_appendf(hb, "          <option value=\"%d\"%s>Patient %d &ndash; ",
                    patients[i].id,
                    (last_translation.has_result && last_translation.patient_id == patients[i].id) ? " selected" : "",
                    patients[i].id);
        buf_append_escaped(hb, patients[i].name);
        buf_appendf(hb, " (%d pages)</option>\n", patients[i].num_pages);
    }

    buf_appendf(hb,
        "        </select></div>\n"
        "        <div class=\"field\"><label for=\"tpage\">Logical Page Number</label>"
        "<input id=\"tpage\" name=\"page_number\" type=\"number\" min=\"0\" max=\"%d\" value=\"%d\" required></div>\n"
        "        <div class=\"field\"><label for=\"toff\">Offset (0 &ndash; %d bytes)</label>"
        "<input id=\"toff\" name=\"offset\" type=\"number\" min=\"0\" max=\"%d\" value=\"%d\" required></div>\n"
        "      </div>\n"
        "      <div class=\"form-actions\"><button type=\"submit\" class=\"btn btn-primary\">Translate Logical Address</button></div>\n"
        "    </form>\n",
        MAX_PAGES_PER_PATIENT - 1,
        last_translation.has_result ? last_translation.page_number : 0,
        PAGE_SIZE_BYTES - 1, PAGE_SIZE_BYTES - 1,
        last_translation.has_result ? last_translation.offset : 256);

    if (last_translation.has_result) {
        if (last_translation.success) {
            buf_append_str(hb, "    <div class=\"trans-box trans-ok\"><div><strong>Translation Successful:</strong> ");
            buf_append_escaped(hb, last_translation.message);
            buf_appendf(hb,
                "</div>\n"
                "      <div class=\"trans-math\">Logical Address = (Page %d &times; %d) + %d = %d</div>\n"
                "      <div class=\"trans-math\">Page Table Lookup: Page %d &rarr; Physical Frame %d</div>\n"
                "      <div class=\"trans-math\">Physical Address = (Frame %d &times; %d) + %d = %d</div>\n"
                "    </div>\n",
                last_translation.page_number, PAGE_SIZE_BYTES, last_translation.offset, last_translation.logical_address,
                last_translation.page_number, last_translation.frame_number,
                last_translation.frame_number, PAGE_SIZE_BYTES, last_translation.offset, last_translation.physical_address);
        } else {
            buf_append_str(hb, "    <div class=\"trans-box trans-err\"><strong>Translation Error:</strong> ");
            buf_append_escaped(hb, last_translation.message);
            buf_append_str(hb, "</div>\n");
        }
    }

    buf_append_str(hb, "  </div>\n</div>\n");

    /* Quick link bar to Memory View & Page Table */
    buf_append_str(hb,
        "<div class=\"card\">\n"
        "  <div class=\"card-head\"><h2>Inspect Updated Memory State</h2>"
        "<div><a href=\"/memory\" class=\"btn btn-outline\">Open Memory Visualization &rarr;</a> "
        "<a href=\"/pagetable\" class=\"btn btn-outline\">Open Page Table &rarr;</a></div></div>\n");
    render_exec_log_console(hb, 5);
    buf_append_str(hb, "</div>\n");

    render_page_end(hb);
}

/* PAGE 4: /memory */
static void build_memory_page(HtmlBuf *hb) {
    int i;
    int used_frames = count_used_frames();
    int free_frames = count_free_frames();

    render_page_start(hb, "Memory Visualization", "/memory");

    buf_appendf(hb,
        "<div class=\"page-hero\">\n"
        "  <div><h1>Memory Visualization (Physical RAM)</h1>"
        "<p>Live view of all %d fixed-size physical RAM frames (%d KB each). Blue frames are occupied; green frames are free.</p></div>\n"
        "  <span class=\"os-pill\">%d Occupied &bull; %d Free</span>\n"
        "</div>\n",
        TOTAL_FRAMES, PAGE_SIZE_KB, used_frames, free_frames);

    render_status_banner(hb);

    buf_appendf(hb,
        "<div class=\"card\">\n"
        "  <div class=\"card-head\">\n"
        "    <h2>Physical RAM Frame Map (Frame 0 &ndash; Frame %d)</h2>\n"
        "    <div class=\"ram-legend\">\n"
        "      <span><span class=\"swatch swatch-used\"></span>Occupied (%d)</span>\n"
        "      <span><span class=\"swatch swatch-free\"></span>Free (%d)</span>\n"
        "    </div>\n"
        "  </div>\n"
        "  <div class=\"ram-grid\">\n",
        TOTAL_FRAMES - 1, used_frames, free_frames);

    for (i = 0; i < TOTAL_FRAMES; i++) {
        if (ram[i].is_occupied) {
            int pidx = find_patient_index(ram[i].patient_id);
            buf_appendf(hb,
                "    <div class=\"frame-box frame-used\">\n"
                "      <div class=\"frame-main\">Frame %d &ndash; Patient %d</div>\n"
                "      <div class=\"frame-meta\">Page %d &bull; ",
                ram[i].frame_number, ram[i].patient_id, ram[i].page_number);
            if (pidx != -1) buf_append_escaped(hb, patients[pidx].name);
            buf_appendf(hb, " (%d KB)</div>\n    </div>\n", PAGE_SIZE_KB);
        } else {
            buf_appendf(hb,
                "    <div class=\"frame-box frame-free\">\n"
                "      <div class=\"frame-main\">Frame %d &ndash; Free</div>\n"
                "      <div class=\"frame-meta\">Available (%d KB)</div>\n"
                "    </div>\n",
                ram[i].frame_number, PAGE_SIZE_KB);
        }
    }

    buf_append_str(hb,
        "  </div>\n"
        "  <div class=\"form-actions\">\n"
        "    <a href=\"/paging\" class=\"btn btn-primary\">Manage Paging &rarr;</a>\n"
        "    <a href=\"/pagetable\" class=\"btn btn-outline\">View Page Table &rarr;</a>\n"
        "  </div>\n"
        "</div>\n");

    render_page_end(hb);
}

/* PAGE 5: /pagetable */
static void build_pagetable_page(HtmlBuf *hb) {
    int i, p, any_rows = 0;

    render_page_start(hb, "Page Table", "/pagetable");

    buf_append_str(hb,
        "<div class=\"page-hero\">\n"
        "  <div><h1>Operating System Page Table</h1>"
        "<p>Maps every patient's logical page number to its assigned physical RAM frame number and tracks page status.</p></div>\n"
        "  <span class=\"os-pill\">Auto-Updated on Allocate / Delete</span>\n"
        "</div>\n");

    render_status_banner(hb);

    buf_append_str(hb,
        "<div class=\"card\">\n"
        "  <div class=\"card-head\"><h2>Active Patient Page Table Entries</h2>"
        "<a href=\"/paging\" class=\"btn btn-outline\">Translate Logical Address &rarr;</a></div>\n"
        "  <div class=\"table-wrap\"><table>\n"
        "    <thead><tr><th>Patient ID</th><th>Patient Name</th><th>Page Number</th><th>Frame Number</th><th>Page Status</th></tr></thead>\n"
        "    <tbody>\n");

    for (i = 0; i < MAX_PATIENTS; i++) {
        if (!patients[i].active) continue;
        for (p = 0; p < patients[i].num_pages; p++) {
            PageTableEntry *pte = &patients[i].page_table[p];
            any_rows = 1;
            buf_appendf(hb, "      <tr><td><strong>%d</strong></td><td>", patients[i].id);
            buf_append_escaped(hb, patients[i].name);
            buf_appendf(hb, "</td><td>Page %d</td>", pte->page_number);
            if (pte->is_allocated && pte->frame_number >= 0) {
                buf_appendf(hb,
                    "<td><strong>Frame %d</strong></td>"
                    "<td><span class=\"badge badge-green\">Allocated</span></td></tr>\n",
                    pte->frame_number);
            } else {
                buf_append_str(hb,
                    "<td>&mdash;</td>"
                    "<td><span class=\"badge badge-amber\">Deallocated</span></td></tr>\n");
            }
        }
    }

    if (!any_rows) {
        buf_append_str(hb, "      <tr><td colspan=\"5\" class=\"empty-msg\">Page table is empty. Add a patient to allocate pages.</td></tr>\n");
    }

    buf_append_str(hb, "    </tbody>\n  </table></div>\n</div>\n");
    render_page_end(hb);
}

/* PAGE 6: /code (Live C Execution Log + main.c Source Code Viewer) */
static void build_code_page(HtmlBuf *hb) {
    FILE *fp = fopen("main.c", "rb");
    char line[512];
    int line_no = 1;

    if (!fp) fp = fopen("MediMem/main.c", "rb");

    render_page_start(hb, "C Code & Live Log", "/code");

    buf_append_str(hb,
        "<div class=\"page-hero\">\n"
        "  <div><h1>Live C Execution Log &amp; Source Code (main.c)</h1>"
        "<p>Every page request, memory allocation, deallocation, and address translation runs directly in C (compiled with GCC).</p></div>\n"
        "  <a href=\"/download\" class=\"btn-download\">Download C Source Code (main.c)</a>\n"
        "</div>\n");

    buf_append_str(hb,
        "<div class=\"card\">\n"
        "  <div class=\"card-head\"><h2>Live C Paging Execution Log</h2>"
        "<span class=\"sub-text\">Also printed in real time inside the VS Code terminal</span></div>\n");
    render_exec_log_console(hb, MAX_EXEC_LOGS);
    buf_append_str(hb, "</div>\n");

    buf_append_str(hb,
        "<div class=\"card\">\n"
        "  <div class=\"card-head\"><h2>Complete C Source File (main.c)</h2>"
        "<a href=\"/download\" class=\"btn btn-green\">Download main.c</a></div>\n"
        "  <div class=\"code-box\">");

    if (!fp) {
        buf_append_str(hb, "main.c could not be opened from the current working directory.");
    } else {
        while (fgets(line, sizeof(line), fp) != NULL) {
            if (hb->len + 1024 >= hb->cap) {
                buf_append_str(hb, "\n... (Click 'Download main.c' to view full file) ...\n");
                break;
            }
            buf_appendf(hb, "%4d | ", line_no++);
            buf_append_escaped(hb, line);
        }
        fclose(fp);
    }

    buf_append_str(hb, "</div>\n</div>\n");
    render_page_end(hb);
}

/* ===================== SIMPLE WINSOCK2 HTTP SERVER ===================== */

static void send_all(SOCKET client, const char *data, int total_len) {
    int sent = 0;
    while (sent < total_len) {
        int n = send(client, data + sent, total_len - sent, 0);
        if (n <= 0) break;
        sent += n;
    }
}

static void send_redirect(SOCKET client, const char *location) {
    char resp[512];
    int len = snprintf(resp, sizeof(resp),
                       "HTTP/1.1 303 See Other\r\n"
                       "Location: %s\r\n"
                       "Content-Length: 0\r\n"
                       "Connection: close\r\n\r\n",
                       location);
    send_all(client, resp, len);
}

static void send_html_response(SOCKET client, const char *route) {
    static char html_storage[RESP_BUF_SIZE];
    char header[512];
    HtmlBuf hb;
    int hdr_len;

    buf_init(&hb, html_storage, sizeof(html_storage));

    if (strcmp(route, "/patients") == 0) {
        build_patients_page(&hb);
    } else if (strcmp(route, "/paging") == 0) {
        build_paging_page(&hb);
    } else if (strcmp(route, "/memory") == 0) {
        build_memory_page(&hb);
    } else if (strcmp(route, "/pagetable") == 0) {
        build_pagetable_page(&hb);
    } else if (strcmp(route, "/code") == 0) {
        build_code_page(&hb);
    } else {
        build_dashboard_page(&hb);
    }

    hdr_len = snprintf(header, sizeof(header),
                       "HTTP/1.1 200 OK\r\n"
                       "Content-Type: text/html; charset=UTF-8\r\n"
                       "Content-Length: %lu\r\n"
                       "Cache-Control: no-store\r\n"
                       "Connection: close\r\n\r\n",
                       (unsigned long)hb.len);

    send_all(client, header, hdr_len);
    send_all(client, hb.data, (int)hb.len);
}

/* Read actual main.c from disk and send as a downloadable file */
static void send_source_download(SOCKET client) {
    FILE *fp = fopen("main.c", "rb");
    long file_size;
    char *file_buf;
    char header[512];
    int hdr_len;

    if (!fp) fp = fopen("MediMem/main.c", "rb");

    if (!fp) {
        const char *not_found =
            "HTTP/1.1 404 Not Found\r\n"
            "Content-Type: text/plain; charset=UTF-8\r\n"
            "Connection: close\r\n\r\n"
            "Error: main.c was not found in the current working directory.\n";
        send_all(client, not_found, (int)strlen(not_found));
        return;
    }

    fseek(fp, 0, SEEK_END);
    file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (file_size <= 0) {
        fclose(fp);
        return;
    }

    file_buf = (char *)malloc((size_t)file_size);
    if (!file_buf) {
        fclose(fp);
        return;
    }

    if ((long)fread(file_buf, 1, (size_t)file_size, fp) == file_size) {
        hdr_len = snprintf(header, sizeof(header),
                           "HTTP/1.1 200 OK\r\n"
                           "Content-Type: text/plain; charset=UTF-8\r\n"
                           "Content-Disposition: attachment; filename=\"main.c\"\r\n"
                           "Content-Length: %ld\r\n"
                           "Connection: close\r\n\r\n",
                           file_size);
        send_all(client, header, hdr_len);
        send_all(client, file_buf, (int)file_size);
    }

    free(file_buf);
    fclose(fp);
}

static int starts_with_ci(const char *str, const char *prefix) {
    while (*prefix) {
        if (tolower((unsigned char)*str) != tolower((unsigned char)*prefix)) return 0;
        str++;
        prefix++;
    }
    return 1;
}

static int parse_content_length(const char *headers) {
    const char *p = headers;
    while (*p) {
        if (starts_with_ci(p, "Content-Length:")) return atoi(p + 15);
        p = strchr(p, '\n');
        if (!p) break;
        p++;
    }
    return 0;
}

static int read_http_request(SOCKET client, char *buf, int cap) {
    int total = 0;
    char *header_end = NULL;
    int content_len = 0;

    while (total < cap - 1) {
        int n = recv(client, buf + total, cap - 1 - total, 0);
        if (n <= 0) break;
        total += n;
        buf[total] = '\0';

        if (!header_end) {
            header_end = strstr(buf, "\r\n\r\n");
            if (header_end) content_len = parse_content_length(buf);
        }
        if (header_end) {
            int header_bytes = (int)(header_end - buf) + 4;
            if (total >= header_bytes + content_len) break;
        }
    }

    buf[total] = '\0';
    return total;
}

static void handle_client(SOCKET client) {
    char req[REQ_BUF_SIZE];
    char method[16] = "";
    char path[128] = "";
    char *body = "";
    char *qmark;
    int received;
#ifdef _WIN32
    DWORD timeout_ms = 2500;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout_ms, sizeof(timeout_ms));
#else
    struct timeval tv;
    tv.tv_sec = 2;
    tv.tv_usec = 500000;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif

    received = read_http_request(client, req, sizeof(req));
    if (received <= 0) return;

    sscanf(req, "%15s %127s", method, path);
    qmark = strchr(path, '?');
    if (qmark) *qmark = '\0';

    body = strstr(req, "\r\n\r\n");
    body = body ? (body + 4) : "";

    if (strcmp(method, "HEAD") == 0) {
        const char *ok_head = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=UTF-8\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(client, ok_head, (int)strlen(ok_head));
        return;
    }

    if (strcmp(method, "GET") == 0 && strcmp(path, "/favicon.ico") == 0) {
        const char *no_content = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
        send_all(client, no_content, (int)strlen(no_content));
        return;
    }

    printf("[HTTP] %s %s\n", method, path);
    fflush(stdout);

    if (strcmp(method, "GET") == 0 && strcmp(path, "/download") == 0) {
        send_source_download(client);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/add-patient") == 0) {
        char f_id[32], f_name[64], f_hr[32], f_bp[20], f_spo2[32], f_temp[32], f_size[32];
        get_form_field(body, "id", f_id, sizeof(f_id));
        get_form_field(body, "name", f_name, sizeof(f_name));
        get_form_field(body, "heart_rate", f_hr, sizeof(f_hr));
        get_form_field(body, "blood_pressure", f_bp, sizeof(f_bp));
        get_form_field(body, "spo2", f_spo2, sizeof(f_spo2));
        get_form_field(body, "temperature", f_temp, sizeof(f_temp));
        get_form_field(body, "data_size_kb", f_size, sizeof(f_size));

        add_patient_record(atoi(f_id), f_name, atoi(f_hr), f_bp,
                           atoi(f_spo2), (float)atof(f_temp), atoi(f_size), 0);
        send_redirect(client, "/patients");
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/delete-patient") == 0) {
        char f_id[32];
        get_form_field(body, "id", f_id, sizeof(f_id));
        delete_patient_record(atoi(f_id));
        send_redirect(client, "/patients");
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/allocate") == 0) {
        char f_id[32], frames_used[128];
        int idx;
        get_form_field(body, "id", f_id, sizeof(f_id));
        idx = find_patient_index(atoi(f_id));
        if (idx != -1) {
            if (allocate_pages(idx, frames_used, sizeof(frames_used))) {
                set_status(1, "Allocated %d page(s) for Patient %d (%s) into %s.",
                           patients[idx].num_pages, patients[idx].id,
                           patients[idx].name, frames_used);
            }
        } else {
            set_status(2, "Patient not found for allocation.");
        }
        send_redirect(client, "/paging");
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/deallocate") == 0) {
        char f_id[32], frames_freed[128];
        int idx, released;
        get_form_field(body, "id", f_id, sizeof(f_id));
        idx = find_patient_index(atoi(f_id));
        if (idx != -1) {
            released = deallocate_pages(idx, frames_freed, sizeof(frames_freed));
            if (released > 0) {
                set_status(1, "Deallocated Patient %d (%s). Released %d frame(s): %s.",
                           patients[idx].id, patients[idx].name, released, frames_freed);
            } else {
                set_status(2, "Patient %d has no allocated frames to release.", patients[idx].id);
            }
        } else {
            set_status(2, "Patient not found for deallocation.");
        }
        send_redirect(client, "/paging");
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/translate") == 0) {
        char f_pid[32], f_page[32], f_off[32];
        get_form_field(body, "patient_id", f_pid, sizeof(f_pid));
        get_form_field(body, "page_number", f_page, sizeof(f_page));
        get_form_field(body, "offset", f_off, sizeof(f_off));
        translate_address(atoi(f_pid), atoi(f_page), atoi(f_off));
        send_redirect(client, "/paging");
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/reset") == 0) {
        load_sample_data();
        send_redirect(client, "/paging");
        return;
    }

    /* Redirect root "/" to "/dashboard" so the address bar always shows the page route */
    if (strcmp(path, "/") == 0) {
        send_redirect(client, "/dashboard");
        return;
    }

    send_html_response(client, path);
}

/* ===================== MAIN ENTRY POINT ===================== */

int main(void) {
#ifdef _WIN32
    WSADATA wsa;
#endif
    SOCKET server_sock, client_sock;
    struct sockaddr_in server_addr, client_addr;
    socklen_t_compat client_len;
    int opt = 1;
    int port = SERVER_PORT;
    const char *env_port = getenv("PORT");

    if (env_port && atoi(env_port) > 0) {
        port = atoi(env_port);
    }

    printf("==================================================================\n");
    printf("  MediMem - Smart Healthcare Data & Memory Management (Paging)\n");
    printf("==================================================================\n");
    fflush(stdout);

    load_sample_data();

#ifdef _WIN32
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        printf("Error: Winsock initialization failed (code %d).\n", WSAGetLastError());
        return 1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sock == INVALID_SOCKET) {
        printf("Error: Could not create socket.\n");
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }

    setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons((unsigned short)port);

    if (bind(server_sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
        printf("Error: Could not bind to port %d.\n", port);
        printf("Another server is already using port %d.\n", port);
        CLOSE_SOCKET(server_sock);
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }

    if (listen(server_sock, 16) == SOCKET_ERROR) {
        printf("Error: Could not listen on port %d.\n", port);
        CLOSE_SOCKET(server_sock);
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }

    printf("  Server URL    : http://localhost:%d/dashboard\n", port);
    printf("  Pages         : /dashboard | /patients | /paging | /memory | /pagetable | /code\n");
    printf("  RAM Setup     : %d KB total (%d frames x %d KB per frame)\n",
           TOTAL_FRAMES * PAGE_SIZE_KB, TOTAL_FRAMES, PAGE_SIZE_KB);
    printf("  Press Ctrl+C in this terminal to stop the server.\n");
    printf("==================================================================\n");
    fflush(stdout);

    while (1) {
        client_len = sizeof(client_addr);
        client_sock = accept(server_sock, (struct sockaddr *)&client_addr, &client_len);
        if (client_sock == INVALID_SOCKET) continue;
        handle_client(client_sock);
        CLOSE_SOCKET(client_sock);
    }

    CLOSE_SOCKET(server_sock);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
