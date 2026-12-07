/*
 * 보간 탐색(Interpolation Search)과 색인 검색(Indexed Search)의 성능 분석
 *  - 실행환경 : Windows 64bit (Visual Studio / MinGW-gcc 모두 컴파일 가능)
 *  - 탐색 기준 : 총점 = 국어 + 영어 + 수학
 *
 * [비교 횟수 측정 기준] (모든 알고리즘 공통)
 *  - "총점 값이 관여하는 비교" 1회를 비교 1회로 센다.
 *      예) key 와 a[i].total 의 비교, a[low].total 과 a[high].total 의 비교,
 *          key 와 색인표 최대 총점의 비교
 *  - 3-way 비교(작다/같다/크다)는 CMP() 매크로로 한 번에 수행하며 1회로 센다.
 *  - 반복문의 인덱스 비교(low <= high, i < n 등)는 세지 않는다.
 *  - 중복 총점 처리 : 키와 같은 원소를 하나 찾은 뒤 좌/우로 확장하여
 *    같은 총점의 학생을 모두 찾는다. 확장 시의 비교도 동일하게 센다.
 *
 * 컴파일 예)
 *   gcc -O2 -o search_analysis.exe search_analysis.c
 *   cl /O2 search_analysis.c
 * 실행 예)
 *   search_analysis.exe "dataset_id_ascending (1).csv"
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

/* ------------------------------------------------------------------ */
/* 실험 파라미터                                                        */
/* ------------------------------------------------------------------ */
#define NUM_SUCCESS_KEYS 40      /* 성공 검색 키 개수 (데이터에서 무작위 선택) */
#define MAX_FAIL_KEYS    40      /* 실패 검색 키 최대 개수                    */
#define REPEAT           2000    /* 키 하나당 반복 횟수                        */
#define BUILD_REPEAT     200     /* 색인표 생성 시간 측정 반복 횟수           */
#define RAND_SEED        20241   /* 재현성을 위한 고정 시드                   */

/* 색인표 크기 m : 시작값 5, 점차 증가 (자유롭게 수정 가능) */
static const int M_LIST[] = { 5, 10, 20, 50, 100, 150, 200, 300, 500, 1000, 2000 };
#define NUM_M ((int)(sizeof(M_LIST) / sizeof(M_LIST[0])))

/* ------------------------------------------------------------------ */
/* 자료구조                                                              */
/* ------------------------------------------------------------------ */
typedef struct {
    int  id;
    char name[32];
    char gender;
    int  korean, english, math;
    int  total;
} Student;

typedef struct {        /* 색인표 항목 */
    int maxKey;         /* 구간의 최대 총점   */
    int start;          /* 구간 시작 위치     */
    int end;            /* 구간 끝 위치(포함) */
} IndexEntry;

typedef struct {        /* 검색 결과 : 총점이 key 인 학생들의 범위 [first, last] */
    int first;
    int last;
    int count;          /* 0 이면 검색 실패 */
} Result;

/* 비교 횟수 카운터 */
static long long g_cmp = 0;
static long long g_cmpIndex = 0;   /* 색인표 탐색 비교 */
static long long g_cmpBlock = 0;   /* 구간 내부 탐색 비교 */
static long long g_cmpDup = 0;     /* (참고) 실험1 중 중복 확장에 쓰인 비교 */

/* 3-way 비교 (1회로 계산) : a<b -> -1, a==b -> 0, a>b -> 1 */
static int CMP(int a, int b, long long *counter)
{
    (*counter)++;
    return (a > b) - (a < b);
}

/* ------------------------------------------------------------------ */
/* 고해상도 타이머                                                       */
/* ------------------------------------------------------------------ */
static double now_us(void)
{
#ifdef _WIN32
    static LARGE_INTEGER freq = { 0 };
    LARGE_INTEGER t;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1e6 / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3;
#endif
}

/* ------------------------------------------------------------------ */
/* 1. 데이터 준비                                                        */
/* ------------------------------------------------------------------ */
static void trim_newline(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) s[--len] = '\0';
}

