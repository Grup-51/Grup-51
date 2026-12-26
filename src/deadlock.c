/*
 * deadlock.c
 * Bekleme grafı (wait-for graph), kilitlenme tespiti, kurtarma ve izleme.
 *
 * Yöntem (slayt 7.34-7.38 ve 7.43):
 *   1. Her iş parçacığı beklemeye başlarken istek kenarı, kilit alınca atama
 *      kenarı kaydeder.
 *   2. Ayrı bir izleme iş parçacığı her 100 ms'de bir bu kayıtlardan bekleme
 *      grafını kurar.
 *   3. Slayt 7.37-7.38'deki Tamamlanmış[] döngüsüyle hiçbir zaman uyanamayacak
 *      iş parçacıkları bulunur. Döngünün biçimi laboratuvardaki GfGBankers.java
 *      isSafe() fonksiyonuna benzer.
 *   4. Döngüsel bekleme bulunur, kullanıcıya gösterilir ve bir kurban seçilir.
 *
 * Grafa ait bütün veriler tek bir graph_mutex ile korunur (bkz. system.h).
 */
#include <pthread.h>
#include <stdio.h>

#include "deadlock.h"
#include "system.h"
#include "common/utils.h"

#define CHECK_MS      100   /* kilitlenme kontrolünün aralığı                  */
#define REPORT_CHECKS 50    /* kaç kontrolde bir izleme satırı yazılır (5 sn)  */
#define MIN_WAIT_MS   50    /* bundan kısa beklemeler kilitlenme sayılmaz      */
#define TEXT_LEN      1300  /* 64 iş parçacıklı bir döngü bile sığar           */

/* Bekleme grafının bütün verilerini korur; her zaman en son alınan kilittir */
static pthread_mutex_t graph_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Aynı kilitlenme her kontrolde yeniden sayılmasın diye tutulan bayraklar.
   recovering: kurban seçildi, geri alınması bekleniyor.
   reported  : kurtarılamayan (kilitle ilgili olmayan) kilitlenme bildirildi. */
static int recovering = 0;
static int reported = 0;

/* Bekleme grafı: graph[i][j] == 1 ise i, j'yi bekliyor. Yalnızca izleme iş
   parçacığı kullanır; static olması yığında (stack) yer kaplamaması içindir. */
static int graph[MAX_THREADS][MAX_THREADS];

/* ------------------------------------------------------------------------- */
/* Kenar işlemleri: üretici ve tüketiciler tarafından çağrılır               */
/* ------------------------------------------------------------------------- */

/*
 * end_wait: Beklemeyi bitirir ve geçen süreyi bloke süresine ekler.
 * graph_mutex tutulurken çağrılır.
 */
static void end_wait(int w)
{
    Worker *worker = &sys.workers[w];

    worker->blocked_ms += now_ms() - worker->wait_start;
    worker->wait_type = WAIT_NONE;
    worker->wait_buffer = NONE;
}

/*
 * request_edge: w iş parçacığı beklemeye başlıyor (istek kenarı).
 * İstenen kilit başkasındaysa bu bir kaynak çekişmesidir; sayılır ve loglanır.
 */
void request_edge(int w, int type, int b)
{
    Worker *worker = &sys.workers[w];
    int owner = NONE;

    pthread_mutex_lock(&graph_mutex);       /* graf verisi değişecek */
    worker->wait_type = type;
    worker->wait_buffer = b;
    worker->wait_start = now_ms();
    if (type == WAIT_LOCK) {
        owner = sys.buffers[b].owner;
        if (owner != NONE)
            sys.buffers[b].contention++;    /* kilit dolu: kaynak çekişmesi */
    }
    pthread_mutex_unlock(&graph_mutex);     /* log yazmadan önce bırak */

    if (owner != NONE)
        log_line("%s bekliyor: %s kilidi %s iş parçacığında", worker->name,
                 sys.buffers[b].name, sys.workers[owner].name);
}

/*
 * clear_request: Bekleme, bir kilit alınmadan bitti (istek kenarını sil).
 */
void clear_request(int w)
{
    pthread_mutex_lock(&graph_mutex);       /* graf verisi değişecek */
    end_wait(w);
    pthread_mutex_unlock(&graph_mutex);     /* diğerleri de grafı güncelleyebilsin */
}

