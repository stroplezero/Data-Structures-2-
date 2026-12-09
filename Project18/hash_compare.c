/* 해시 함수와 해시 테이블의 성능 비교 (Windows / Linux 모두 빌드 가능)
 * 빌드(MinGW): gcc -O2 -o hash_compare.exe hash_compare.c
 * 빌드(MSVC) : cl /O2 hash_compare.c
 * 실행: hash_compare.exe dataset_id_ascending_100_sampled_.csv
 * CSV 형식: ID,NAME,GENDER,KOREAN_GRADE,ENGLISH_GRADE,MATH_GRADE (첫 줄 헤더)
 */
#define _CRT_SECURE_NO_WARNINGS
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define MAX_N 100
#define MAX_SCORE 16

typedef struct {
    unsigned long long id;
    char name[64];
    char gender[8];
    int nscore;
    int score[MAX_SCORE];
    int total;
} Student;

static Student stu[MAX_N];
static int n = 0;
static int nsub = 0;
static char subj[MAX_SCORE][32];

/* ---------- CSV 읽기 ---------- */
static int is_number(const char* s) {
    if (!*s) return 0;
    for (; *s; s++) if (*s < '0' || *s > '9') return 0;
    return 1;
}
static void trim(char* s) {
    char* p = s; while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    memmove(s, p, strlen(p) + 1);
    int l = (int)strlen(s);
    while (l > 0 && (s[l - 1] == ' ' || s[l - 1] == '\t' || s[l - 1] == '\r' || s[l - 1] == '\n')) s[--l] = 0;
}
static int load_csv(const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    char line[512];
    int first = 1;
    while (fgets(line, sizeof line, f) && n < MAX_N) {
        char* tok[3 + MAX_SCORE]; int nt = 0;
        for (char* t = strtok(line, ","); t && nt < 3 + MAX_SCORE; t = strtok(NULL, ",")) {
            trim(t); tok[nt++] = t;
        }
        if (nt < 4) continue;
        if (first) {
            first = 0;
            if (!is_number(tok[0])) {            /* 헤더 줄 */
                nsub = nt - 3;
                for (int i = 0; i < nsub; i++) snprintf(subj[i], 32, "%s", tok[i + 3]);
                continue;
            }
        }
        Student* s = &stu[n];
        s->id = strtoull(tok[0], NULL, 10);
        snprintf(s->name, sizeof s->name, "%s", tok[1]);
        snprintf(s->gender, sizeof s->gender, "%s", tok[2]);
        s->nscore = nt - 3; s->total = 0;
        for (int i = 0; i < s->nscore; i++) { s->score[i] = atoi(tok[i + 3]); s->total += s->score[i]; }
        if (s->nscore > nsub) nsub = s->nscore;
        n++;
    }
    fclose(f);
    for (int i = 0; i < nsub; i++) if (!subj[i][0]) snprintf(subj[i], 32, "Score%d", i + 1);
    return n;
}

/* ---------- 해시 함수 (결과: 0 ~ m-1) ---------- */
typedef unsigned (*HashFn)(unsigned long long id, int m);

/* 제산법: id mod m */
static unsigned h_div(unsigned long long id, int m) { return (unsigned)(id % m); }

/* 중간 제곱법: id^2 을 10진 문자열로 만들고, 가운데 d자리(d = m-1 의 자릿수)를 취해 mod m */
static unsigned h_mid(unsigned long long id, int m) {
    unsigned long long sq = id * id;               /* id < 2^32 이면 오버플로 없음 */
    char buf[32]; int len = snprintf(buf, sizeof buf, "%llu", sq);
    int d = snprintf(NULL, 0, "%d", m - 1);        /* 가운데 취할 자릿수 */
    if (d > len) d = len;
    int start = (len - d) / 2;
    unsigned v = 0;
    for (int i = 0; i < d; i++) v = v * 10 + (buf[start + i] - '0');
    return v % m;
}