static Student *load_csv(const char *path, int *outN)
{
    FILE *fp = fopen(path, "r");
    char line[256];
    int cap = 1024, n = 0;
    Student *arr;

    if (!fp) { fprintf(stderr, "파일을 열 수 없습니다: %s\n", path); return NULL; }
    arr = (Student *)malloc(sizeof(Student) * cap);
    if (!arr) { fclose(fp); return NULL; }

    if (!fgets(line, sizeof(line), fp)) { fclose(fp); free(arr); return NULL; } /* 헤더 */

    while (fgets(line, sizeof(line), fp)) {
        Student s;
        char *tok;
        trim_newline(line);
        if (line[0] == '\0') continue;

        tok = strtok(line, ",");  if (!tok) continue; s.id = atoi(tok);
        tok = strtok(NULL, ",");  if (!tok) continue;
        strncpy(s.name, tok, sizeof(s.name) - 1); s.name[sizeof(s.name) - 1] = '\0';
        tok = strtok(NULL, ",");  if (!tok) continue; s.gender = tok[0];
        tok = strtok(NULL, ",");  if (!tok) continue; s.korean  = atoi(tok);
        tok = strtok(NULL, ",");  if (!tok) continue; s.english = atoi(tok);
        tok = strtok(NULL, ",");  if (!tok) continue; s.math    = atoi(tok);
        s.total = s.korean + s.english + s.math;

        if (n == cap) {
            Student *tmp;
            cap *= 2;
            tmp = (Student *)realloc(arr, sizeof(Student) * cap);
            if (!tmp) { free(arr); fclose(fp); return NULL; }
            arr = tmp;
        }
        arr[n++] = s;
    }
    fclose(fp);
    *outN = n;
    return arr;
}

/* 총점 오름차순, 총점이 같으면 ID 오름차순 */
static int cmp_student(const void *a, const void *b)
{
    const Student *x = (const Student *)a, *y = (const Student *)b;
    if (x->total != y->total) return (x->total > y->total) - (x->total < y->total);
    return (x->id > y->id) - (x->id < y->id);
}

/* ------------------------------------------------------------------ */
/* 중복 총점 확장 (두 탐색 공통) : pos 에서 좌우로 key 와 같은 원소를 모두 포함 */
/* ------------------------------------------------------------------ */
static Result expand_duplicates(const Student *a, int n, int pos, int key, long long *counter)
{
    Result r;
    int lo = pos, hi = pos;
    long long before = *counter;
    while (lo - 1 >= 0 && CMP(a[lo - 1].total, key, counter) == 0) lo--;
    while (hi + 1 < n  && CMP(a[hi + 1].total, key, counter) == 0) hi++;
    g_cmpDup += *counter - before;
    r.first = lo; r.last = hi; r.count = hi - lo + 1;
    return r;
}

static const Result NOT_FOUND = { -1, -1, 0 };

/* ------------------------------------------------------------------ */
/* 2-1. 이진 탐색                                                        */
/* ------------------------------------------------------------------ */
static Result binary_search(const Student *a, int n, int key)
{
    int low = 0, high = n - 1;
    while (low <= high) {
        int mid = low + (high - low) / 2;
        int c = CMP(a[mid].total, key, &g_cmp);
        if (c == 0) return expand_duplicates(a, n, mid, key, &g_cmp);
        if (c < 0) low = mid + 1;
        else       high = mid - 1;
    }
    return NOT_FOUND;
}

/* ------------------------------------------------------------------ */
/* 2-2. 보간 탐색                                                        */
/* ------------------------------------------------------------------ */
static Result interpolation_search(const Student *a, int n, int key)
{
    int low = 0, high = n - 1;
    while (low <= high) {
        int pos, c;
        /* key 가 [a[low], a[high]] 범위 밖이면 실패 */
        if (CMP(key, a[low].total, &g_cmp) < 0)  return NOT_FOUND;
        if (CMP(key, a[high].total, &g_cmp) > 0) return NOT_FOUND;

        /* 구간 내 값이 모두 같은 경우 (0 으로 나누기 방지) */
        if (CMP(a[high].total, a[low].total, &g_cmp) == 0) {
            if (CMP(a[low].total, key, &g_cmp) == 0)
                return expand_duplicates(a, n, low, key, &g_cmp);
            return NOT_FOUND;
        }

        pos = low + (int)((long long)(key - a[low].total) * (high - low)
                          / (a[high].total - a[low].total));

        c = CMP(a[pos].total, key, &g_cmp);
        if (c == 0) return expand_duplicates(a, n, pos, key, &g_cmp);
        if (c < 0) low = pos + 1;
        else       high = pos - 1;
    }
    return NOT_FOUND;
}

