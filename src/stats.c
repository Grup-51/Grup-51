/*
 * stats.c
 * Performans metriklerinin hesaplanması ve özet tablo.
 *
 * Bu dosyadaki fonksiyonlar bütün iş parçacıkları pthread_join ile bittikten
 * sonra çağrılır. O anda sayaçlara dokunan başka kimse olmadığı için burada
 * kilit kullanılmaz.
 */
#include <stdio.h>
#include <sys/resource.h>

#include "stats.h"
#include "system.h"

/*
 * cpu_percent: CPU kullanımını yüzde olarak döndürür.
 * (kullanıcı + sistem süresi) / çalışma süresi; %100 bir çekirdeğin tamamıdır.
 */
static double cpu_percent(double elapsed_ms)
{
    struct rusage usage;
    double cpu_ms;

    if (getrusage(RUSAGE_SELF, &usage) != 0)
        return 0.0;
    cpu_ms = (usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000.0 +
             (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1000.0;
    return 100.0 * cpu_ms / elapsed_ms;
}

/*
 * print_workers: Her iş parçacığının sayaçlarını ve bloke süresini yazar.
 */
static void print_workers(double elapsed_ms)
{
    Worker *worker;
    int w;

    /* Başlıklar elle hizalanmıştır: printf Türkçe harfleri iki karakter sayar */
    printf("\nAd        Üretilen Tüketilen   Bloke (ms)  Bloke %%  Geri alma\n");
    for (w = 0; w < sys.worker_count; w++) {
        worker = &sys.workers[w];
        printf("%-8s %9ld %9ld %12.1f %8.1f %10d\n", worker->name,
               worker->produced, worker->consumed, worker->blocked_ms,
               100.0 * worker->blocked_ms / elapsed_ms, worker->rollbacks);
    }
}

/*
 * print_buffers: Her tamponun çekişmesini ve tutarlılık sonucunu yazar.
 * Eklenen - çıkarılan sayısı tamponda kalana eşitse hiçbir öğe kaybolmamış ya
 * da iki kez alınmamış demektir.
 */
static void print_buffers(void)
{
    Buffer *buf;
    int b;

    printf("\nTampon     Eklenen Çıkarılan     Kalan   Çekişme   Tutarlılık\n");
    for (b = 0; b < sys.buffer_count; b++) {
        buf = &sys.buffers[b];
        printf("%-8s %9ld %9ld %9d %9ld   %s\n", buf->name,
               buf->inserted, buf->removed, buf->counter, buf->contention,
               buf->inserted - buf->removed == buf->counter ? "DOĞRU" : "HATALI");
    }
}

/*
 * print_summary: Bütün metrikleri hesaplar ve ekrana yazar.
 */
void print_summary(double elapsed_ms)
{
    long produced = 0, consumed = 0;
    double blocked_ms = 0.0, average_wait = 0.0;
    double seconds = elapsed_ms / 1000.0;
    int w;

    for (w = 0; w < sys.worker_count; w++) {
        produced += sys.workers[w].produced;
        consumed += sys.workers[w].consumed;
        blocked_ms += sys.workers[w].blocked_ms;
    }
    if (produced + consumed > 0)            /* sıfıra bölmeyi önle */
        average_wait = blocked_ms / (produced + consumed);

    printf("\n=== ÖZET ===\n");
    printf("Çalışma süresi          : %.2f sn\n", seconds);
    printf("Üretilen / tüketilen    : %ld / %ld öğe\n", produced, consumed);
    printf("Verim                   : %.1f öğe/sn\n", consumed / seconds);
    printf("Ortalama bekleme süresi : %.3f ms/işlem\n", average_wait);
    printf("Toplam bloke süresi     : %.1f ms\n", blocked_ms);
    printf("Kilitlenme sayısı       : %ld\n", sys.deadlock_count);
    printf("Kilitlenme sıklığı      : %.1f /dakika\n",
           sys.deadlock_count * 60.0 / seconds);
    if (sys.deadlock_count > 0)
        printf("İlk kilitlenme          : %.0f ms\n", sys.first_deadlock_ms);
    printf("CPU kullanımı           : %%%.1f\n", cpu_percent(elapsed_ms));

    print_workers(elapsed_ms);
    print_buffers();
}