/*
 * assign_edge: w, b'nin kilidini aldı. İstek kenarı atama kenarına dönüşür.
 */
void assign_edge(int w, int b)
{
    pthread_mutex_lock(&graph_mutex);       /* graf verisi değişecek */
    end_wait(w);
    sys.buffers[b].owner = w;
    sys.workers[w].victim = 0;              /* kilidi aldı, artık kurban değil */
    pthread_mutex_unlock(&graph_mutex);     /* diğerleri de grafı güncelleyebilsin */
}

/*
 * release_edge: b'nin kilidi bırakılıyor (atama kenarını sil).
 */
void release_edge(int b)
{
    pthread_mutex_lock(&graph_mutex);       /* graf verisi değişecek */
    sys.buffers[b].owner = NONE;
    pthread_mutex_unlock(&graph_mutex);     /* diğerleri de grafı güncelleyebilsin */
}

/*
 * rollback_if_victim: w kurban seçildiyse isteğini geri alır (slayt 7.43).
 * Geri alındıysa 1 döndürür; çağıran bundan sonra elindeki kilidi bırakır.
 */
int rollback_if_victim(int w)
{
    int victim;

    pthread_mutex_lock(&graph_mutex);       /* victim ve recovering okunacak */
    victim = sys.workers[w].victim;
    if (victim) {
        end_wait(w);
        sys.workers[w].victim = 0;
        sys.workers[w].rollbacks++;         /* açlığı önlemek için sayılır */
        recovering = 0;                     /* bu kilitlenme çözüldü       */
    }
    pthread_mutex_unlock(&graph_mutex);     /* log yazmadan önce bırak */

    if (victim)
        log_line("KURTARMA: %s geri alındı", sys.workers[w].name);
    return victim;
}

/* ------------------------------------------------------------------------- */
/* Tespit algoritması: hepsi graph_mutex tutulurken çalışır                  */
/* ------------------------------------------------------------------------- */

/*
 * build_graph: Kayıtlı kenarlardan bekleme grafını kurar (slayt 7.35).
 *   Kilit bekleyen    -> kilidin sahibini bekler.
 *   Boş yer bekleyen  -> o tamponu tüketen herkesi bekler (biri yeter).
 *   Veri bekleyen     -> o tampona üreten herkesi bekler (biri yeter).
 */
static void build_graph(void)
{
    int i, j, b;

    for (i = 0; i < sys.worker_count; i++) {
        b = sys.workers[i].wait_buffer;
        for (j = 0; j < sys.worker_count; j++) {
            graph[i][j] = 0;
            if (sys.workers[i].wait_type == WAIT_LOCK)
                graph[i][j] = (sys.buffers[b].owner == j);
            else if (sys.workers[i].wait_type == WAIT_EMPTY)
                graph[i][j] = (sys.workers[j].input == b);
            else if (sys.workers[i].wait_type == WAIT_FULL)
                graph[i][j] = (sys.workers[j].output == b);
        }
    }
}

/*
 * can_continue: i iş parçacığı kimseye ihtiyaç duymadan ilerleyebilir mi?
 */
static int can_continue(int i, double now)
{
    Worker *worker = &sys.workers[i];

    if (worker->wait_type == WAIT_NONE)
        return 1;                           /* beklemiyor */
    if (now - worker->wait_start < MIN_WAIT_MS)
        return 1;                           /* yeni bekliyor: yanlış alarm olmasın */
    if (worker->wait_type == WAIT_LOCK &&
        sys.buffers[worker->wait_buffer].owner == NONE)
        return 1;                           /* kilit serbest, almak üzere */
    return 0;
}

/*
 * fill_finish: Tamamlanmış[] dizisini doldurur (slayt 7.37-7.38).
 * finish[i] == 1: i ilerleyebilir. Beklediği iş parçacıklarından biri
 * ilerleyebiliyorsa o da i'yi uyandırabilir, yani i de ilerleyebilir.
 * Sıfır kalan iş parçacığı sayısını döndürür; 0 ise kilitlenme yoktur.
 */
static int fill_finish(int finish[], double now)
{
    int n = sys.worker_count;
    int i, j, changed, blocked = 0;

    for (i = 0; i < n; i++)
        finish[i] = can_continue(i, now);

    do {                                    /* değişiklik kalmayana kadar */
        changed = 0;
        for (i = 0; i < n; i++) {
            for (j = 0; j < n && finish[i] == 0; j++) {
                if (graph[i][j] && finish[j]) {
                    finish[i] = 1;
                    changed = 1;
                }
            }
        }
    } while (changed);

    for (i = 0; i < n; i++)
        if (finish[i] == 0)
            blocked++;
    return blocked;
}