/* ------------------------------------------------------------------ */
/* 3. 색인 검색                                                          */
/* ------------------------------------------------------------------ */
/* 색인표 생성 : 데이터를 m 개의 연속 구간으로 분할 */
static int build_index(const Student *a, int n, int m, IndexEntry *idx)
{
    int i, blockSize = (n + m - 1) / m;    /* 올림 */
    int cnt = 0;
    for (i = 0; i < m; i++) {
        int s = i * blockSize;
        int e = s + blockSize - 1;
        if (s >= n) break;
        if (e >= n) e = n - 1;
        idx[cnt].start  = s;
        idx[cnt].end    = e;
        idx[cnt].maxKey = a[e].total;       /* 정렬되어 있으므로 마지막 원소가 최대 */
        cnt++;
    }
    return cnt;                              /* 실제 생성된 색인 항목 수 */
}

static Result indexed_search(const Student *a, int n, const IndexEntry *idx, int m, int key)
{
    int i, j, b = -1;
    Result r;

    /* (1) 색인표 순차 탐색 : key <= maxKey 인 첫 구간 */
    for (i = 0; i < m; i++) {
        if (CMP(key, idx[i].maxKey, &g_cmpIndex) <= 0) { b = i; break; }
    }
    if (b < 0) return NOT_FOUND;            /* 모든 구간의 최대값보다 큼 */

    /* (2) 구간 내부 순차 탐색
     *  이전 구간의 최대값 < key 이므로 key 의 첫 위치는 반드시 이 구간 안에 있다. */
    for (j = idx[b].start; j <= idx[b].end; j++) {
        int c = CMP(a[j].total, key, &g_cmpBlock);
        if (c == 0) break;                  /* 첫 위치 발견 */
        if (c > 0) return NOT_FOUND;        /* 정렬되어 있으므로 더 볼 필요 없음 */
    }
    if (j > idx[b].end) return NOT_FOUND;

    /* (3) 중복 총점 : 같은 총점이 다음 구간으로 이어질 수 있으므로 끝까지 순차 확인 */
    r.first = j;
    while (j + 1 < n && CMP(a[j + 1].total, key, &g_cmpBlock) == 0) j++;
    r.last  = j;
    r.count = r.last - r.first + 1;
    return r;
}

/* ------------------------------------------------------------------ */
/* 검색 키 준비                                                          */
/* ------------------------------------------------------------------ */
static int prepare_keys(const Student *a, int n, int *succ, int *fail, int *numFail)
{
    int i, k, nf = 0;
    int minT = a[0].total, maxT = a[n - 1].total;
    int *present = (int *)calloc((size_t)(maxT - minT + 1), sizeof(int));
    if (!present) return 0;

    for (i = 0; i < n; i++) present[a[i].total - minT] = 1;

    /* 성공 키 : 데이터에 존재하는 학생의 총점을 무작위 선택 */
    {   /* 플랫폼(RAND_MAX)과 무관하게 같은 키가 나오도록 자체 LCG 사용 */
        unsigned int seed = RAND_SEED;
        for (i = 0; i < NUM_SUCCESS_KEYS; i++) {
            seed = seed * 1103515245u + 12345u;
            succ[i] = a[(seed >> 8) % (unsigned int)n].total;
        }
    }

    /* 실패 키 1 : 범위 안에 있지만 데이터에 없는 총점 */
    for (k = minT; k <= maxT && nf < MAX_FAIL_KEYS; k++)
        if (!present[k - minT]) fail[nf++] = k;

    /* 실패 키 2 : 범위 밖의 총점 (최솟값보다 작음 / 최댓값보다 큼) */
    {
        int outside[] = { minT - 1, minT - 3, -10, maxT + 1, maxT + 3, 999 };
        int cnt = (int)(sizeof(outside) / sizeof(outside[0]));
        for (i = 0; i < cnt && nf < MAX_FAIL_KEYS; i++) fail[nf++] = outside[i];
    }
    *numFail = nf;
    free(present);
    return 1;
}

/* ------------------------------------------------------------------ */
/* 측정 도우미                                                           */
/* ------------------------------------------------------------------ */
typedef Result (*SearchFn)(const Student *, int, int);

typedef struct { double avgCmp, avgDupCmp, avgTimeUs; long long searches; } Stat;

static volatile int g_sink = 0;   /* 컴파일러 최적화로 탐색이 제거되는 것 방지 */