/* 폴딩법: id를 오른쪽부터 3자리씩 끊어 모두 더한 뒤 mod m */
static unsigned h_fold(unsigned long long id, int m) {
    unsigned long long sum = 0;
    while (id > 0) { sum += id % 1000; id /= 1000; }
    return (unsigned)(sum % m);
}

/* ---------- 해시 테이블 (버킷 m개 x 슬롯 s개, 선형 조사) ---------- */
typedef struct {
    int m, s, cap;
    int* slot;            /* 학생 인덱스, 비어 있으면 -1 */
} Table;

static void table_init(Table* t, int m, int s) {
    t->m = m; t->s = s; t->cap = m * s;
    t->slot = malloc(sizeof(int) * t->cap);
    for (int i = 0; i < t->cap; i++) t->slot[i] = -1;
}
static void table_free(Table* t) { free(t->slot); }

/* 삽입: 충돌 횟수와 탐사 길이를 반환 (모두 들어가지 못하면 -1) */
static int table_insert(Table* t, HashFn h, int idx, int* collisions) {
    int pos = (int)h(stu[idx].id, t->m) * t->s;    /* 시작 버킷의 첫 슬롯 */
    for (int probe = 1; probe <= t->cap; probe++) {
        if (t->slot[pos] == -1) { t->slot[pos] = idx; return probe; }
        (*collisions)++;                           /* 다른 키가 있는 슬롯을 만남 */
        pos = (pos + 1) % t->cap;                  /* 끝이면 처음으로 */
    }
    return -1;
}
static int table_search(const Table* t, HashFn h, unsigned long long id) {
    int pos = (int)h(id, t->m) * t->s;
    for (int probe = 0; probe < t->cap; probe++) {
        int v = t->slot[pos];
        if (v == -1) return -1;                    /* 빈 슬롯 -> 없음 */
        if (stu[v].id == id) return v;
        pos = (pos + 1) % t->cap;
    }
    return -1;
}

typedef struct { int collisions, maxprobe, failed; } Result;
static Result build(Table* t, HashFn h, int m, int s) {
    Result r = { 0, 0, 0 };
    table_init(t, m, s);
    for (int i = 0; i < n; i++) {
        int p = table_insert(t, h, i, &r.collisions);
        if (p < 0) r.failed++; else if (p > r.maxprobe) r.maxprobe = p;
    }
    return r;
}

/* ---------- 이진 탐색 ---------- */
static unsigned long long sorted_id[MAX_N];
static int sorted_idx[MAX_N];
static int cmp_idx(const void* a, const void* b) {
    unsigned long long x = stu[*(int*)a].id, y = stu[*(int*)b].id;
    return (x > y) - (x < y);
}
static int bsearch_id(unsigned long long key) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (sorted_id[mid] == key) return sorted_idx[mid];
        if (sorted_id[mid] < key) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

static double now_ns(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq;
    LARGE_INTEGER c;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1e9 / (double)freq.QuadPart;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e9 + ts.tv_nsec;
#endif
}

