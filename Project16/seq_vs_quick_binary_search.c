/*
 * 순차 탐색 vs 퀵 정렬(median-of-three) + 이진 탐색 성능 비교
 *
 * 빌드 (Visual Studio 개발자 명령 프롬프트):  cl /utf-8 /O2 search_compare.c
 * 빌드 (MinGW gcc)                          :  gcc -O2 -o search_compare search_compare.c
 * 실행:  search_compare [CSV경로] [검색할이름] [난수시드]
 *        - CSV경로 생략 시 students.csv
 *        - 검색할이름 생략 시 프로그램이 데이터에서 '있는 이름'과 '없는 이름'을 임의로 골라 시연
 *        - 이름 비교는 영문 대소문자를 구분하지 않음 (liam == Liam)
 *
 * CSV 열 순서: ID, NAME, GENDER, KOREAN, ENGLISH, MATH  (첫 줄이 헤더여도 자동으로 건너뜀)
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define K_MAX      10000          /* 검색 횟수 K의 최댓값 */
#define LINE_LEN   1024
#define MISS_RATE  20             /* 존재하지 않는 이름의 비율(%) */

/* 난수 시드 설정
 *   0        : 실행할 때마다 임의의 시드를 사용 (기본값). 사용된 시드는 결과창에 출력됨
 *   0이 아님 : 그 값으로 고정 -> 같은 검색 목록, 같은 결과 재현
 *   예) 결과창에 "Seed : 1734567890"이 나왔다면 아래를  #define FIXED_SEED 1734567890u  로 바꾸면 됨
 */
#define FIXED_SEED 0u

typedef struct {
    char id[32];
    char name[64];
    char gender[16];
    int  korean, english, math, total;
    int  idx;                     /* 원본 배열에서의 위치 (결과 일치 검증용) */
} Student;

/* ------------------------------------------------------------------
 * 비교 횟수 카운터: 이름 비교는 반드시 name_cmp()를 통해서만 수행한다.
 * (strcmp 호출 1회 = 비교 1회)
 * ------------------------------------------------------------------ */
static long long g_cmp = 0;