static Stat measure(SearchFn fn, const Student *a, int n, const int *keys, int nk)
{
    Stat st;
    int i, r;
    double totalTime = 0.0;
    long long cmpSum = 0;

    g_cmpDup = 0;
    for (i = 0; i < nk; i++) {
        double t0, t1;
        g_cmp = 0;
        t0 = now_us();
        for (r = 0; r < REPEAT; r++) {
            Result res = fn(a, n, keys[i]);
            g_sink += res.count;
        }
        t1 = now_us();
        totalTime += (t1 - t0);
        cmpSum += g_cmp;
    }
    st.searches  = (long long)nk * REPEAT;
    st.avgCmp    = (double)cmpSum / st.searches;
    st.avgDupCmp = (double)g_cmpDup / st.searches;
    st.avgTimeUs = totalTime / st.searches;
    return st;
}

typedef struct {
    int    m, realM;
    double avgIdxCmp, avgBlkCmp, avgCmp, avgTimeUs, buildTimeUs;
} IndexStat;

static IndexStat measure_index(const Student *a, int n, int m, IndexEntry *idx,
                               const int *keys, int nk)
{
    IndexStat st;
    int i, r, realM = 0;
    double t0, t1, totalTime = 0.0;
    long long searches = (long long)nk * REPEAT;

    /* 색인표 생성 비용 (검색 비용과 분리 측정) */
    t0 = now_us();
    for (r = 0; r < BUILD_REPEAT; r++) realM = build_index(a, n, m, idx);
    t1 = now_us();
    st.buildTimeUs = (t1 - t0) / BUILD_REPEAT;

    /* 검색 비용 */
    g_cmpIndex = g_cmpBlock = 0;
    for (i = 0; i < nk; i++) {
        t0 = now_us();
        for (r = 0; r < REPEAT; r++) {
            Result res = indexed_search(a, n, idx, realM, keys[i]);
            g_sink += res.count;
        }
        t1 = now_us();
        totalTime += (t1 - t0);
    }
    st.m          = m;
    st.realM      = realM;
    st.avgIdxCmp  = (double)g_cmpIndex / searches;
    st.avgBlkCmp  = (double)g_cmpBlock / searches;
    st.avgCmp     = st.avgIdxCmp + st.avgBlkCmp;
    st.avgTimeUs  = totalTime / searches;
    return st;
}

/* 세 탐색 결과가 모두 같은지 확인 (정확성 검증) */
static int verify(const Student *a, int n, IndexEntry *idx, const int *keys, int nk)
{
    int i, ok = 1, realM = build_index(a, n, 100, idx);
    for (i = 0; i < nk; i++) {
        Result b = binary_search(a, n, keys[i]);
        Result p = interpolation_search(a, n, keys[i]);
        Result x = indexed_search(a, n, idx, realM, keys[i]);
        if (b.count != p.count || b.count != x.count ||
            (b.count > 0 && (b.first != p.first || b.first != x.first ||
                             b.last  != p.last  || b.last  != x.last))) {
            printf("  [불일치] key=%d  binary=%d interp=%d index=%d\n",
                   keys[i], b.count, p.count, x.count);
            ok = 0;
        }
    }
    return ok;
}