/* 버킷별 키 개수 분포 (해시 값 기준) */
static void print_distribution(const char* name, HashFn h, int m) {
    int* cnt = calloc(m, sizeof(int));
    for (int i = 0; i < n; i++) cnt[h(stu[i].id, m)]++;
    int maxc = 0, empty = 0;
    for (int b = 0; b < m; b++) { if (cnt[b] > maxc) maxc = cnt[b]; if (!cnt[b]) empty++; }
    printf("\n[%s] bucket key distribution (bucket:count, nonzero only)\n", name);
    int col = 0;
    for (int b = 0; b < m; b++) if (cnt[b]) {
        printf("%3d:%d  ", b, cnt[b]);
        if (++col % 10 == 0) printf("\n");
    }
    if (col % 10) printf("\n");
    printf("  empty buckets = %d, max keys in one bucket = %d\n", empty, maxc);
    printf("  histogram: ");
    for (int k = 0; k <= maxc; k++) {
        int c = 0; for (int b = 0; b < m; b++) if (cnt[b] == k) c++;
        printf("[%d keys: %d buckets] ", k, c);
    }
    printf("\n");
    free(cnt);
}

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : " dataset_id_ascending(100 sampled).csv";
    if (!load_csv(path)) { fprintf(stderr, "cannot read %s\n", path); return 1; }
    printf("Loaded %d students from %s\n", n, path);

    /* ===== Experiment 1 ===== */
    printf("\n[Experiment 1] Prime vs Non-Prime\n\n");
    printf("%-6s%-6s%-10s%s\n", "m", "s", "Capacity", "Collisions");
    printf("-----------------------------------\n");
    int cfg[2][2] = { {101, 2}, {100, 2} };
    for (int k = 0; k < 2; k++) {
        Table t; Result r = build(&t, h_div, cfg[k][0], cfg[k][1]);
        printf("%-6d%-6d%-10d%d%s\n", cfg[k][0], cfg[k][1], t.cap, r.collisions,
            r.failed ? "  (insert failed!)" : "");
        table_free(&t);
    }

    /* ===== Experiment 2 ===== */
    const int M = 101, S = 2;
    struct { const char* name; HashFn fn; } hf[3] = {
        {"Division", h_div}, {"Mid-Square", h_mid}, {"Folding", h_fold} };
    printf("\n[Experiment 2] Hash Functions (m=%d, s=%d, capacity=%d)\n\n", M, S, M * S);
    printf("%-13s%-12s%s\n", "Method", "Collisions", "Max Probe Length");
    printf("--------------------------------------------\n");
    for (int k = 0; k < 3; k++) {
        Table t; Result r = build(&t, hf[k].fn, M, S);
        printf("%-13s%-12d%d\n", hf[k].name, r.collisions, r.maxprobe);
        table_free(&t);
    }
    for (int k = 0; k < 3; k++) print_distribution(hf[k].name, hf[k].fn, M);

    /* ===== Experiment 3 ===== */
    Table t; build(&t, h_div, M, S);
    for (int i = 0; i < n; i++) sorted_idx[i] = i;
    qsort(sorted_idx, n, sizeof(int), cmp_idx);
    for (int i = 0; i < n; i++) sorted_id[i] = stu[sorted_idx[i]].id;

    srand((unsigned)time(NULL));
    unsigned long long key = stu[rand() % n].id;
    const long K = 1000000;
    volatile int sink = 0;
    volatile unsigned long long vkey = key;   /* 루프마다 키를 다시 읽게 해 컴파일러가 검색을 한 번만 하도록 최적화하는 것을 막음 */

    printf("\n[Experiment 3] Search Performance\n\n");
    int hi = table_search(&t, h_div, key);
    printf("Search key: %llu\n", key);
    if (hi >= 0) {
        printf("Name: %s | Gender: %s", stu[hi].name, stu[hi].gender);
        for (int i = 0; i < stu[hi].nscore; i++) printf(" | %s: %d", subj[i], stu[hi].score[i]);
        printf(" | Total: %d\n", stu[hi].total);
    }
    printf("Searches : %ld\n\n", K);

    double t0 = now_ns();
    for (long i = 0; i < K; i++) sink += table_search(&t, h_div, vkey);
    double hash_total = now_ns() - t0;

    t0 = now_ns();
    for (long i = 0; i < K; i++) sink += bsearch_id(vkey);
    double bin_total = now_ns() - t0;

    printf("%-15s%-18s%s\n", "Method", "Total Time", "Average Time");
    printf("------------------------------------------------\n");
    printf("%-15s%-12.3f ms   %.2f ns\n", "Hash Search", hash_total / 1e6, hash_total / K);
    printf("%-15s%-12.3f ms   %.2f ns\n", "Binary Search", bin_total / 1e6, bin_total / K);
    table_free(&t);
    return 0;
}