/* 영문 대소문자를 무시하는 문자열 비교 (정렬/탐색 모두 같은 기준 사용) */
static int raw_cmp(const char *a, const char *b)
{
    while (*a && *b) {
        int ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

/* 비교 횟수를 세는 비교 함수: 호출 1회 = 비교 1회 */
static int name_cmp(const char *a, const char *b)
{
    g_cmp++;
    return raw_cmp(a, b);
}

/* ------------------------------------------------------------------
 * 1. CSV 읽기
 * ------------------------------------------------------------------ */
static char *trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = '\0';
    return s;
}

static int is_number(const char *s)
{
    if (*s == '\0') return 0;
    if (*s == '-' || *s == '+') s++;
    if (*s == '\0') return 0;
    while (*s) {
        if (*s < '0' || *s > '9') return 0;
        s++;
    }
    return 1;
}

static void copy_str(char *dst, size_t size, const char *src)
{
    size_t len = strlen(src);
    if (len >= size) len = size - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/* 한 줄 파싱. 성공하면 1, 헤더/잘못된 줄이면 0 */
static int parse_line(char *line, Student *s)
{
    char *f[6];
    char *p = line;
    int n = 0, i;

    f[n++] = p;
    while (*p && n < 6) {
        if (*p == ',') {
            *p = '\0';
            f[n++] = p + 1;
        }
        p++;
    }
    if (n < 6) return 0;
    for (i = 0; i < 6; i++) f[i] = trim(f[i]);
    if (!is_number(f[3]) || !is_number(f[4]) || !is_number(f[5])) return 0;

    copy_str(s->id,     sizeof(s->id),     f[0]);
    copy_str(s->name,   sizeof(s->name),   f[1]);
    copy_str(s->gender, sizeof(s->gender), f[2]);
    s->korean  = atoi(f[3]);
    s->english = atoi(f[4]);
    s->math    = atoi(f[5]);
    s->total   = s->korean + s->english + s->math;
    return 1;
}

static Student *read_csv(const char *path, int *out_n)
{
    FILE *fp = fopen(path, "r");
    char line[LINE_LEN];
    Student *arr;
    int n = 0, cap = 1024, skipped = 0;

    if (!fp) {
        printf("Cannot open CSV file: %s\n", path);
        return NULL;
    }
    arr = (Student *)malloc(sizeof(Student) * cap);
    if (!arr) { fclose(fp); return NULL; }

    while (fgets(line, sizeof(line), fp)) {
        char *p = line;
        /* UTF-8 BOM 제거 */
        if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
        if (*trim(p) == '\0') continue;

        if (n == cap) {
            Student *tmp;
            cap *= 2;
            tmp = (Student *)realloc(arr, sizeof(Student) * cap);
            if (!tmp) { free(arr); fclose(fp); return NULL; }
            arr = tmp;
        }
        if (parse_line(p, &arr[n])) {
            arr[n].idx = n;
            n++;
        } else {
            skipped++;            /* 헤더 또는 형식 오류 줄 */
        }
    }
    fclose(fp);
    printf("Loaded %d students (skipped %d line(s): header/invalid)\n", n, skipped);
    *out_n = n;
    return arr;
}

/* ------------------------------------------------------------------
 * 2-[1] 순차 탐색: 동명이인을 모두 찾기 위해 끝까지 훑는다.
 *   out[]에 일치한 학생의 원본 인덱스를 담고, 개수를 반환한다.
 * ------------------------------------------------------------------ */
static int seq_search(const Student *arr, int n, const char *key, int *out)
{
    int i, cnt = 0;
    for (i = 0; i < n; i++) {
        if (name_cmp(arr[i].name, key) == 0) out[cnt++] = i;
    }
    return cnt;
}

/* ------------------------------------------------------------------
 * 2-[2] 퀵 정렬 (median-of-three, Hoare 방식) + 이진 탐색
 *   - 동명이인이 많아도 느려지지 않도록 같은 값에서 멈추는 Hoare 분할 사용
 *   - 작은 구간만 재귀, 큰 구간은 반복 -> 재귀 깊이 O(log n) (윈도우 스택 안전)
 * ------------------------------------------------------------------ */
static void swap_ptr(Student **a, Student **b)
{
    Student *t = *a; *a = *b; *b = t;
}

static void quick_sort(Student **a, int lo, int hi)
{
    while (lo < hi) {
        int mid, i, j;
        Student *pivot;

        if (hi - lo == 1) {                         /* 원소 2개 */
            if (name_cmp(a[hi]->name, a[lo]->name) < 0) swap_ptr(&a[lo], &a[hi]);
            return;
        }

        /* median-of-three: a[lo], a[mid], a[hi]를 정렬해 중앙값을 a[mid]에 둔다 */
        mid = lo + (hi - lo) / 2;
        if (name_cmp(a[mid]->name, a[lo]->name) < 0) swap_ptr(&a[mid], &a[lo]);
        if (name_cmp(a[hi]->name,  a[lo]->name) < 0) swap_ptr(&a[hi],  &a[lo]);
        if (name_cmp(a[hi]->name,  a[mid]->name) < 0) swap_ptr(&a[hi], &a[mid]);
        if (hi - lo == 2) return;                   /* 3개면 이미 정렬 완료 */

        pivot = a[mid];
        i = lo;
        j = hi;
        while (i <= j) {
            while (name_cmp(a[i]->name, pivot->name) < 0) i++;
            while (name_cmp(pivot->name, a[j]->name) < 0) j--;
            if (i <= j) {
                swap_ptr(&a[i], &a[j]);
                i++;
                j--;
            }
        }
        /* 구간: [lo..j], [i..hi] -> 작은 쪽 재귀, 큰 쪽 반복 */
        if (j - lo < hi - i) {
            quick_sort(a, lo, j);
            lo = i;
        } else {
            quick_sort(a, i, hi);
            hi = j;
        }
    }
}

/* 이진 탐색으로 하나를 찾고, 좌우로 같은 이름을 확장해 모두 수집 */
static int bin_search(Student **sorted, int n, const char *key, int *out)
{
    int lo = 0, hi = n - 1, pos = -1, i, cnt = 0;

    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        int c = name_cmp(key, sorted[mid]->name);
        if (c == 0)      { pos = mid; break; }
        else if (c < 0)  hi = mid - 1;
        else             lo = mid + 1;
    }
    if (pos < 0) return 0;

    out[cnt++] = sorted[pos]->idx;
    for (i = pos - 1; i >= 0; i--) {
        if (name_cmp(key, sorted[i]->name) != 0) break;
        out[cnt++] = sorted[i]->idx;
    }
    for (i = pos + 1; i < n; i++) {
        if (name_cmp(key, sorted[i]->name) != 0) break;
        out[cnt++] = sorted[i]->idx;
    }
    return cnt;
}

/* ------------------------------------------------------------------
 * 보조 함수
 * ------------------------------------------------------------------ */
static int cmp_int(const void *x, const void *y)
{
    return *(const int *)x - *(const int *)y;
}

static void print_result(const Student *arr, int *idx, int cnt, const char *key)
{
    int i;
    if (cnt == 0) {
        printf("Search Result\nName    : %s\n(not found)\n\n", key);
        return;
    }
    qsort(idx, cnt, sizeof(int), cmp_int);          /* 원본 순서로 출력 (비교 횟수와 무관) */
    for (i = 0; i < cnt; i++) {
        const Student *s = &arr[idx[i]];
        printf("Search Result\n");
        printf("ID      : %s\n", s->id);
        printf("Name    : %s\n", s->name);
        printf("Korean  : %d\n", s->korean);
        printf("English : %d\n", s->english);
        printf("Math    : %d\n", s->math);
        printf("Total   : %d\n\n", s->total);
    }
}

static long long idx_sum(const int *idx, int cnt)
{
    long long s = 0;
    int i;
    for (i = 0; i < cnt; i++) s += idx[i];
    return s;
}

/* 이식성 있는 난수 (MSVC rand()는 최대 32767이라 12만 명 선택에 부족) */
static unsigned int g_rng = 1u;
static unsigned int next_rand(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

static void init_seed(unsigned int seed)
{
    int i;
    g_rng = (seed != 0u) ? seed : 1u;
    for (i = 0; i < 20; i++) next_rand();           /* 작은 시드의 초반 편향 제거 */
}

/* 정렬된 배열에 이름이 있는지 확인 (비교 횟수에 포함하지 않는 준비용 함수) */
static int exists_sorted(Student **sorted, int n, const char *key)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        int c = raw_cmp(key, sorted[mid]->name);
        if (c == 0) return 1;
        if (c < 0) hi = mid - 1; else lo = mid + 1;
    }
    return 0;
}

