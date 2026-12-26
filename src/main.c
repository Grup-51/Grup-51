/*
 * main.c
 * Programın başlangıç noktası: yapılandırmayı okur, iş parçacıklarını başlatır,
 * t saniye bekler, hepsini durdurur ve özet tabloyu yazar.
 *
 * Ders kodu p2.c'deki main fonksiyonu temel alınmıştır. p2.c süre dolunca
 * exit(0) ile çıkar; burada ise ölçümlerin eksik kalmaması için bütün iş
 * parçacıklarının pthread_join ile düzgün bitmesi beklenir (slayt 4.25-4.27).
 *
 * Kullanım: ./proje config/ornek.conf
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "system.h"
#include "buffer.h"
#include "config.h"
#include "consumer.h"
#include "deadlock.h"
#include "producer.h"
#include "stats.h"
#include "common/utils.h"

/* Bütün modüllerin paylaştığı sistem yapısı (başlangıçta sıfırlanmış) */
System sys;

/* Program çalıştığı sürece 1. Birçok iş parçacığı okuduğu, main yazdığı için
   kendi mutex'i ile korunur. */
static int running = 1;
static pthread_mutex_t running_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Her iş parçacığına kendi indisinin adresi verilir. Döngü değişkeninin adresi
   (&i) verilseydi iş parçacığı onu okumadan main değeri değiştirebilirdi. */
static int ids[MAX_THREADS];

/*
 * is_running: Program çalışıyorsa 1, durduruluyorsa 0 döndürür.
 */
int is_running(void)
{
    int value;

    pthread_mutex_lock(&running_mutex);     /* yarış durumu olmadan oku */
    value = running;
    pthread_mutex_unlock(&running_mutex);   /* okuma bitti */
    return value;
}

/*
 * stop_running: Bütün iş parçacıklarına durmalarını bildirir.
 * Önce bayrak indirilir, sonra uyuyanlar uyandırılır. Sıra ters olsaydı uyanan
 * iş parçacığı programın sürdüğünü sanıp yeniden uyuyabilirdi.
 */
static void stop_running(void)
{
    pthread_mutex_lock(&running_mutex);     /* yarış durumu olmadan yaz */
    running = 0;
    pthread_mutex_unlock(&running_mutex);   /* artık herkes 0 okur */

    wake_all();                             /* semaforda uyuyanları uyandır */
}

/*
 * create_workers: Üretici ve tüketici iş parçacıklarını oluşturur.
 * Oluşturulan iş parçacığı sayısını döndürür; bu sayı worker_count'tan
 * küçükse bir hata olmuştur.
 */
static int create_workers(void)
{
    int i, result;

    for (i = 0; i < sys.worker_count; i++) {
        ids[i] = i;
        if (sys.workers[i].input == NONE)       /* girdisi yok: üretici */
            result = pthread_create(&sys.workers[i].tid, NULL, producer, &ids[i]);
        else
            result = pthread_create(&sys.workers[i].tid, NULL, consumer, &ids[i]);

        if (result != 0) {
            fprintf(stderr, "HATA: %s iş parçacığı oluşturulamadı (kod %d)\n",
                    sys.workers[i].name, result);
            return i;
        }
    }
    return i;
}

/*
 * main: Programın akışı.
 * Başarılıysa 0, herhangi bir hatada 1 ile çıkar.
 */
int main(int argc, char *argv[])
{
    pthread_t monitor_tid;
    double start_ms, elapsed_ms = 0.0;
    int i, created, monitor_created = 0;

    if (argc != 2) {
        fprintf(stderr, "KULLANIM: %s <yapılandırma dosyası>\n", argv[0]);
        return 1;
    }

    start_clock();
    srand(time(NULL));                      /* her çalışmada farklı sayılar */

    if (read_config(argv[1]) != 0)
        return 1;
    print_config();
    if (init_buffers() != 0)
        return 1;

    start_ms = now_ms();
    created = create_workers();
    if (created == sys.worker_count) {
        if (pthread_create(&monitor_tid, NULL, monitor, NULL) == 0) {
            monitor_created = 1;
            sleep(sys.run_seconds);         /* p2.c'deki gibi süre kadar bekle */
            elapsed_ms = now_ms() - start_ms;
        } else {
            fprintf(stderr, "HATA: izleme iş parçacığı oluşturulamadı\n");
        }
    }

    stop_running();                         /* durdur ve uyuyanları uyandır */

    for (i = 0; i < created; i++)           /* hepsinin bitmesini bekle */
        pthread_join(sys.workers[i].tid, NULL);
    if (monitor_created)
        pthread_join(monitor_tid, NULL);    /* sayaçlar bundan sonra okunur */

    if (monitor_created)                    /* hata olduysa özet yazılmaz */
        print_summary(elapsed_ms);
    destroy_buffers();

    if (!monitor_created)
        return 1;
    return 0;
}
