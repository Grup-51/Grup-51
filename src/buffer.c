/*
 * buffer.c
 * Sınırlı tampon (bounded buffer) ve senkronizasyon işlemleri.
 *
 * Ders kodu p2.c temel alınmıştır: her tamponda bir mutex ile full ve empty
 * semaforları vardır, işlem sırası da p2.c ile aynıdır. p2.c'deki insert_item ve
 * remove_item yığın (son giren ilk çıkar) gibi çalıştığı için bunların yerine
 * slayt 3.37-3.39'daki in/out/counter kullanan dairesel tampon yazılmıştır.
 *
 * Semaforların görevi : yer ya da veri yoksa iş parçacığını UYUTMAK
 * Mutex'in görevi     : tampona aynı anda tek iş parçacığının girmesini sağlamak
 */
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "buffer.h"
#include "deadlock.h"
#include "common/utils.h"

#define SECOND_LOCK_TIMEOUT_MS 10   /* ikinci kilitte bir denemenin süresi */

/*
 * init_buffers: Her tampon için bellek ayırır, mutex ve semaforları hazırlar.
 * Başarılıysa 0, hata varsa -1 döndürür.
 */
int init_buffers(void)
{
    Buffer *buf;
    int b;

    for (b = 0; b < sys.buffer_count; b++) {
        buf = &sys.buffers[b];
        buf->owner = NONE;          /* kilidi kimse tutmuyor */

        buf->items = malloc(buf->size * sizeof(buffer_item));
        if (buf->items == NULL) {
            fprintf(stderr, "HATA: %s tamponu için bellek ayrılamadı\n", buf->name);
            return -1;
        }
        /* mutex: kritik bölgeye tek iş parçacığı girsin diye */
        if (pthread_mutex_init(&buf->mutex, NULL) != 0) {
            fprintf(stderr, "HATA: %s mutex'i oluşturulamadı\n", buf->name);
            return -1;
        }
        /* full 0'dan başlar (veri yok), empty boyuttan başlar (hepsi boş yer) */
        if (sem_init(&buf->full, 0, 0) != 0 ||
            sem_init(&buf->empty, 0, buf->size) != 0) {
            fprintf(stderr, "HATA: %s semaforları oluşturulamadı\n", buf->name);
            return -1;
        }
    }
    return 0;
}

/*
 * destroy_buffers: Mutex ve semaforları yok eder, belleği geri verir.
 * Bütün iş parçacıkları bittikten sonra çağrılır.
 */
void destroy_buffers(void)
{
    int b;

    for (b = 0; b < sys.buffer_count; b++) {
        pthread_mutex_destroy(&sys.buffers[b].mutex);
        sem_destroy(&sys.buffers[b].full);
        sem_destroy(&sys.buffers[b].empty);
        free(sys.buffers[b].items);
    }
}

/* is_full: Tampon doluysa 1 döndürür. Mutex tutulurken çağrılır. */
int is_full(int b)
{
    return sys.buffers[b].counter == sys.buffers[b].size;
}

/* is_empty: Tampon boşsa 1 döndürür. Mutex tutulurken çağrılır. */
int is_empty(int b)
{
    return sys.buffers[b].counter == 0;
}

/*
 * insert_item: Tampona bir öğe ekler (slayt 3.38). Mutex tutulurken çağrılır.
 * Başarılıysa 0, tampon doluysa -1 döndürür (p2.c'deki gibi).
 */
int insert_item(int b, buffer_item item)
{
    Buffer *buf = &sys.buffers[b];

    if (is_full(b))
        return -1;
    buf->items[buf->in] = item;             /* sıradaki boş yere yaz */
    buf->in = (buf->in + 1) % buf->size;    /* dizinin sonunda başa dön */
    buf->counter++;
    buf->inserted++;
    return 0;
}

/*
 * remove_item: Tampondaki en eski öğeyi çıkarır (slayt 3.39). Mutex tutulurken
 * çağrılır. Başarılıysa 0, tampon boşsa -1 döndürür (p2.c'deki gibi).
 */