/* 데이터에 없는 영문 이름을 임의로 생성 (예: Qzvbk) */
static void make_missing_name(Student **sorted, int n, char *out)
{
    do {
        int len = 4 + (int)(next_rand() % 5), i;
        out[0] = (char)('A' + next_rand() % 26);
        for (i = 1; i < len; i++) out[i] = (char)('a' + next_rand() % 26);
        out[len] = '\0';
    } while (exists_sorted(sorted, n, out));
}

static char g_queries[K_MAX][64];                   /* 검색 이름 목록 (두 방법이 공유) */

static const int g_checkpoints[] = {
    1, 2, 5, 10, 15, 20, 25, 30, 40, 50, 70, 100, 200, 500, 1000, 2000, 5000, 10000
};

/* ------------------------------------------------------------------
 * main
 * ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    const char *path = (argc >= 2) ? argv[1] : "dataset_id_ascending (1).csv";
    Student *arr, **sorted;
    int *res_seq, *res_bin;
    int n = 0, i, k, cnt_s, cnt_b, cp = 0;
    int ncp = (int)(sizeof(g_checkpoints) / sizeof(g_checkpoints[0]));
    long long sort_cmp, seq_total = 0, bin_total, search_cmp_bin = 0;
    int crossover = -1, mismatch = 0;
    clock_t t0;
    unsigned int seed;
    const char *seed_src;

    /* 시드 결정 순서: 명령 인수 > FIXED_SEED > 임의(현재 시각) */
    if (argc >= 4) {
        seed = (unsigned int)strtoul(argv[3], NULL, 10);
        seed_src = "command-line argument";
    } else if (FIXED_SEED != 0u) {
        seed = FIXED_SEED;
        seed_src = "FIXED_SEED in source code";
    } else {
        seed = (unsigned int)time(NULL) * 2654435761u;
        seed_src = "random (current time)";
    }
    if (seed == 0u) seed = 1u;
    init_seed(seed);
    printf("Seed : %u  (%s)\n", seed, seed_src);

    arr = read_csv(path, &n);
    if (!arr || n == 0) {
        printf("No data loaded.\n");
        return 1;
    }

    sorted  = (Student **)malloc(sizeof(Student *) * n);
    res_seq = (int *)malloc(sizeof(int) * n);
    res_bin = (int *)malloc(sizeof(int) * n);
    if (!sorted || !res_seq || !res_bin) { printf("Out of memory\n"); return 1; }

    /* ---- 원본의 복사본(포인터 배열)을 퀵 정렬: 비용은 한 번만 측정 ---- */
    for (i = 0; i < n; i++) sorted[i] = &arr[i];
    g_cmp = 0;
    t0 = clock();
    quick_sort(sorted, 0, n - 1);
    sort_cmp = g_cmp;
    printf("Quick sort (median-of-three): %lld comparisons, %.3f sec\n",
           sort_cmp, (double)(clock() - t0) / CLOCKS_PER_SEC);

    for (i = 1; i < n; i++) {                       /* 정렬 검증 (카운트 제외) */
        if (raw_cmp(sorted[i - 1]->name, sorted[i]->name) > 0) {
            printf("ERROR: sorted order is invalid.\n");
            return 1;
        }
    }

    /* ---- 이름으로 검색하여 성적 출력 (인자가 없으면 임의로 선택) ---- */
    {
        char demo_name[2][64];
        int d, ndemo;

        if (argc >= 3) {
            copy_str(demo_name[0], sizeof(demo_name[0]), argv[2]);
            ndemo = 1;
        } else {
            copy_str(demo_name[0], sizeof(demo_name[0]), arr[next_rand() % (unsigned int)n].name);
            make_missing_name(sorted, n, demo_name[1]);
            ndemo = 2;
        }
        for (d = 0; d < ndemo; d++) {
            printf("\n=== Demo search %d%s: \"%s\" ===\n", d + 1,
                   (argc >= 3) ? "" : (d == 0 ? " (random existing name)" : " (random missing name)"),
                   demo_name[d]);
            g_cmp = 0;
            cnt_s = seq_search(arr, n, demo_name[d], res_seq);
            printf("[Sequential]   %d match(es), %lld comparisons\n", cnt_s, g_cmp);
            g_cmp = 0;
            cnt_b = bin_search(sorted, n, demo_name[d], res_bin);
            printf("[Quick+Binary] %d match(es), %lld comparisons (search only)\n\n", cnt_b, g_cmp);
            if (cnt_s != cnt_b || idx_sum(res_seq, cnt_s) != idx_sum(res_bin, cnt_b))
                printf("WARNING: the two methods returned different results!\n\n");
            print_result(arr, res_seq, cnt_s, demo_name[d]);
        }
    }

    /* ---- 검색 목록 생성: 존재하는 이름 + 존재하지 않는 이름 (고정 시드) ---- */
    for (k = 0; k < K_MAX; k++) {
        if ((int)(next_rand() % 100) < MISS_RATE)
            make_missing_name(sorted, n, g_queries[k]);
        else
            copy_str(g_queries[k], sizeof(g_queries[k]), arr[next_rand() % (unsigned int)n].name);
    }

    /* ---- K를 1부터 K_MAX까지 누적하며 측정 (목록은 앞에 새 검색을 덧붙이는 방식) ---- */
    printf("Comparison Results (n = %d, sort cost = %lld, seed = %u)\n\n", n, sort_cmp, seed);
    printf("%-8s %-18s %-18s %s\n", "K", "Sequential", "Quick + Binary", "Better");
    printf("-------------------------------------------------------------\n");

    bin_total = sort_cmp;                           /* 정렬 비용은 한 번만 포함 */
    for (k = 1; k <= K_MAX; k++) {
        g_cmp = 0;
        cnt_s = seq_search(arr, n, g_queries[k - 1], res_seq);
        seq_total += g_cmp;

        g_cmp = 0;
        cnt_b = bin_search(sorted, n, g_queries[k - 1], res_bin);
        bin_total += g_cmp;
        search_cmp_bin += g_cmp;

        if (cnt_s != cnt_b || idx_sum(res_seq, cnt_s) != idx_sum(res_bin, cnt_b)) mismatch++;

        /* 이진 탐색이 처음으로(그리고 그 이후 계속) 유리해지는 K */
        if (bin_total < seq_total) { if (crossover < 0) crossover = k; }
        else crossover = -1;

        if (cp < ncp && k == g_checkpoints[cp]) {
            printf("%-8d %-18lld %-18lld %s\n", k, seq_total, bin_total,
                   (bin_total < seq_total) ? "Quick+Binary" :
                   (bin_total > seq_total) ? "Sequential" : "Tie");
            cp++;
        }
    }

    printf("\n");
    if (crossover > 0)
        printf("Quick+Binary becomes cheaper from K = %d\n", crossover);
    else
        printf("Quick+Binary never became cheaper up to K = %d\n", K_MAX);
    printf("Result mismatches between the two methods: %d\n", mismatch);
    printf("Seed used: %u  (set FIXED_SEED to this value to reproduce)\n", seed);

    free(arr);
    free(sorted);
    free(res_seq);
    free(res_bin);
    return 0;
}