/*
 * next_in: w'nin beklediği iş parçacıklarından in_set içinde olan ilkini,
 * böyle biri yoksa NONE döndürür.
 */
static int next_in(int w, const int in_set[])
{
    int j;

    for (j = 0; j < sys.worker_count; j++)
        if (graph[w][j] && in_set[j])
            return j;
    return NONE;
}

/*
 * find_cycle: Kilitlenmiş iş parçacıkları arasında döngüsel bekleme arar.
 * only_locks 1 ise yalnızca kilit bekleyenler arasında arar.
 * Döngüyü cycle[] dizisine yazar, uzunluğunu döndürür (döngü yoksa 0).
 */
static int find_cycle(const int finish[], int only_locks, int cycle[])
{
    int in_set[MAX_THREADS];                /* aramaya katılanlar            */
    int position[MAX_THREADS];              /* yolda kaçıncı sırada, yoksa NONE */
    int path[MAX_THREADS];                  /* üzerinden geçilen yol         */
    int n = sys.worker_count;
    int i, w = NONE, changed, length = 0, count = 0;

    for (i = 0; i < n; i++) {
        position[i] = NONE;
        in_set[i] = (finish[i] == 0);
        if (only_locks && sys.workers[i].wait_type != WAIT_LOCK)
            in_set[i] = 0;
    }

    /* Çıkmaz yolları ele: kümede kimseyi beklemeyen biri döngüde olamaz */
    do {
        changed = 0;
        for (i = 0; i < n; i++) {
            if (in_set[i] && next_in(i, in_set) == NONE) {
                in_set[i] = 0;
                changed = 1;
            }
        }
    } while (changed);

    for (i = 0; i < n && w == NONE; i++)    /* kalanlardan ilkini seç */
        if (in_set[i])
            w = i;
    if (w == NONE)
        return 0;                           /* kimse kalmadı: döngü yok */

    /* Bir iş parçacığı tekrar edene kadar kenarları izle */
    while (position[w] == NONE) {
        position[w] = length;
        path[length++] = w;
        w = next_in(w, in_set);
    }

    /* Döngü, tekrar eden iş parçacığının ilk görüldüğü yerden başlar */
    for (i = position[w]; i < length; i++)
        cycle[count++] = path[i];
    return count;
}

/*
 * choose_victim: Döngüde kilit bekleyenler arasından en az geri alınmış olanı
 * seçer. Böylece hep aynı iş parçacığı kurban olmaz (slayt 7.43, "Açlık").
 * Kilit bekleyen yoksa NONE döndürür.
 */
static int choose_victim(const int cycle[], int length)
{
    int i, w, victim = NONE;

    for (i = 0; i < length; i++) {
        w = cycle[i];
        if (sys.workers[w].wait_type != WAIT_LOCK)
            continue;
        if (victim == NONE || sys.workers[w].rollbacks < sys.workers[victim].rollbacks)
            victim = w;
    }
    return victim;
}

/*
 * print_deadlock: Kilitlenmeyi kullanıcıya gösterir: bloke iş parçacıkları,
 * ne kadar süredir neyi bekledikleri, kilidin sahibi, döngü ve kurban.
 */