int remove_item(int b, buffer_item *item)
{
    Buffer *buf = &sys.buffers[b];

    if (is_empty(b))
        return -1;
    *item = buf->items[buf->out];           /* en eski öğeyi al */
    buf->out = (buf->out + 1) % buf->size;  /* dizinin sonunda başa dön */
    buf->counter--;
    buf->removed++;
    return 0;
}

/*
 * wait_sem: Boş yer (WAIT_EMPTY) ya da veri (WAIT_FULL) bekler.
 * Devam edilebilirse 0, program durduruluyorsa -1 döndürür.
 *
 * Önce sem_trywait denenir. O başarısız olursa iş parçacığı gerçekten beklemek
 * zorundadır; yalnızca bu durumda istek kenarı eklenir ve log yazılır.
 */
static int wait_sem(int w, int b, int type)
{
    sem_t *sem;
    const char *state;

    if (type == WAIT_EMPTY) {
        sem = &sys.buffers[b].empty;
        state = "dolu";
    } else {
        sem = &sys.buffers[b].full;
        state = "boş";
    }

    if (sem_trywait(sem) != 0) {            /* beklemeden almayı dene */
        request_edge(w, type, b);           /* graf: w bu tamponda bekliyor */
        log_line("%s bekliyor: %s tamponu %s",
                 sys.workers[w].name, sys.buffers[b].name, state);
        /* Karşı taraf sem_post yapana kadar uyu. Bir sinyal uykuyu bölerse
           (EINTR) semafor alınmamıştır, yeniden bekle. */
        while (sem_wait(sem) != 0 && errno == EINTR)
            ;
        clear_request(w);                   /* graf: bekleme bitti */
    }

    /* Program biterken wake_all() semaforu yapay olarak artırır. Bu durumda
       gerçekte yer ya da veri yoktur, tampona dokunmadan çıkılmalıdır. */
    if (!is_running())
        return -1;
    return 0;
}

/*
 * lock_buffer: Tamponun kilidini alır ve bekleme grafına kaydeder.
 */
void lock_buffer(int w, int b)
{
    request_edge(w, WAIT_LOCK, b);              /* istek kenarı: w -> kilit  */
    pthread_mutex_lock(&sys.buffers[b].mutex);  /* kritik bölgeye giriş      */
    assign_edge(w, b);                          /* atama kenarı: kilit -> w  */
    log_line("İş parçacığı %s, %s kilidini aldı",
             sys.workers[w].name, sys.buffers[b].name);
}

/*
 * lock_second_buffer: Bir kilit zaten tutulurken ikinci kilidi alır.
 * Kilit alındıysa 0, alınmadan vazgeçildiyse -1 döndürür.
 *
 * pthread_mutex_lock içinde bekleyen bir iş parçacığı dışarıdan uyandırılamaz.
 * Bu yüzden burada 10 ms zaman aşımlı pthread_mutex_timedlock kullanılır ve her
 * zaman aşımında "kurban seçildim mi?", "program bitiyor mu?" diye bakılır.
 */
int lock_second_buffer(int w, int b)
{
    struct timespec deadline;
    int result;

    request_edge(w, WAIT_LOCK, b);              /* istek kenarı: w -> kilit */

    while (1) {
        /* timedlock bitiş anını gerçek saat olarak ister: şimdi + 10 ms */
        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_nsec += SECOND_LOCK_TIMEOUT_MS * 1000000L;
        if (deadline.tv_nsec >= 1000000000L) {  /* saniyeye taşma */
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000L;
        }

        /* İkinci kilit: birinci kilit elde tutularak beklenir (tut ve bekle) */
        result = pthread_mutex_timedlock(&sys.buffers[b].mutex, &deadline);
        if (result == 0) {
            assign_edge(w, b);                  /* atama kenarı: kilit -> w */
            log_line("İş parçacığı %s, %s kilidini aldı",
                     sys.workers[w].name, sys.buffers[b].name);
            return 0;
        }
        if (result != ETIMEDOUT) {              /* beklenmeyen bir hata */
            clear_request(w);
            log_line("HATA: %s, %s kilidini alamadı (kod %d)",
                     sys.workers[w].name, sys.buffers[b].name, result);
            return -1;
        }
        if (rollback_if_victim(w))              /* kurban seçildi: vazgeç */
            return -1;
        if (!is_running()) {                    /* program bitiyor: vazgeç */
            clear_request(w);
            return -1;
        }
    }
}