/* ------------------------------------------------------------------ */
/* main                                                                 */
/* ------------------------------------------------------------------ */
int main(int argc, char *argv[])
{
    const char *path = (argc > 1) ? argv[1] : "dataset_id_ascending (1).csv";
    int n = 0, i, numFail = 0;
    int succKeys[NUM_SUCCESS_KEYS], failKeys[MAX_FAIL_KEYS];
    int allKeys[NUM_SUCCESS_KEYS + MAX_FAIL_KEYS], numAll;
    Student *a;
    IndexEntry *idx;
    Stat bS, bF, bA, pS, pF, pA;
    IndexStat is[NUM_M];
    int best = 0, bestTime = 0;

#ifdef _WIN32
    SetConsoleOutputCP(65001);   /* 한글 출력 (소스는 UTF-8 로 저장) */
#endif

    /* ---------- 1. 데이터 준비 ---------- */
    a = load_csv(path, &n);
    if (!a || n == 0) { fprintf(stderr, "데이터를 읽지 못했습니다.\n"); return 1; }
    qsort(a, (size_t)n, sizeof(Student), cmp_student);

    idx = (IndexEntry *)malloc(sizeof(IndexEntry) * M_LIST[NUM_M - 1]);
    if (!idx) { free(a); return 1; }

    if (!prepare_keys(a, n, succKeys, failKeys, &numFail)) { free(a); free(idx); return 1; }
    numAll = 0;
    for (i = 0; i < NUM_SUCCESS_KEYS; i++) allKeys[numAll++] = succKeys[i];
    for (i = 0; i < numFail; i++)          allKeys[numAll++] = failKeys[i];

    printf("Students : %d   Total range : %d ~ %d\n", n, a[0].total, a[n - 1].total);
    printf("Keys     : success %d, fail %d (repeat %d times per key)\n",
           NUM_SUCCESS_KEYS, numFail, REPEAT);
    printf("Fail keys:");
    for (i = 0; i < numFail; i++) printf(" %d", failKeys[i]);
    printf("\nVerify   : %s\n", verify(a, n, idx, allKeys, numAll) ? "OK (all methods agree)" : "MISMATCH");

    /* 중복 처리 예시 출력 */
    {
        Result r = binary_search(a, n, succKeys[0]);
        printf("Example  : total=%d -> %d students found (pos %d ~ %d), e.g.",
               succKeys[0], r.count, r.first, r.last);
        for (i = r.first; i <= r.last && i < r.first + 3; i++)
            printf(" %d %s(%d+%d+%d)", a[i].id, a[i].name, a[i].korean, a[i].english, a[i].math);
        printf(" ...\n\n");
    }

    /* ---------- 2. 이진 탐색 vs 보간 탐색 ---------- */
    bS = measure(binary_search,        a, n, succKeys, NUM_SUCCESS_KEYS);
    bF = measure(binary_search,        a, n, failKeys, numFail);
    bA = measure(binary_search,        a, n, allKeys,  numAll);
    pS = measure(interpolation_search, a, n, succKeys, NUM_SUCCESS_KEYS);
    pF = measure(interpolation_search, a, n, failKeys, numFail);
    pA = measure(interpolation_search, a, n, allKeys,  numAll);

    printf("[Experiment 1]  (all keys: success + fail, time in microseconds)\n");
    printf("Method                 Avg.Comparisons    Avg.Time(us)\n");
    printf("--------------------------------------------------------\n");
    printf("%-22s %15.2f %15.4f\n", "Binary Search",        bA.avgCmp, bA.avgTimeUs);
    printf("%-22s %15.2f %15.4f\n", "Interpolation Search", pA.avgCmp, pA.avgTimeUs);

    printf("\n  (detail)               Success Cmp (probe+dup)  Success Time   Fail Cmp   Fail Time\n");
    printf("  %-22s %8.2f (%6.2f+%6.2f) %12.4f %10.2f %11.4f\n", "Binary Search",
           bS.avgCmp, bS.avgCmp - bS.avgDupCmp, bS.avgDupCmp, bS.avgTimeUs, bF.avgCmp, bF.avgTimeUs);
    printf("  %-22s %8.2f (%6.2f+%6.2f) %12.4f %10.2f %11.4f\n", "Interpolation Search",
           pS.avgCmp, pS.avgCmp - pS.avgDupCmp, pS.avgDupCmp, pS.avgTimeUs, pF.avgCmp, pF.avgTimeUs);

    /* ---------- 3. 색인 검색 ---------- */
    for (i = 0; i < NUM_M; i++) {
        is[i] = measure_index(a, n, M_LIST[i], idx, allKeys, numAll);
        if (is[i].avgCmp    < is[best].avgCmp)        best = i;
        if (is[i].avgTimeUs < is[bestTime].avgTimeUs) bestTime = i;
    }

    printf("\n[Experiment 2]  (same keys for every m, time in microseconds)\n");
    printf("Index Size (m)   Avg.Comparisons    Avg.Time(us)\n");
    printf("--------------------------------------------------------\n");
    for (i = 0; i < NUM_M; i++)
        printf("%-14d %17.2f %15.4f\n", is[i].m, is[i].avgCmp, is[i].avgTimeUs);

    printf("\n  (detail)  m   real m   Index Cmp   Block Cmp   Build Time(us)\n");
    for (i = 0; i < NUM_M; i++)
        printf("  %10d %8d %11.2f %11.2f %16.4f\n", is[i].m, is[i].realM,
               is[i].avgIdxCmp, is[i].avgBlkCmp, is[i].buildTimeUs);

    printf("\nBest Index Size : %d  (by avg. comparisons)\n", is[best].m);
    printf("Best Index Size : %d  (by avg. time)\n", is[bestTime].m);

    free(idx);
    free(a);
    return (g_sink == -1);   /* g_sink 사용 */
}