static void print_deadlock(const int finish[], double now,
                           const int cycle[], int length, int victim)
{
    char text[TEXT_LEN];
    Worker *worker;
    Buffer *buf;
    int i, used = 0;

    log_line("!!! KİLİTLENME #%ld TESPİT EDİLDİ", sys.deadlock_count);

    for (i = 0; i < sys.worker_count; i++) {
        if (finish[i])
            continue;                       /* kilitlenmeye dahil değil */
        worker = &sys.workers[i];
        buf = &sys.buffers[worker->wait_buffer];
        if (worker->wait_type == WAIT_LOCK)
            log_line("    bloke: %s -> %s kilidini bekliyor (%.0f ms), sahibi: %s",
                     worker->name, buf->name, now - worker->wait_start,
                     sys.workers[buf->owner].name);
        else if (worker->wait_type == WAIT_EMPTY)
            log_line("    bloke: %s -> %s tamponunda boş yer bekliyor (%.0f ms)",
                     worker->name, buf->name, now - worker->wait_start);
        else
            log_line("    bloke: %s -> %s tamponunda veri bekliyor (%.0f ms)",
                     worker->name, buf->name, now - worker->wait_start);
    }

    if (length > 0) {                       /* "C1 -> C2 -> C1" metnini kur */
        for (i = 0; i < length; i++)
            used += snprintf(text + used, sizeof(text) - used, "%s -> ",
                             sys.workers[cycle[i]].name);
        log_line("    döngüsel bekleme: %s%s", text, sys.workers[cycle[0]].name);
    } else {
        log_line("    döngü yok: bu iş parçacıklarını uyandırabilecek kimse yok");
    }

    if (victim != NONE)
        log_line("    kurban: %s", sys.workers[victim].name);
    else
        log_line("    kurban yok: kilit bekleyen olmadığı için kurtarma yapılamaz");
}

/*
 * detect_deadlock: Tespit algoritmasını bir kez çalıştırır.
 */
static void detect_deadlock(void)
{
    int finish[MAX_THREADS], cycle[MAX_THREADS];
    int length, victim, is_new;
    double now;

    pthread_mutex_lock(&graph_mutex);       /* graf kontrol sırasında değişmesin */

    now = now_ms();
    build_graph();
    if (fill_finish(finish, now) == 0) {    /* herkes ilerleyebiliyor */
        recovering = 0;
        reported = 0;
        pthread_mutex_unlock(&graph_mutex); /* erken çıkışta da bırakılmalı */
        return;
    }

    /* Önce kilit döngüsü aranır, çünkü yalnızca o geri alma ile çözülebilir */
    length = find_cycle(finish, 1, cycle);
    if (length == 0)
        length = find_cycle(finish, 0, cycle);
    victim = choose_victim(cycle, length);

    /* Her kilitlenme bir kez sayılır */
    if (victim != NONE) {
        is_new = !recovering;
        recovering = 1;
    } else {
        is_new = !reported;
        reported = 1;
    }

    if (is_new) {
        sys.deadlock_count++;
        if (sys.deadlock_count == 1)
            sys.first_deadlock_ms = now;
        print_deadlock(finish, now, cycle, length, victim);
        if (victim != NONE)
            sys.workers[victim].victim = 1; /* kurban bunu lock_second_buffer'da
                                               görür ve kilidini bırakır */
    }
    pthread_mutex_unlock(&graph_mutex);     /* iş parçacıkları devam edebilsin */
}

/* ------------------------------------------------------------------------- */
/* İzleme                                                                    */
/* ------------------------------------------------------------------------- */

/*
 * print_status: Bloke iş parçacığı sayısını, kilit başına çekişmeyi ve
 * kilitlenme sayısını tek satırda yazar.
 */
static void print_status(void)
{
    char text[TEXT_LEN];
    int i, used = 0, blocked = 0;
    long deadlocks;

    text[0] = '\0';
    pthread_mutex_lock(&graph_mutex);       /* tutarlı bir görüntü al */
    for (i = 0; i < sys.worker_count; i++)
        if (sys.workers[i].wait_type != WAIT_NONE)
            blocked++;
    for (i = 0; i < sys.buffer_count; i++)
        used += snprintf(text + used, sizeof(text) - used, "%s çekişme %ld, ",
                         sys.buffers[i].name, sys.buffers[i].contention);
    deadlocks = sys.deadlock_count;
    pthread_mutex_unlock(&graph_mutex);     /* log yazmadan önce bırak */

    log_line("İZLEME: bloke %d/%d, %skilitlenme %ld",
             blocked, sys.worker_count, text, deadlocks);
}

/*
 * monitor: İzleme iş parçacığı. Tespit algoritmasını periyodik olarak
 * çalıştırır (slayt 7.34) ve 5 saniyede bir durum satırı yazar.
 */
void *monitor(void *param)
{
    int checks = 0;

    (void)param;                            /* kullanılmıyor */

    while (is_running()) {
        ms_sleep(CHECK_MS);
        if (!is_running())
            break;                          /* kapanış sırasında kontrol yapma */
        detect_deadlock();
        checks++;
        if (checks % REPORT_CHECKS == 0)
            print_status();
    }
    return NULL;
}