/*
 * unlock_buffer: Tamponun kilidini bırakır.
 * Log satırı kilit bırakılmadan ÖNCE yazılır. Sonra yazılsaydı başka bir iş
 * parçacığının "aldı" satırı araya girebilir, log karşılıklı dışlama hatası
 * varmış gibi görünürdü. Aynı nedenle atama kenarı da kilitten önce silinir.
 */
void unlock_buffer(int w, int b)
{
    log_line("İş parçacığı %s, %s kilidini bıraktı",
             sys.workers[w].name, sys.buffers[b].name);
    release_edge(b);                                /* atama kenarını sil     */
    pthread_mutex_unlock(&sys.buffers[b].mutex);    /* kritik bölgeden çıkış  */
}

/*
 * put_item: Tampona bir öğe koyar (p2.c'deki üreticinin senkronizasyon kısmı).
 * Başarılıysa 0, program durduruluyorsa ya da hata varsa -1 döndürür.
 *
 * Sıra önemlidir: önce semafor, sonra kilit. Ters olsaydı üretici dolu tamponda
 * kilidi tutarak uyur, tüketici de kilidi alamadığı için yer açamazdı.
 */
int put_item(int w, int b, buffer_item item)
{
    Buffer *buf = &sys.buffers[b];
    int result;

    if (wait_sem(w, b, WAIT_EMPTY) != 0)    /* 1. boş yer bekle (empty) */
        return -1;

    lock_buffer(w, b);                      /* 2. kilidi al */

    /* 3. kritik bölge */
    result = insert_item(b, item);
    if (result == 0)
        log_line("%s, %s tamponuna %d üretti (%d/%d)", sys.workers[w].name,
                 buf->name, item, buf->counter, buf->size);
    else
        log_line("HATA: %s dolu %s tamponuna ekleme yaptı",
                 sys.workers[w].name, buf->name);

    unlock_buffer(w, b);                    /* 4. kilidi bırak */

    if (result == 0)
        sem_post(&buf->full);               /* 5. dolu sayısını artır, uyuyan
                                                  bir tüketici varsa uyandır */
    return result;
}

/*
 * take_item: Tampondan bir öğe alır (p2.c'deki tüketicinin senkronizasyon kısmı).
 * put_item'ın aynadaki görüntüsüdür: full ve empty yer değiştirir.
 * Başarılıysa 0, program durduruluyorsa ya da hata varsa -1 döndürür.
 */
int take_item(int w, int b, buffer_item *item)
{
    Buffer *buf = &sys.buffers[b];
    int result;

    if (wait_sem(w, b, WAIT_FULL) != 0)     /* 1. veri bekle (full) */
        return -1;

    lock_buffer(w, b);                      /* 2. kilidi al */

    /* 3. kritik bölge */
    result = remove_item(b, item);
    if (result == 0)
        log_line("%s, %s tamponundan %d tüketti (%d/%d)", sys.workers[w].name,
                 buf->name, *item, buf->counter, buf->size);
    else
        log_line("HATA: %s boş %s tamponundan alma yaptı",
                 sys.workers[w].name, buf->name);

    unlock_buffer(w, b);                    /* 4. kilidi bırak */

    if (result == 0)
        sem_post(&buf->empty);              /* 5. boş yer sayısını artır, uyuyan
                                                  bir üretici varsa uyandır */
    return result;
}

/*
 * wake_all: Program biterken bir kez çağrılır. Her tamponun iki semaforunu iş
 * parçacığı sayısı kadar artırır. Böylece kimse sem_wait içinde uyur kalmaz ve
 * main'deki pthread_join sonsuza kadar beklemez.
 */
void wake_all(void)
{
    int b, i;

    for (b = 0; b < sys.buffer_count; b++) {
        for (i = 0; i < sys.worker_count; i++) {
            sem_post(&sys.buffers[b].full);     /* veri bekleyenleri uyandır     */
            sem_post(&sys.buffers[b].empty);    /* boş yer bekleyenleri uyandır  */
        }
    }
}
